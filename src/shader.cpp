// Shaders for the ESP32-S3.
//
// A shader is a function the compiler runs for every pixel of a picture:
//
//    shader uint16_t stripes(vint16 x, int y)
//    {
//       int shift = y * 3;                        // an int: once per row
//       vint16 v = (x + shift) & 255;             // a vint16: 8 pixels at a time
//       return rgb565(rgb(v, 255 - v, 128));      // a vrgb: three vint16
//    }
//    ...
//    shade(screen, W, H, stripes);                // every pixel of a W x H picture
//    shadeRows(strip, W, 16, 32, stripes);        // rows 16 to 31, into strip
//
// It is translated here, as text, before the parser sees it. The tokenizer
// calls shaderDefinition() when it meets the word `shader`; the function is
// read to its closing brace and this is put in its place, in the script:
//
//   - `int sh_NAME_row(int y)`: the shader's plain ints, ordinary code run
//     once per row. It also writes the "tape": the ints the pixel code
//     needs, in the order it reads them (one ee.vldbc.16.ip each), and
//     returns which loop the row takes (see the early return below).
//   - `__ASM__ void sh_NAME_px0(...)`: the vint16 / vrgb part, in PIE
//     instructions, 8 pixels per pass. One more (px1...) for every
//     `if (plain int condition) return ...;` of the shader: a row that
//     leaves early runs a shorter loop.
//   - `void sh_NAME_rows(dst, w, y0, y1)` and `sh_NAME_shade(dst, w, h)`:
//     the rows, 128 pixels at a time through a line buffer on a multiple
//     of 16 bytes (the PIE stores need it), copied to the picture by a
//     plain loop that the loop vectorizer takes (vectorize.cpp).
//   shade(dst, w, h, NAME) and shadeRows(dst, w, y0, y1, NAME) become
//   calls of these two (shaderCall()).
//
// In a shader:
//   + -      saturate (ee.vadds.s16, ee.vsubs.s16)
//   *        the low 16 bits; `a * b >> n` keeps the 32-bit product before
//            the shift (one ee.vmul.s16 with SAR = n), and a shift alone
//            is a multiplication too
//   & | ~    bits; < > == <= >= != give masks, all ones where true
//   sel(mask, a, b), vmin, vmax, clamp(a, lo, hi), vabs, vsin (a turn is
//   1024, -127..127), lerp(a, b, k) with k from 0 to 256, lut(table, index)
//   (8 ordinary loads: the vector unit can't index), rgb(r, g, b),
//   rgb(0xRRGGBB), rgb565(colour), rgb565swap(colour) (the two bytes the
//   other way round, as LovyanGFX keeps a picture)
//   `shader CRGB` gives 3 bytes a pixel: it returns rgb888(colour) or
//   bgr888(colour), two values for 8 pixels (the first two bytes, then the
//   third), spread to the picture by sh_copy888()
// There is no `if` on a pixel, no division and no float: PIE has none.
//
// The pixel code: the statements become a graph of operations (equal ones
// are computed once), then a list, tried in two orders; the 8 q registers
// are given by a linear scan, the value needed last going to a 16-byte
// slot when none is free; the ints used most stay in registers of their
// own, loaded once per call. The shortest of the lists is kept.
#include "shader.h"
#include "compiler_error.h"
#include "parser_enum.h"
#include "vect.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#endif
#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO_ARCH_ESP32)
#include "sdkconfig.h"
#if CONFIG_IDF_TARGET_ESP32S3
#define SHADER_AVAILABLE 1
#else
#define SHADER_AVAILABLE 0 // PIE instructions would be illegal there
#endif
#else
#define SHADER_AVAILABLE 1 // a computer: for the tests
#endif

// what outlives a translation: the texts the script and the error tokens
// point into, the names of the shaders (for shade()), the last error
static vect<char *> keptTexts;
static vect<char *> shaderNames;
static vect<char *> generatedTexts;
static char lastError[160] = "";
static bool helperWritten = false;
static bool copy888Written = false; // sh_copy888(), for the shaders CRGB
static char *generatedCopy = NULL;
static bool keepGenerated = false;

namespace
{
struct SBuf
{
    char *p;
    int len, cap;
};

static void failNoMemory();

static void bgrow(SBuf *b, int more)
{
    if (b->len + more + 1 <= b->cap)
        return;
    int cap = b->cap ? b->cap * 2 : 256;
    while (cap < b->len + more + 1)
        cap *= 2;
    char *p = (char *)compile_realloc(b->p, cap);
    if (p == NULL)
    {
        failNoMemory(); // does not come back during a translation
        return;
    }
    b->p = p;
    b->cap = cap;
}

static void bputn(SBuf *b, const char *s, int n)
{
    bgrow(b, n);
    if (b->len + n + 1 > b->cap)
        return;
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}

static void bput(SBuf *b, const char *s)
{
    bputn(b, s, (int)strlen(s));
}

static void bprintf(SBuf *b, const char *fmt, ...)
{
    char tmp[200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof(tmp))
        n = sizeof(tmp) - 1;
    bputn(b, tmp, n);
}

// Was a shader function read? Reads what follows the word `shader`:
// `uint16_t` or `CRGB` (3 bytes a pixel, rgb888()) starts a shader, read into text to its closing brace (1; 2 when
// the brace is missing); another type followed by a name and `(` is a shader
// of a type there is not (3). Anything else is the word used as a name:
// everything is put back (0).
static int readFunction(Script *script, SBuf *text)
{
    int read = 0;
    char c;
    bput(text, "shader");
    do
    {
        c = script->nextChar();
        read++;
        if (c != EOF_TEXT)
            bputn(text, &c, 1);
    } while (c == ' ' || c == '\t' || c == '\n' || c == '\r');
    char word[12];
    int length = 0;
    while (isIna_zA_Z_0_9((unsigned char)c) && length < 11)
    {
        word[length++] = c;
        c = script->nextChar();
        read++;
        if (c != EOF_TEXT)
            bputn(text, &c, 1);
    }
    word[length] = 0;
    bool wordEnded = length > 0 && !isIna_zA_Z_0_9((unsigned char)c);
    if (!wordEnded || (strcmp(word, "uint16_t") != 0 && strcmp(word, "CRGB") != 0))
    {
        // `shader int name(`?
        bool otherType = wordEnded && (c == ' ' || c == '\t' || c == '\n' || c == '\r');
        for (int part = 0; part < 2 && otherType; part++)
        {
            while (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            {
                c = script->nextChar();
                read++;
            }
            if (part == 1)
                otherType = c == '(';
            else if (!isIna_zA_Z_((unsigned char)c))
                otherType = false;
            else
                while (isIna_zA_Z_0_9((unsigned char)c))
                {
                    bputn(text, &c, 1);
                    c = script->nextChar();
                    read++;
                }
        }
        if (otherType)
            return 3;
        for (int i = 0; i < read; i++)
            script->previousChar();
        return 0;
    }
    // to the brace that closes the function; braces in comments don't count.
    // At the end of the script the last character is given back: the
    // tokenizer reads the end itself (reading past it twice leaves the text).
    int depth = 0;
    bool body = false;
    for (;;)
    {
        if (c == EOF_TEXT)
            break;
        if (c == '/')
        {
            char n = script->nextChar();
            if (n == EOF_TEXT)
                break;
            bputn(text, &n, 1);
            if (n == '/')
            {
                while (n != '\n' && n != EOF_TEXT)
                {
                    n = script->nextChar();
                    if (n != EOF_TEXT)
                        bputn(text, &n, 1);
                }
                if (n == EOF_TEXT)
                    break;
            }
            else if (n == '*')
            {
                char last = 0;
                for (;;)
                {
                    n = script->nextChar();
                    if (n == EOF_TEXT)
                        break;
                    bputn(text, &n, 1);
                    if (last == '*' && n == '/')
                        break;
                    last = n;
                }
                if (n == EOF_TEXT)
                    break;
            }
            else
            {
                c = n;
                continue;
            }
        }
        else if (c == '{')
        {
            depth++;
            body = true;
        }
        else if (c == '}')
        {
            depth--;
            if (body && depth == 0)
                return 1;
        }
        c = script->nextChar();
        if (c != EOF_TEXT)
            bputn(text, &c, 1);
    }
    script->previousChar();
    return 2;
}

#if SHADER_AVAILABLE
#define NQ 8             // q0..q7
#define SHADER_CHUNK 128 // pixels per call of the PIE loop

template <class T>
struct Arr
{
    T *p;
    int n, cap;
    int add()
    {
        if (n == cap)
        {
            int c = cap ? cap * 2 : 16;
            T *q = (T *)compile_realloc(p, c * sizeof(T));
            if (q == NULL)
                failNoMemory();
            p = q;
            cap = c;
        }
        memset(&p[n], 0, sizeof(T));
        return n++;
    }
    void push(T v)
    {
        int i = add();
        p[i] = v;
    }
    void drop()
    {
        if (p != NULL)
            free(p);
        p = NULL;
        n = cap = 0;
    }
};

enum
{
    T_EOF,
    T_NUM,
    T_ID,
    T_OP
};
// operators of two characters; the others are their own character
enum
{
    OP_SHL = 128,
    OP_SHR,
    OP_LE,
    OP_GE,
    OP_EQ,
    OP_NE,
    OP_AND2,
    OP_OR2
};

struct STok
{
    uint8_t kind, op;
    uint16_t len, line;
    int32_t num;
    const char *s, *lineStart;
};

enum
{
    E_NUM,
    E_ID,
    E_CALL,
    E_INDEX,
    E_UN,
    E_BIN,
    E_COND
};

struct SExpr
{
    uint8_t kind, op;
    uint16_t len;
    int16_t a, b, c, args, nargs, tok;
    int32_t num;
    const char *s;
};

enum
{
    S_DECL,
    S_ASSIGN,
    S_IF,
    S_BLOCK,
    S_RETURN
};
enum
{
    TY_INT,
    TY_VINT16,
    TY_VRGB
};

struct SStmt
{
    uint8_t kind, type;
    uint16_t len;
    const char *name;
    int16_t expr, a, b, first, count, tok;
};

// one value: 's' a plain int (an expression of the script), 'v' 8 lanes (a node)
struct CV
{
    char t;
    int16_t e, n;
};
// what an expression is: 's', 'v', or 'c' a colour, three values
struct SVal
{
    char t;
    CV v;
    CV ch[3];
};

struct Var
{
    const char *name;
    uint16_t len;
    char t;
    bool set;
    int16_t gen;
    SVal val;
};

enum
{
    D_X,
    D_BC,
    D_ZERO,
    D_ADD,
    D_SUB,
    D_MIN,
    D_MAX,
    D_EQ,
    D_LT,
    D_GT,
    D_AND,
    D_OR,
    D_XOR,
    D_MUL,
    D_NOT,
    D_LUT,
    D_OUT,
    D_PAIR // rgb888(): its two values stored one after the other
};

struct DNode
{
    uint8_t op;
    int8_t need;
    bool live;
    int16_t a, b, k, vid;
};

// an int the pixel code reads from the tape
struct Bc
{
    char *text;
    bool isConst;
    int32_t value;
    int16_t gen;
};

enum
{
    R_STMT,
    R_BC,
    R_RETURN
};
struct RowItem
{
    uint8_t kind;
    int16_t idx;
};

struct Op
{
    uint8_t kind, nsrc;
    int16_t dst, k;
    int16_t src[2];
};

// one way of writing a loop: its instructions and what it costs
struct Result
{
    SBuf body, prologue;
    Arr<int16_t> tape; // the ints in reading order: a Bc, or -1 for the 8 added to x
    int nslots, pins, perBlock, nPie, nLoad, nSpill, nOther;
    bool sourceOrder;
};

struct Variant
{
    char *cond; // NULL for the last return
    int16_t root;
    Result r;
};

struct State
{
    jmp_buf jmp;
    char msg[160];
    int where; // the token an error is reported at
    Arr<STok> tok;
    int ti;
    Arr<SExpr> ex;
    Arr<int16_t> args;
    Arr<SStmt> st;
    Arr<int16_t> list;
    Arr<int16_t> top;
    Arr<Var> vars;
    Arr<DNode> dn;
    Arr<Bc> bc;
    Arr<RowItem> row;
    Arr<Variant> variants;
    Arr<int16_t> stmtNodes;
    Arr<char *> strings;
    const char *tables[2];
    int tableLen[2];
    int ntables;
    int gen; // counts the int statements run so far
    const char *name, *xname, *yname;
    int nameLen, xLen, yLen;
    int nslots;
    bool rgb888; // shader CRGB: two values for 8 pixels, red and green, then blue
    SBuf out;
};

static State *S = NULL;

static void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(S->msg, sizeof(S->msg), fmt, ap);
    va_end(ap);
    longjmp(S->jmp, 1);
}

static void failNoMemory()
{
    if (S == NULL)
        return;
    snprintf(S->msg, sizeof(S->msg), "not enough memory to translate the shader");
    longjmp(S->jmp, 1);
}

static char *keepString(const char *s)
{
    char *d = (char *)compile_alloc(strlen(s) + 1);
    if (d == NULL)
        failNoMemory();
    strcpy(d, s);
    S->strings.push(d);
    return d;
}

// ----------------------------------------------------------------- tokens
static void lex(const char *s, int line, const char *lineStart)
{
    for (;;)
    {
        char c = *s;
        if (c == 0)
            break;
        if (c == '\n')
        {
            line++;
            s++;
            lineStart = s;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r')
        {
            s++;
            continue;
        }
        if (c == '/' && s[1] == '/')
        {
            while (*s != 0 && *s != '\n')
                s++;
            continue;
        }
        if (c == '/' && s[1] == '*')
        {
            s += 2;
            while (*s != 0 && !(s[0] == '*' && s[1] == '/'))
            {
                if (*s == '\n')
                {
                    line++;
                    lineStart = s + 1;
                }
                s++;
            }
            if (*s != 0)
                s += 2;
            continue;
        }
        int i = S->tok.add();
        STok *t = &S->tok.p[i];
        t->line = line;
        t->lineStart = lineStart;
        t->s = s;
        S->where = i;
        if (c >= '0' && c <= '9')
        {
            uint32_t v = 0;
            if (c == '0' && (s[1] == 'x' || s[1] == 'X'))
            {
                s += 2;
                for (;; s++)
                {
                    int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10
                                                             : *s >= 'A' && *s <= 'F'   ? *s - 'A' + 10
                                                                                        : -1;
                    if (d < 0)
                        break;
                    v = v * 16 + d;
                }
            }
            else if (c == '0' && (s[1] == 'b' || s[1] == 'B'))
            {
                s += 2;
                for (; *s == '0' || *s == '1'; s++)
                    v = v * 2 + (*s - '0');
            }
            else
            {
                for (; *s >= '0' && *s <= '9'; s++)
                    v = v * 10 + (*s - '0');
            }
            if (*s == '.' || isIna_zA_Z_((unsigned char)*s))
                fail("the numbers of a shader are integers");
            t->kind = T_NUM;
            t->num = (int32_t)v;
            t->len = (uint16_t)(s - t->s);
            continue;
        }
        if (isIna_zA_Z_((unsigned char)c))
        {
            while (isIna_zA_Z_0_9((unsigned char)*s))
                s++;
            t->kind = T_ID;
            t->len = (uint16_t)(s - t->s);
            continue;
        }
        t->kind = T_OP;
        t->len = 2;
        char d = s[1];
        if (c == '<' && d == '<')
            t->op = OP_SHL;
        else if (c == '>' && d == '>')
            t->op = OP_SHR;
        else if (c == '<' && d == '=')
            t->op = OP_LE;
        else if (c == '>' && d == '=')
            t->op = OP_GE;
        else if (c == '=' && d == '=')
            t->op = OP_EQ;
        else if (c == '!' && d == '=')
            t->op = OP_NE;
        else if (c == '&' && d == '&')
            t->op = OP_AND2;
        else if (c == '|' && d == '|')
            t->op = OP_OR2;
        else if (c == '^')
            fail("^ is the power in LiveScript, a shader has none: compare bits with ==, or use sel()");
        else if (strchr("-+*/%&|~!<>=?:;,(){}[]", c) != NULL)
        {
            t->op = (uint8_t)c;
            t->len = 1;
        }
        else
            fail("unexpected character %c", c);
        s += t->len;
    }
    int i = S->tok.add();
    S->tok.p[i].kind = T_EOF;
    S->tok.p[i].line = line;
    S->tok.p[i].lineStart = lineStart;
    S->tok.p[i].s = s;
}

// LiveScript's own priorities, not C's: & and | bind like *, << and >> like
// +, && and || alike
static int prec(int op)
{
    switch (op)
    {
    case OP_OR2:
    case OP_AND2:
        return 1;
    case OP_EQ:
    case OP_NE:
    case '<':
    case '>':
    case OP_LE:
    case OP_GE:
        return 2;
    case '+':
    case '-':
    case OP_SHL:
    case OP_SHR:
        return 3;
    case '*':
    case '/':
    case '%':
    case '&':
    case '|':
        return 4;
    }
    return 0;
}

static const char *opText(int op)
{
    static char one[2];
    switch (op)
    {
    case OP_SHL:
        return "<<";
    case OP_SHR:
        return ">>";
    case OP_LE:
        return "<=";
    case OP_GE:
        return ">=";
    case OP_EQ:
        return "==";
    case OP_NE:
        return "!=";
    case OP_AND2:
        return "&&";
    case OP_OR2:
        return "||";
    }
    one[0] = (char)op;
    one[1] = 0;
    return one;
}

// ------------------------------------------------------------ expressions
#define X(i) (S->ex.p[i])

static int newExpr(int kind)
{
    int e = S->ex.add();
    X(e).kind = (uint8_t)kind;
    X(e).a = X(e).b = X(e).c = -1;
    X(e).tok = (int16_t)S->where;
    return e;
}

static int newNum(int32_t v)
{
    int e = newExpr(E_NUM);
    X(e).num = v;
    return e;
}

static int newBin(int op, int a, int b)
{
    int e = newExpr(E_BIN);
    X(e).op = (uint8_t)op;
    X(e).a = (int16_t)a;
    X(e).b = (int16_t)b;
    return e;
}

static int newCall(const char *name, int n, int a0, int a1, int a2)
{
    int e = newExpr(E_CALL);
    X(e).s = name;
    X(e).len = (uint16_t)strlen(name);
    X(e).args = (int16_t)S->args.n;
    X(e).nargs = (int16_t)n;
    int a[3] = {a0, a1, a2};
    for (int i = 0; i < n; i++)
        S->args.push((int16_t)a[i]);
    return e;
}

static bool isName(const SExpr &x, const char *name)
{
    return x.len == strlen(name) && memcmp(x.s, name, x.len) == 0;
}

static STok *cur()
{
    return &S->tok.p[S->ti];
}

static bool isOp(int op)
{
    return cur()->kind == T_OP && cur()->op == op;
}

static bool isWord(const char *w)
{
    return cur()->kind == T_ID && cur()->len == strlen(w) && memcmp(cur()->s, w, cur()->len) == 0;
}

static bool acceptOp(int op)
{
    if (!isOp(op))
        return false;
    S->ti++;
    return true;
}

static void expectOp(int op)
{
    S->where = S->ti;
    if (!acceptOp(op))
        fail("%s expected", opText(op));
}

static int pExpr();

static int pPostfix()
{
    S->where = S->ti;
    STok t = *cur();
    int e;
    if (t.kind == T_NUM)
    {
        S->ti++;
        e = newNum(t.num);
    }
    else if (t.kind == T_ID)
    {
        S->ti++;
        e = newExpr(E_ID);
        X(e).s = t.s;
        X(e).len = t.len;
    }
    else if (acceptOp('('))
    {
        e = pExpr();
        expectOp(')');
    }
    else
    {
        fail("a value is expected here");
        return 0;
    }
    for (;;)
    {
        if (isOp('('))
        {
            if (X(e).kind != E_ID)
                fail("only a name can be called");
            S->ti++;
            int16_t a[8];
            int n = 0;
            if (!acceptOp(')'))
            {
                for (;;)
                {
                    if (n == 8)
                        fail("too many arguments");
                    a[n++] = (int16_t)pExpr();
                    if (acceptOp(')'))
                        break;
                    expectOp(',');
                }
            }
            int c = newExpr(E_CALL);
            X(c).s = X(e).s;
            X(c).len = X(e).len;
            X(c).tok = X(e).tok;
            X(c).args = (int16_t)S->args.n;
            X(c).nargs = (int16_t)n;
            for (int i = 0; i < n; i++)
                S->args.push(a[i]);
            e = c;
        }
        else if (acceptOp('['))
        {
            int ix = pExpr();
            expectOp(']');
            int c = newExpr(E_INDEX);
            X(c).a = (int16_t)e;
            X(c).b = (int16_t)ix;
            e = c;
        }
        else
            return e;
    }
}

static int pUnary()
{
    STok t = *cur();
    if (t.kind == T_OP && (t.op == '-' || t.op == '~' || t.op == '!' || t.op == '+'))
    {
        S->where = S->ti;
        S->ti++;
        int a = pUnary();
        if (t.op == '+')
            return a;
        int e = newExpr(E_UN);
        X(e).op = t.op;
        X(e).a = (int16_t)a;
        return e;
    }
    return pPostfix();
}

static int pBinary(int level)
{
    int left = pUnary();
    for (;;)
    {
        STok t = *cur();
        if (t.kind != T_OP || prec(t.op) < level || prec(t.op) == 0)
            return left;
        S->where = S->ti;
        S->ti++;
        int right = pBinary(prec(t.op) + 1);
        left = newBin(t.op, left, right);
    }
}

static int pExpr()
{
    int c = pBinary(1);
    if (!acceptOp('?'))
        return c;
    int a = pExpr();
    expectOp(':');
    int b = pExpr();
    int e = newExpr(E_COND);
    X(e).a = (int16_t)c;
    X(e).b = (int16_t)a;
    X(e).c = (int16_t)b;
    return e;
}

static int pStmt()
{
    int at = S->ti;
    S->where = at;
    int s;
    if (acceptOp('{'))
    {
        int16_t kids[48];
        int n = 0;
        while (!acceptOp('}'))
        {
            if (cur()->kind == T_EOF)
                fail("} expected");
            if (n == 48)
                fail("too many statements between { and }: split them");
            kids[n++] = (int16_t)pStmt();
        }
        s = S->st.add();
        S->st.p[s].kind = S_BLOCK;
        S->st.p[s].first = (int16_t)S->list.n;
        S->st.p[s].count = (int16_t)n;
        for (int i = 0; i < n; i++)
            S->list.push(kids[i]);
    }
    else if (isWord("int") || isWord("vint16") || isWord("vrgb"))
    {
        int type = isWord("int") ? TY_INT : isWord("vint16") ? TY_VINT16 : TY_VRGB;
        S->ti++;
        S->where = S->ti;
        STok name = *cur();
        if (name.kind != T_ID)
            fail("a name is expected here");
        S->ti++;
        int e = -1;
        if (acceptOp('='))
            e = pExpr();
        S->where = S->ti;
        if (isOp(','))
            fail("one variable per line in a shader");
        expectOp(';');
        s = S->st.add();
        S->st.p[s].kind = S_DECL;
        S->st.p[s].type = (uint8_t)type;
        S->st.p[s].name = name.s;
        S->st.p[s].len = name.len;
        S->st.p[s].expr = (int16_t)e;
    }
    else if (isWord("if"))
    {
        S->ti++;
        expectOp('(');
        int c = pExpr();
        expectOp(')');
        int a = pStmt();
        int b = -1;
        if (isWord("else"))
        {
            S->ti++;
            b = pStmt();
        }
        s = S->st.add();
        S->st.p[s].kind = S_IF;
        S->st.p[s].expr = (int16_t)c;
        S->st.p[s].a = (int16_t)a;
        S->st.p[s].b = (int16_t)b;
    }
    else if (isWord("return"))
    {
        S->ti++;
        int e = pExpr();
        expectOp(';');
        s = S->st.add();
        S->st.p[s].kind = S_RETURN;
        S->st.p[s].expr = (int16_t)e;
    }
    else if (isWord("for") || isWord("while") || isWord("do") || isWord("switch"))
    {
        fail("no loop in a shader: its statements run once, for 8 pixels at a time");
        return 0;
    }
    else
    {
        STok name = *cur();
        if (name.kind != T_ID)
            fail("a statement is expected here");
        S->ti++;
        S->where = S->ti;
        if (!isOp('='))
            fail("= expected: a shader's statements are `name = value;`");
        S->ti++;
        int e = pExpr();
        expectOp(';');
        s = S->st.add();
        S->st.p[s].kind = S_ASSIGN;
        S->st.p[s].name = name.s;
        S->st.p[s].len = name.len;
        S->st.p[s].expr = (int16_t)e;
    }
    S->st.p[s].tok = (int16_t)at;
    return s;
}

static void un(SBuf *b, int e)
{
    SExpr x = X(e);
    switch (x.kind)
    {
    case E_NUM:
        bprintf(b, x.num < 0 ? "(%d)" : "%d", (int)x.num);
        break;
    case E_ID:
        bputn(b, x.s, x.len);
        break;
    case E_CALL:
        bputn(b, x.s, x.len);
        bput(b, "(");
        for (int i = 0; i < x.nargs; i++)
        {
            if (i > 0)
                bput(b, ", ");
            un(b, S->args.p[x.args + i]);
        }
        bput(b, ")");
        break;
    case E_INDEX:
        un(b, x.a);
        bput(b, "[");
        un(b, x.b);
        bput(b, "]");
        break;
    case E_UN:
        bput(b, "(");
        bput(b, opText(x.op));
        un(b, x.a);
        bput(b, ")");
        break;
    case E_BIN:
        bput(b, "(");
        un(b, x.a);
        bprintf(b, " %s ", opText(x.op));
        un(b, x.b);
        bput(b, ")");
        break;
    default:
        bput(b, "(");
        un(b, x.a);
        bput(b, " ? ");
        un(b, x.b);
        bput(b, " : ");
        un(b, x.c);
        bput(b, ")");
        break;
    }
}

static bool constEval(int e, int32_t *out, int depth);

// A #define's text as a number, quietly: one that is not a number is no error.
static bool defineValue(const char *s, int len, int32_t *out, int depth)
{
    char *text = getDefine((char *)s, (char *)s + len - 1);
    if (text == NULL || depth > 8)
        return false;
    Arr<STok> savedTok = S->tok;
    int savedTi = S->ti, savedWhere = S->where;
    jmp_buf savedJmp;
    memcpy(&savedJmp, &S->jmp, sizeof(jmp_buf));
    memset(&S->tok, 0, sizeof(S->tok));
    volatile bool ok = false;
    if (setjmp(S->jmp) == 0)
    {
        lex(text, 0, text);
        S->ti = 0;
        int e = pExpr();
        if (cur()->kind == T_EOF)
        {
            int32_t v;
            if (constEval(e, &v, depth + 1))
            {
                *out = v;
                ok = true;
            }
        }
    }
    S->tok.drop();
    S->tok = savedTok;
    S->ti = savedTi;
    S->where = savedWhere;
    memcpy(&S->jmp, &savedJmp, sizeof(jmp_buf));
    return ok;
}

// The value of an expression made of numbers and #defines.
static bool constEval(int e, int32_t *out, int depth)
{
    SExpr x = X(e);
    int32_t a, b;
    switch (x.kind)
    {
    case E_NUM:
        *out = x.num;
        return true;
    case E_ID:
        return defineValue(x.s, x.len, out, depth);
    case E_UN:
        if (!constEval(x.a, &a, depth))
            return false;
        *out = x.op == '-' ? (int32_t)(0u - (uint32_t)a) : x.op == '~' ? ~a
                                                                      : !a;
        return true;
    case E_BIN:
    {
        if (!constEval(x.a, &a, depth) || !constEval(x.b, &b, depth))
            return false;
        uint32_t ua = (uint32_t)a, ub = (uint32_t)b;
        switch (x.op)
        {
        case '+':
            *out = (int32_t)(ua + ub);
            return true;
        case '-':
            *out = (int32_t)(ua - ub);
            return true;
        case '*':
            *out = (int32_t)(ua * ub);
            return true;
        case '/':
        case '%':
            if (b == 0 || (a == INT32_MIN && b == -1))
                return false;
            *out = x.op == '/' ? a / b : a % b;
            return true;
        case '&':
            *out = a & b;
            return true;
        case '|':
            *out = a | b;
            return true;
        case OP_SHL:
            *out = (int32_t)(ua << (b & 31));
            return true;
        case OP_SHR:
            *out = a >> (b & 31);
            return true;
        case OP_EQ:
            *out = a == b;
            return true;
        case OP_NE:
            *out = a != b;
            return true;
        case '<':
            *out = a < b;
            return true;
        case '>':
            *out = a > b;
            return true;
        case OP_LE:
            *out = a <= b;
            return true;
        case OP_GE:
            *out = a >= b;
            return true;
        case OP_AND2:
            *out = a && b;
            return true;
        case OP_OR2:
            *out = a || b;
            return true;
        }
        return false;
    }
    }
    return false;
}

// lerp, clamp, vabs and vsin are written with the other operations
static int expand(int e)
{
    SExpr x = X(e);
    S->where = x.tok;
    switch (x.kind)
    {
    case E_NUM:
    case E_ID:
        return e;
    case E_CALL:
    {
        int a[8];
        for (int i = 0; i < x.nargs; i++)
            a[i] = expand(S->args.p[x.args + i]);
        S->where = x.tok;
        bool lerp = isName(x, "lerp"), clamp = isName(x, "clamp"), vabs = isName(x, "vabs"), vsin = isName(x, "vsin");
        if ((lerp || clamp) && x.nargs != 3)
            fail(lerp ? "lerp(a, b, k): k from 0 (a) to 256 (b)" : "clamp(value, lowest, highest)");
        if ((vabs || vsin) && x.nargs != 1)
            fail(vabs ? "vabs(value)" : "vsin(angle): a turn is 1024, the result -127 to 127");
        if (lerp)
            return newBin('+', a[0], newBin(OP_SHR, newBin('*', newBin('-', a[1], a[0]), a[2]), newNum(8)));
        if (clamp)
            return newCall("vmin", 2, newCall("vmax", 2, a[0], a[1], 0), a[2], 0);
        if (vabs)
            return newCall("vmax", 2, a[0], newBin('-', newNum(0), a[0]), 0);
        if (vsin)
        {
            // two parabolas, no table: h * (512 - h) >> 9 on each half turn
            int h = newBin('&', a[0], newNum(511));
            int w = newCall("vmin", 2, newBin(OP_SHR, newBin('*', h, newBin('-', newNum(512), h)), newNum(9)), newNum(127), 0);
            return newCall("sel", 3, newBin(OP_EQ, newBin('&', a[0], newNum(512)), newNum(0)), w, newBin('-', newNum(0), w));
        }
        int c = newExpr(E_CALL);
        X(c).s = x.s;
        X(c).len = x.len;
        X(c).tok = x.tok;
        X(c).args = (int16_t)S->args.n;
        X(c).nargs = x.nargs;
        for (int i = 0; i < x.nargs; i++)
            S->args.push((int16_t)a[i]);
        return c;
    }
    default:
    {
        int a = x.a >= 0 ? expand(x.a) : -1;
        int b = x.b >= 0 ? expand(x.b) : -1;
        int c = x.c >= 0 ? expand(x.c) : -1;
        int n = newExpr(x.kind);
        X(n).op = x.op;
        X(n).tok = x.tok;
        X(n).a = (int16_t)a;
        X(n).b = (int16_t)b;
        X(n).c = (int16_t)c;
        return n;
    }
    }
}

// ------------------------------------------------------------- the graph
static Var *findVar(const char *name, int len)
{
    for (int i = S->vars.n - 1; i >= 0; i--)
        if (S->vars.p[i].len == len && memcmp(S->vars.p[i].name, name, len) == 0)
            return &S->vars.p[i];
    return NULL;
}

static bool isLeaf(int n)
{
    return S->dn.p[n].op == D_X || S->dn.p[n].op == D_BC || S->dn.p[n].op == D_ZERO;
}

// one node per operation: the same operation on the same values is the same node
static int mk(int op, int a, int b, int k)
{
    if (a >= 0 && b >= 0 && a > b && (op == D_ADD || op == D_AND || op == D_OR || op == D_XOR || op == D_MIN || op == D_MAX || op == D_MUL || op == D_EQ))
    {
        int t = a;
        a = b;
        b = t;
    }
    for (int i = 0; i < S->dn.n; i++)
    {
        DNode *d = &S->dn.p[i];
        if (d->op == op && d->a == a && d->b == b && d->k == k)
            return i;
    }
    if (S->dn.n >= 30000)
        fail("the shader is too large");
    int i = S->dn.add();
    S->dn.p[i].op = (uint8_t)op;
    S->dn.p[i].a = (int16_t)a;
    S->dn.p[i].b = (int16_t)b;
    S->dn.p[i].k = (int16_t)k;
    S->dn.p[i].vid = -1;
    return i;
}

// a plain int in every lane: its low 16 bits, read from the tape
static int bcNode(int e)
{
    int32_t c;
    if (constEval(e, &c, 0))
    {
        if ((c & 0xFFFF) == 0)
            return mk(D_ZERO, -1, -1, 0);
        for (int i = 0; i < S->bc.n; i++)
            if (S->bc.p[i].isConst && S->bc.p[i].value == c)
                return mk(D_BC, -1, -1, i);
        char text[24];
        snprintf(text, sizeof(text), c < 0 ? "(%d)" : "%d", (int)c);
        int i = S->bc.add();
        S->bc.p[i].text = keepString(text);
        S->bc.p[i].isConst = true;
        S->bc.p[i].value = c;
        RowItem it = {R_BC, (int16_t)i};
        S->row.push(it);
        return mk(D_BC, -1, -1, i);
    }
    SBuf t = {NULL, 0, 0};
    un(&t, e);
    for (int i = 0; i < S->bc.n; i++)
        if (!S->bc.p[i].isConst && S->bc.p[i].gen == S->gen && strcmp(S->bc.p[i].text, t.p) == 0)
        {
            free(t.p);
            return mk(D_BC, -1, -1, i);
        }
    S->strings.push(t.p);
    int i = S->bc.add();
    S->bc.p[i].text = t.p;
    S->bc.p[i].gen = (int16_t)S->gen;
    RowItem it = {R_BC, (int16_t)i};
    S->row.push(it);
    return mk(D_BC, -1, -1, i);
}

static CV cvS(int e)
{
    CV c = {'s', (int16_t)e, -1};
    return c;
}

static CV cvV(int n)
{
    CV c = {'v', -1, (int16_t)n};
    return c;
}

static int vec(CV a)
{
    return a.t == 's' ? bcNode(a.e) : a.n;
}

static SVal one(CV v)
{
    SVal r;
    memset(&r, 0, sizeof(r));
    r.t = v.t;
    r.v = v;
    return r;
}

// ints combine as ints; an int meeting a vector is put in every lane
static CV op2(int op, CV a, CV b)
{
    if (a.t == 's' && b.t == 's')
        return cvS(newBin(op, a.e, b.e));
    int A = vec(a);
    int B = vec(b);
    switch (op)
    {
    case '+':
        return cvV(mk(D_ADD, A, B, 0));
    case '-':
        return cvV(mk(D_SUB, A, B, 0));
    case '*':
        return cvV(mk(D_MUL, A, B, 0));
    case '&':
        return cvV(mk(D_AND, A, B, 0));
    case '|':
        return cvV(mk(D_OR, A, B, 0));
    case '<':
        return cvV(mk(D_LT, A, B, 0));
    case '>':
        return cvV(mk(D_GT, A, B, 0));
    case OP_EQ:
        return cvV(mk(D_EQ, A, B, 0));
    case OP_LE:
        return cvV(mk(D_NOT, mk(D_GT, A, B, 0), -1, 0));
    case OP_GE:
        return cvV(mk(D_NOT, mk(D_LT, A, B, 0), -1, 0));
    case OP_NE:
        return cvV(mk(D_NOT, mk(D_EQ, A, B, 0), -1, 0));
    case '/':
    case '%':
        fail("%s is for plain ints: the vector unit has no division (use lut() with a table)", opText(op));
    }
    fail("%s is for plain ints: use & and | on vectors", opText(op));
    return a;
}

// a * b >> n: the product keeps its 32 bits before the shift
static CV mulShift(CV a, CV b, int n)
{
    if (a.t == 's' && b.t == 's')
    {
        int e = newBin('*', a.e, b.e);
        return cvS(n ? newBin(OP_SHR, e, newNum(n)) : e);
    }
    int A = vec(a);
    int B = vec(b);
    return cvV(mk(D_MUL, A, B, n));
}

static CV shiftRight(CV a, int n)
{
    if (a.t == 's')
        return cvS(newBin(OP_SHR, a.e, newNum(n)));
    if (n == 0)
        return a;
    int unit = bcNode(newNum(1));
    return cvV(mk(D_MUL, a.n, unit, n));
}

static CV shiftLeft(CV a, int n)
{
    if (a.t == 's')
        return cvS(newBin(OP_SHL, a.e, newNum(n)));
    int k = bcNode(newNum((int32_t)(1u << n)));
    return cvV(mk(D_MUL, a.n, k, 0));
}

// a where the mask is set, else b: b ^ ((a ^ b) & mask)
static CV choose(int m, CV a, CV b)
{
    if (S->dn.p[m].op == D_NOT)
    {
        m = S->dn.p[m].a;
        CV t = a;
        a = b;
        b = t;
    }
    if (a.t == 's' && b.t == 's')
    {
        // the bits where the two ints differ, (a | b) - (a & b): LiveScript has no xor
        int d = bcNode(newBin('-', newBin('|', a.e, b.e), newBin('&', a.e, b.e)));
        int B = bcNode(b.e);
        return cvV(mk(D_XOR, B, mk(D_AND, d, m, 0), 0));
    }
    int A = vec(a);
    int B = vec(b);
    if (S->dn.p[A].op == D_ZERO)
        return cvV(mk(D_AND, B, mk(D_NOT, m, -1, 0), 0));
    if (S->dn.p[B].op == D_ZERO)
        return cvV(mk(D_AND, A, m, 0));
    return cvV(mk(D_XOR, B, mk(D_AND, mk(D_XOR, A, B, 0), m, 0), 0));
}

enum
{
    F_OP2,
    F_MULSH,
    F_MIN,
    F_MAX,
    F_SEL,
    F_SHR,
    F_SHL,
    F_NOT
};

static CV apply(int f, int p, CV a, CV b)
{
    switch (f)
    {
    case F_OP2:
        return op2(p, a, b);
    case F_MULSH:
        return mulShift(a, b, p);
    case F_MIN:
    case F_MAX:
    {
        int A = vec(a);
        int B = vec(b);
        return cvV(mk(f == F_MIN ? D_MIN : D_MAX, A, B, 0));
    }
    case F_SEL:
        return choose(p, a, b);
    case F_SHR:
        return shiftRight(a, p);
    case F_SHL:
        return shiftLeft(a, p);
    default:
        return cvV(mk(D_NOT, vec(a), -1, 0));
    }
}

// on a colour, the operation is done on its three values
static SVal map2(int f, int p, SVal a, SVal b)
{
    if (a.t != 'c' && b.t != 'c')
        return one(apply(f, p, a.v, b.v));
    SVal r;
    memset(&r, 0, sizeof(r));
    r.t = 'c';
    for (int k = 0; k < 3; k++)
        r.ch[k] = apply(f, p, a.t == 'c' ? a.ch[k] : a.v, b.t == 'c' ? b.ch[k] : b.v);
    return r;
}

static SVal map1(int f, int p, SVal a)
{
    return map2(f, p, a, a);
}

static char ty(int e)
{
    SExpr x = X(e);
    switch (x.kind)
    {
    case E_NUM:
        return 's';
    case E_INDEX:
        if (ty(x.a) != 's' || ty(x.b) != 's')
        {
            S->where = x.tok;
            fail("an array is indexed by a plain int: for 8 pixels, lut(table, index)");
        }
        return 's';
    case E_ID:
    {
        Var *v = findVar(x.s, x.len);
        return v != NULL ? v->t : 's';
    }
    case E_CALL:
    {
        if (isName(x, "rgb"))
            return 'c';
        if (isName(x, "lut") || isName(x, "rgb565") || isName(x, "rgb565swap") || isName(x, "rgb888") || isName(x, "bgr888"))
            return 'v';
        if (isName(x, "vsin"))
            return 'v';
        bool sel = isName(x, "sel");
        if (sel || isName(x, "vmin") || isName(x, "vmax") || isName(x, "lerp") || isName(x, "clamp") || isName(x, "vabs"))
        {
            for (int i = sel ? 1 : 0; i < x.nargs; i++)
                if (ty(S->args.p[x.args + i]) == 'c')
                    return 'c';
            return 'v';
        }
        for (int i = 0; i < x.nargs; i++)
            if (ty(S->args.p[x.args + i]) != 's')
            {
                S->where = x.tok;
                fail("%.*s() is an ordinary function: it takes plain ints, not 8 pixels", (int)x.len, x.s);
            }
        return 's';
    }
    case E_UN:
        return ty(x.a);
    case E_BIN:
    {
        char a = ty(x.a), b = ty(x.b);
        return (a == 'c' || b == 'c') ? 'c' : (a == 'v' || b == 'v') ? 'v'
                                                                    : 's';
    }
    default:
        if (ty(x.a) != 's' || ty(x.b) != 's' || ty(x.c) != 's')
        {
            S->where = x.tok;
            fail("?: is for plain ints: use sel(mask, a, b) for vectors");
        }
        return 's';
    }
}

static SVal lo(int e);

static void wantArgs(const SExpr &x, int n, const char *usage)
{
    if (x.nargs != n)
    {
        S->where = x.tok;
        fail("%s", usage);
    }
}

// an expression to what it is worth: an int kept as text, or nodes
static SVal lo(int e)
{
    SExpr x = X(e);
    S->where = x.tok;
    if (ty(e) == 's')
        return one(cvS(e));
    switch (x.kind)
    {
    case E_ID:
    {
        Var *v = findVar(x.s, x.len);
        if (!v->set)
            fail("%.*s has no value yet", (int)x.len, x.s);
        bool holdsInt = v->val.t == 's' || (v->val.t == 'c' && (v->val.ch[0].t == 's' || v->val.ch[1].t == 's' || v->val.ch[2].t == 's'));
        if (holdsInt && v->gen != S->gen)
            fail("%.*s holds plain ints from before the last int statement: put the int statements above it", (int)x.len, x.s);
        return v->val;
    }
    case E_UN:
    {
        SVal a = lo(x.a);
        S->where = x.tok;
        if (x.op == '-')
            return map2(F_OP2, '-', one(cvS(newNum(0))), a);
        if (x.op == '~')
            return map1(F_NOT, 0, a);
        fail("! is for plain ints: compare the vector with 0");
        return a;
    }
    case E_BIN:
    {
        if (x.op == OP_SHL || x.op == OP_SHR)
        {
            int32_t n;
            if (!constEval(x.b, &n, 0) || n < 0 || n > 31)
                fail("a vector is shifted by a constant from 0 to 31");
            if (x.op == OP_SHL)
            {
                SVal a = lo(x.a);
                return map1(F_SHL, n, a);
            }
            SExpr l = X(x.a);
            if (l.kind == E_BIN && l.op == '*')
            {
                SVal a = lo(l.a);
                SVal b = lo(l.b);
                return map2(F_MULSH, n, a, b);
            }
            SVal a = lo(x.a);
            return map1(F_SHR, n, a);
        }
        SVal a = lo(x.a);
        SVal b = lo(x.b);
        S->where = x.tok;
        return map2(F_OP2, x.op, a, b);
    }
    case E_CALL:
    {
        int16_t *arg = &S->args.p[x.args];
        int a0 = x.nargs > 0 ? arg[0] : -1, a1 = x.nargs > 1 ? arg[1] : -1, a2 = x.nargs > 2 ? arg[2] : -1;
        if (isName(x, "sel"))
        {
            wantArgs(x, 3, "sel(mask, a, b): a where the mask is set, else b");
            SVal m = lo(a0);
            if (m.t == 'c')
                fail("sel(mask, a, b): the mask is a comparison, not a colour");
            // a plain int (a comparison of ints is 0 or 1): all ones when it
            // is not 0, as a mask
            int mask = m.t == 's' ? bcNode(newBin('-', newNum(0), newBin(OP_NE, m.v.e, newNum(0)))) : vec(m.v);
            SVal a = lo(a1);
            SVal b = lo(a2);
            return map2(F_SEL, mask, a, b);
        }
        if (isName(x, "vmin") || isName(x, "vmax"))
        {
            wantArgs(x, 2, isName(x, "vmin") ? "vmin(a, b)" : "vmax(a, b)");
            SVal a = lo(a0);
            SVal b = lo(a1);
            return map2(isName(x, "vmin") ? F_MIN : F_MAX, 0, a, b);
        }
        if (isName(x, "lut"))
        {
            wantArgs(x, 2, "lut(table, index): the table is a global s_int array");
            SExpr t = X(a0);
            if (t.kind != E_ID || findVar(t.s, t.len) != NULL)
                fail("lut(table, index): the table is a global s_int array");
            int k = 0;
            while (k < S->ntables && !(S->tableLen[k] == t.len && memcmp(S->tables[k], t.s, t.len) == 0))
                k++;
            if (k == S->ntables)
            {
                if (k == 2)
                    fail("a shader reads 2 tables at most");
                S->tables[k] = t.s;
                S->tableLen[k] = t.len;
                S->ntables++;
            }
            SVal ix = lo(a1);
            if (ix.t == 'c')
                fail("lut(table, index): the index is a vint16");
            return one(cvV(mk(D_LUT, vec(ix.v), -1, k)));
        }
        if (isName(x, "rgb"))
        {
            SVal r;
            memset(&r, 0, sizeof(r));
            r.t = 'c';
            if (x.nargs == 1)
            {
                if (ty(a0) != 's')
                    fail("rgb(colour): the colour is a plain int, 0xRRGGBB");
                r.ch[0] = cvS(newBin('&', newBin(OP_SHR, a0, newNum(16)), newNum(255)));
                r.ch[1] = cvS(newBin('&', newBin(OP_SHR, a0, newNum(8)), newNum(255)));
                r.ch[2] = cvS(newBin('&', a0, newNum(255)));
                return r;
            }
            wantArgs(x, 3, "rgb(red, green, blue) or rgb(0xRRGGBB)");
            for (int k = 0; k < 3; k++)
            {
                SVal c = lo(arg[k]);
                if (c.t == 'c')
                    fail("rgb(red, green, blue): each is one value");
                r.ch[k] = c.v;
                arg = &S->args.p[x.args];
            }
            return r;
        }
        if (isName(x, "rgb888") || isName(x, "bgr888"))
        {
            bool bgr = isName(x, "bgr888");
            wantArgs(x, 1, bgr ? "bgr888(colour)" : "rgb888(colour)");
            if (!S->rgb888)
                fail("%.*s() gives a CRGB pixel: the shader is `shader CRGB name(vint16 x, int y)`", (int)x.len, x.s);
            SVal c = lo(a0);
            if (c.t != 'c')
                fail("%.*s(colour): a vrgb, rgb(...) for instance", (int)x.len, x.s);
            // each value from 0 to 255; the first two bytes of a pixel in one
            // value (the first in its low byte), the third in another
            int v[3];
            for (int k = 0; k < 3; k++)
            {
                int n = vec(c.ch[k]);
                int zero = mk(D_ZERO, -1, -1, 0);
                int high = bcNode(newNum(255));
                v[k] = mk(D_MIN, mk(D_MAX, n, zero, 0), high, 0);
            }
            int first = bgr ? v[2] : v[0], last = bgr ? v[0] : v[2];
            int k = bcNode(newNum(256));
            int two = mk(D_OR, first, mk(D_MUL, v[1], k, 0), 0);
            return one(cvV(mk(D_PAIR, two, last, 0)));
        }
        if (isName(x, "rgb565") || isName(x, "rgb565swap"))
        {
            if (S->rgb888)
                fail("a shader CRGB gives 3 bytes a pixel: return rgb888(colour) or bgr888(colour)");
            bool swapped = isName(x, "rgb565swap");
            wantArgs(x, 1, swapped ? "rgb565swap(colour)" : "rgb565(colour)");
            SVal c = lo(a0);
            if (c.t != 'c')
                fail("%.*s(colour): a vrgb, rgb(...) for instance", (int)x.len, x.s);
            // each value from 0 to 255, then 5, 6 and 5 bits side by side
            int v[3];
            for (int k = 0; k < 3; k++)
            {
                int n = vec(c.ch[k]);
                int zero = mk(D_ZERO, -1, -1, 0);
                int high = bcNode(newNum(255));
                v[k] = mk(D_MIN, mk(D_MAX, n, zero, 0), high, 0);
            }
            if (!swapped)
            {
                int m = bcNode(newNum(0xF8));
                int k = bcNode(newNum(256));
                int r = mk(D_MUL, mk(D_AND, v[0], m, 0), k, 0);
                m = bcNode(newNum(0xFC));
                k = bcNode(newNum(8));
                int g = mk(D_MUL, mk(D_AND, v[1], m, 0), k, 0);
                k = bcNode(newNum(1));
                int b = mk(D_MUL, v[2], k, 3);
                return one(cvV(mk(D_OR, mk(D_OR, r, g, 0), b, 0)));
            }
            // the two bytes the other way round, as LovyanGFX keeps a
            // picture: RRRRRGGG in the low byte, GGGBBBBB in the high one
            int m = bcNode(newNum(0xF8));
            int r = mk(D_AND, v[0], m, 0);
            int k = bcNode(newNum(1));
            int gLow = mk(D_MUL, v[1], k, 5);
            m = bcNode(newNum(0x1C));
            k = bcNode(newNum(2048));
            int gHigh = mk(D_MUL, mk(D_AND, v[1], m, 0), k, 0);
            m = bcNode(newNum(0xF8));
            k = bcNode(newNum(32));
            int b = mk(D_MUL, mk(D_AND, v[2], m, 0), k, 0);
            return one(cvV(mk(D_OR, mk(D_OR, mk(D_OR, r, gLow, 0), gHigh, 0), b, 0)));
        }
    }
    }
    fail("this can't be computed for 8 pixels at a time");
    return one(cvS(e));
}

static bool holdsNodes(const SVal &v)
{
    return v.t == 'v' || v.t == 'c';
}

// if (...) return ...; with nothing else: the value returned, else -1
static int earlyReturn(int s)
{
    SStmt st = S->st.p[s];
    if (st.kind != S_IF || st.b >= 0)
        return -1;
    SStmt t = S->st.p[st.a];
    if (t.kind == S_BLOCK && t.count == 1)
        t = S->st.p[S->list.p[t.first]];
    return t.kind == S_RETURN ? t.expr : -1;
}

// the names a plain statement gives a value to: none may be a vector
static void checkPlain(int s)
{
    SStmt st = S->st.p[s];
    S->where = st.tok;
    if (st.kind == S_DECL || st.kind == S_ASSIGN)
    {
        Var *v = findVar(st.name, st.len);
        if ((st.kind == S_DECL && st.type != TY_INT) || (st.kind == S_ASSIGN && v != NULL && v->t != 's'))
            fail("if is for plain ints: use sel(mask, a, b) for vectors");
        if (st.expr >= 0 && ty(st.expr) != 's')
            fail("%.*s is a plain int: it can't hold 8 pixels", (int)st.len, st.name);
    }
    else if (st.kind == S_BLOCK)
    {
        for (int i = 0; i < st.count; i++)
            checkPlain(S->list.p[st.first + i]);
    }
    else if (st.kind == S_IF)
    {
        if (ty(st.expr) != 's')
            fail("if is for plain ints: use sel(mask, a, b) for vectors");
        checkPlain(st.a);
        if (st.b >= 0)
            checkPlain(st.b);
    }
    else
        fail("return inside an if: only `if (plain int condition) return ...;` on its own");
}

static void plainStatement(int s)
{
    RowItem it = {R_STMT, (int16_t)s};
    S->row.push(it);
    S->gen++;
}

// what a shader CRGB returns is an rgb888() / bgr888(), and that is
// used nowhere else: it is two values, stored one after the other
static void checkReturned(int root)
{
    if (S->rgb888 && S->dn.p[root].op != D_PAIR)
        fail("a shader CRGB returns rgb888(colour) or bgr888(colour)");
    for (int i = 0; i < S->dn.n; i++)
    {
        DNode d = S->dn.p[i];
        if ((d.a >= 0 && S->dn.p[d.a].op == D_PAIR) || (d.b >= 0 && S->dn.p[d.b].op == D_PAIR))
            fail("rgb888() and bgr888() are returned as they are: nothing can be computed from them");
    }
}

static void lowerStatement(int s)
{
    SStmt st = S->st.p[s];
    S->where = st.tok;
    if (S->variants.n > 0 && S->variants.p[S->variants.n - 1].cond == NULL)
        fail("statements after the last return");
    switch (st.kind)
    {
    case S_BLOCK:
        for (int i = 0; i < st.count; i++)
            lowerStatement(S->list.p[st.first + i]);
        return;
    case S_IF:
    {
        int value = earlyReturn(s);
        if (value < 0)
        {
            checkPlain(s);
            plainStatement(s);
            return;
        }
        // the whole row takes the short way
        if (ty(st.expr) != 's')
            fail("a row leaves early on a plain int condition: use sel() for a choice per pixel");
        SVal v = lo(expand(value));
        S->where = st.tok;
        if (v.t == 'c')
            fail(S->rgb888 ? "return a pixel: rgb888(colour)" : "return a pixel: rgb565(colour)");
        SBuf c = {NULL, 0, 0};
        un(&c, st.expr);
        S->strings.push(c.p);
        int root = vec(v.v);
        checkReturned(root);
        int i = S->variants.add();
        S->variants.p[i].cond = c.p;
        S->variants.p[i].root = (int16_t)root;
        RowItem it = {R_RETURN, (int16_t)i};
        S->row.push(it);
        return;
    }
    case S_RETURN:
    {
        SVal v = lo(expand(st.expr));
        S->where = st.tok;
        if (v.t == 'c')
            fail(S->rgb888 ? "return a pixel: rgb888(colour)" : "return a pixel: rgb565(colour)");
        int root = vec(v.v);
        checkReturned(root);
        int i = S->variants.add();
        S->variants.p[i].root = (int16_t)root;
        return;
    }
    }
    Var *known = findVar(st.name, st.len);
    if (st.kind == S_DECL)
    {
        if (known != NULL)
            fail("%.*s is already declared", (int)st.len, st.name);
        int i = S->vars.add();
        S->vars.p[i].name = st.name;
        S->vars.p[i].len = st.len;
        S->vars.p[i].t = st.type == TY_INT ? 's' : st.type == TY_VINT16 ? 'v'
                                                                         : 'c';
        known = &S->vars.p[i];
    }
    char t = known != NULL ? known->t : 's';
    if (t == 's')
    {
        if (st.expr >= 0 && ty(st.expr) != 's')
            fail("%.*s is a plain int: it can't hold 8 pixels", (int)st.len, st.name);
        plainStatement(s);
        return;
    }
    if (st.expr < 0)
        fail("%.*s needs a value", (int)st.len, st.name);
    SVal v = lo(expand(st.expr));
    S->where = st.tok;
    if (t == 'v' && v.t == 'c')
        fail("%.*s is a vint16: it can't hold a colour", (int)st.len, st.name);
    if (t == 'c' && v.t != 'c')
    {
        SVal c;
        memset(&c, 0, sizeof(c));
        c.t = 'c';
        c.ch[0] = c.ch[1] = c.ch[2] = v.v;
        v = c;
    }
    known = findVar(st.name, st.len); // the table may have moved
    known->val = v;
    known->set = true;
    known->gen = (int16_t)S->gen;
    if (holdsNodes(v))
    {
        if (v.t == 'v')
            S->stmtNodes.push(v.v.n);
        else
            for (int k = 0; k < 3; k++)
                if (v.ch[k].t == 'v')
                    S->stmtNodes.push(v.ch[k].n);
    }
}

// --------------------------------------------- operations, then registers
// "source": the values in the order the statements were written;
// otherwise each one when the result first needs it
static void linearize(Arr<Op> *ops, int root, bool sourceOrder)
{
    int n = S->dn.n;
    for (int i = 0; i < n; i++)
    {
        DNode *d = &S->dn.p[i];
        d->vid = -1;
        d->live = false;
        if (isLeaf(i))
            d->need = 0;
        else
        {
            int ka = d->a >= 0 ? S->dn.p[d->a].need : -1, kb = d->b >= 0 ? S->dn.p[d->b].need : -1;
            int k = ka > kb ? ka : kb;
            if (ka == kb && d->a >= 0 && d->b >= 0)
                k = ka + 1;
            if (k < 1)
                k = 1;
            d->need = (int8_t)(k > 100 ? 100 : k);
        }
    }
    S->dn.p[root].live = true;
    for (int i = root; i >= 0; i--)
        if (S->dn.p[i].live)
        {
            if (S->dn.p[i].a >= 0)
                S->dn.p[S->dn.p[i].a].live = true;
            if (S->dn.p[i].b >= 0)
                S->dn.p[S->dn.p[i].b].live = true;
        }
    int nvid = 0;
    Arr<int16_t> todo = {NULL, 0, 0};
    for (int pass = 0; pass <= S->stmtNodes.n; pass++)
    {
        int start = pass < S->stmtNodes.n ? S->stmtNodes.p[pass] : root;
        if (pass < S->stmtNodes.n && (!sourceOrder || !S->dn.p[start].live || isLeaf(start)))
            continue;
        if (isLeaf(start))
            break;
        todo.push((int16_t)start);
        while (todo.n > 0)
        {
            int at = todo.p[todo.n - 1];
            DNode d = S->dn.p[at];
            if (d.vid >= 0)
            {
                todo.n--;
                continue;
            }
            // what it needs first: the one taking most registers before the other
            int first = -1;
            if (d.a >= 0 && !isLeaf(d.a) && S->dn.p[d.a].vid < 0)
                first = d.a;
            if (d.b >= 0 && !isLeaf(d.b) && S->dn.p[d.b].vid < 0 && (first < 0 || S->dn.p[d.b].need > S->dn.p[first].need))
                first = d.b;
            if (first >= 0)
            {
                todo.push((int16_t)first);
                continue;
            }
            Op op;
            memset(&op, 0, sizeof(op));
            int leafVid = -1;
            int kids[2] = {d.a, d.b};
            for (int k = 0; k < 2; k++)
            {
                int c = kids[k];
                if (c < 0)
                    continue;
                if (!isLeaf(c))
                {
                    op.src[op.nsrc++] = S->dn.p[c].vid;
                    continue;
                }
                if (k == 1 && d.a == d.b)
                {
                    op.src[op.nsrc++] = (int16_t)leafVid;
                    continue;
                }
                Op load;
                memset(&load, 0, sizeof(load));
                load.kind = S->dn.p[c].op;
                load.k = S->dn.p[c].k;
                load.dst = (int16_t)nvid++;
                ops->push(load);
                leafVid = load.dst;
                op.src[op.nsrc++] = load.dst;
            }
            op.kind = d.op;
            op.k = d.k;
            op.dst = (int16_t)nvid++;
            S->dn.p[at].vid = op.dst;
            ops->push(op);
            todo.n--;
        }
    }
    todo.drop();
    if (S->dn.p[root].op == D_PAIR)
        return; // the pair is its own output
    Op out;
    memset(&out, 0, sizeof(out));
    out.kind = D_OUT;
    out.nsrc = 1;
    out.dst = -1;
    if (isLeaf(root))
    {
        Op load;
        memset(&load, 0, sizeof(load));
        load.kind = S->dn.p[root].op;
        load.k = S->dn.p[root].k;
        load.dst = (int16_t)nvid++;
        ops->push(load);
        out.src[0] = load.dst;
    }
    else
        out.src[0] = S->dn.p[root].vid;
    ops->push(out);
}

static void dropResult(Result *r)
{
    if (r->body.p != NULL)
        free(r->body.p);
    if (r->prologue.p != NULL)
        free(r->prologue.p);
    r->tape.drop();
    memset(r, 0, sizeof(*r));
}

struct Alloc
{
    Op *ops;
    int nops;
    Result *res;
    int16_t *regOf, *slotOf, *lastUse;
    int inReg[NQ];
    int freeReg[NQ], nFree;
    int freeSlot[16], nFreeSlot;
};

static void spillAccess(Alloc *a, const char *ins, int r, int slot)
{
    if (slot < 5)
        bprintf(&a->res->body, "%s q%d,a%d,0\n", ins, r, 8 + slot);
    else
    {
        bprintf(&a->res->body, "addi a13,a12,%d\n", 16 * (slot - 4));
        bprintf(&a->res->body, "%s q%d,a13,0\n", ins, r);
        a->res->nSpill++;
    }
    a->res->nSpill++;
}

// a register for a new value at operation i; when none is free, the value
// needed last leaves its register (for a slot if it is needed again)
static int takeRegister(Alloc *a, int i, const Op *op)
{
    if (a->nFree > 0)
    {
        int r = a->freeReg[0];
        a->nFree--;
        for (int k = 0; k < a->nFree; k++)
            a->freeReg[k] = a->freeReg[k + 1];
        return r;
    }
    int victim = -1, far = -1;
    for (int r = 0; r < NQ; r++)
    {
        int v = a->inReg[r];
        if (v < 0 || (op->nsrc > 0 && op->src[0] == v) || (op->nsrc > 1 && op->src[1] == v))
            continue;
        int next = 0x7fffffff;
        for (int j = i; j < a->nops; j++)
            if ((a->ops[j].nsrc > 0 && a->ops[j].src[0] == v) || (a->ops[j].nsrc > 1 && a->ops[j].src[1] == v))
            {
                next = j;
                break;
            }
        if (next > far || (next == far && v > victim))
        {
            far = next;
            victim = v;
        }
    }
    if (victim < 0)
        return -1;
    int r = a->regOf[victim];
    a->regOf[victim] = -1;
    a->inReg[r] = -1;
    if (far != 0x7fffffff && a->slotOf[victim] < 0)
    {
        int slot;
        if (a->nFreeSlot > 0)
        {
            slot = a->freeSlot[0];
            a->nFreeSlot--;
            for (int k = 0; k < a->nFreeSlot; k++)
                a->freeSlot[k] = a->freeSlot[k + 1];
        }
        else
            slot = a->res->nslots++;
        if (slot > 10)
            return -1;
        a->slotOf[victim] = (int16_t)slot;
        spillAccess(a, "ee.vst.128.ip", r, slot);
    }
    return r;
}

// The instructions for a list of operations, the `pins` most used ints kept
// in registers of their own. False: it does not fit.
static bool allocate(Arr<Op> *list, int pins, Result *res)
{
    Alloc a;
    memset(&a, 0, sizeof(a));
    a.ops = list->p;
    a.nops = list->n;
    a.res = res;
    int nv = 0;
    for (int i = 0; i < a.nops; i++)
        if (a.ops[i].dst >= nv)
            nv = a.ops[i].dst + 1;
    int16_t *work = (int16_t *)compile_alloc(sizeof(int16_t) * (3 * nv + 3));
    if (work == NULL)
        failNoMemory();
    a.regOf = work;
    a.slotOf = work + nv + 1;
    a.lastUse = work + 2 * nv + 2;
    for (int v = 0; v < nv; v++)
        a.regOf[v] = a.slotOf[v] = a.lastUse[v] = -1;
    for (int i = 0; i < a.nops; i++)
        for (int k = 0; k < a.ops[i].nsrc; k++)
            a.lastUse[a.ops[i].src[k]] = (int16_t)i;

    // the ints read most: -1 is the zero, the others a Bc
    int pinKey[NQ], pinCount[NQ], pinReg[NQ], npin = 0;
    if (pins > 0)
    {
        int keys = S->bc.n + 1;
        int16_t *count = (int16_t *)compile_alloc(sizeof(int16_t) * 2 * keys);
        if (count == NULL)
        {
            free(work);
            failNoMemory();
        }
        int16_t *order = count + keys;
        int seen = 0;
        memset(count, 0, sizeof(int16_t) * keys);
        for (int i = 0; i < a.nops; i++)
            if (a.ops[i].kind == D_BC || a.ops[i].kind == D_ZERO)
            {
                int key = a.ops[i].kind == D_ZERO ? 0 : a.ops[i].k + 1;
                if (count[key]++ == 0)
                    order[seen++] = (int16_t)key;
            }
        // the most read first; the first met first among equals
        for (int p = 0; p < pins && p < seen; p++)
        {
            int best = -1;
            for (int k = 0; k < seen; k++)
            {
                bool taken = false;
                for (int q = 0; q < npin; q++)
                    if (pinKey[q] == order[k])
                        taken = true;
                if (!taken && (best < 0 || count[order[k]] > count[best]))
                    best = order[k];
            }
            if (best < 0 || count[best] < 2)
                break;
            pinKey[npin] = best;
            pinCount[npin] = count[best];
            pinReg[npin] = NQ - 1 - npin;
            npin++;
        }
        free(count);
    }
    (void)pinCount;
    for (int r = 0; r < NQ; r++)
        a.inReg[r] = -1;
    a.nFree = NQ - npin;
    for (int r = 0; r < a.nFree; r++)
        a.freeReg[r] = r;
    for (int p = 0; p < npin; p++)
    {
        if (pinKey[p] == 0)
            bprintf(&res->prologue, "ee.zero.q q%d\n", pinReg[p]);
        else
        {
            bprintf(&res->prologue, "ee.vldbc.16.ip q%d,a3,2\n", pinReg[p]);
            res->tape.push((int16_t)(pinKey[p] - 1));
        }
    }
    int sar = -1;
    bool ok = true;
    for (int i = 0; i < a.nops && ok; i++)
    {
        Op *op = &a.ops[i];
        int sr[2] = {-1, -1};
        for (int k = 0; k < op->nsrc && ok; k++)
        {
            int s = op->src[k];
            if (a.regOf[s] < 0)
            {
                int r = takeRegister(&a, i, op);
                if (r < 0)
                {
                    ok = false;
                    break;
                }
                spillAccess(&a, "ee.vld.128.ip", r, a.slotOf[s]);
                a.regOf[s] = (int16_t)r;
                a.inReg[r] = s;
            }
        }
        if (!ok)
            break;
        for (int k = 0; k < op->nsrc; k++)
            sr[k] = a.regOf[op->src[k]];
        // the values read for the last time here give their registers back
        for (int k = 0; k < op->nsrc; k++)
        {
            int s = op->src[k];
            if (a.regOf[s] < 0 || a.lastUse[s] > i)
                continue;
            int r = a.regOf[s];
            a.regOf[s] = -1;
            if (a.inReg[r] == s)
            {
                a.inReg[r] = -1;
                for (int j = a.nFree; j > 0; j--)
                    a.freeReg[j] = a.freeReg[j - 1];
                a.freeReg[0] = r;
                a.nFree++;
            }
            if (a.slotOf[s] >= 0)
            {
                a.freeSlot[a.nFreeSlot++] = a.slotOf[s];
                a.slotOf[s] = -1;
            }
        }
        if (op->kind == D_PAIR)
        {
            // red and green of the 8 pixels, then their blue (bgr888: the other way)
            bprintf(&res->body, "ee.vst.128.ip q%d,a2,16\n", sr[0]);
            bprintf(&res->body, "ee.vst.128.ip q%d,a2,16\n", sr[1]);
            res->nPie += 2;
            continue;
        }
        if (op->kind == D_OUT)
        {
            bprintf(&res->body, "ee.vst.128.ip q%d,a2,16\n", sr[0]);
            res->nPie++;
            continue;
        }
        if (op->kind == D_BC || op->kind == D_ZERO)
        {
            int key = op->kind == D_ZERO ? 0 : op->k + 1, p = 0;
            while (p < npin && pinKey[p] != key)
                p++;
            if (p < npin)
            {
                a.regOf[op->dst] = (int16_t)pinReg[p];
                continue;
            }
        }
        Op live = *op; // the sources still in registers are not to be taken
        live.nsrc = 0;
        for (int k = 0; k < op->nsrc; k++)
            if (a.regOf[op->src[k]] >= 0)
                live.src[live.nsrc++] = op->src[k];
        int d = takeRegister(&a, i, &live);
        if (d < 0)
        {
            ok = false;
            break;
        }
        a.regOf[op->dst] = (int16_t)d;
        a.inReg[d] = op->dst;
        switch (op->kind)
        {
        case D_X:
            bprintf(&res->body, "ee.vld.128.ip q%d,a6,0\n", d);
            res->nLoad++;
            break;
        case D_BC:
            res->tape.push(op->k);
            bprintf(&res->body, "ee.vldbc.16.ip q%d,a7,2\n", d);
            res->nLoad++;
            break;
        case D_ZERO:
            bprintf(&res->body, "ee.zero.q q%d\n", d);
            res->nLoad++;
            break;
        case D_NOT:
            bprintf(&res->body, "ee.notq q%d,q%d\n", d, sr[0]);
            res->nPie++;
            break;
        case D_MUL:
            if (sar != op->k)
            {
                bprintf(&res->body, "ssai %d\n", op->k);
                res->nOther++;
                sar = op->k;
            }
            bprintf(&res->body, "ee.vmul.s16 q%d,q%d,q%d\n", d, sr[0], sr[1]);
            res->nPie++;
            break;
        case D_LUT:
            // the vector unit can't index: the 8 indexes go to memory, 8
            // ordinary loads replace them by the table's values
            bprintf(&res->body, "ee.vst.128.ip q%d,a4,0\n", sr[0]);
            for (int lane = 0; lane < 8; lane++)
            {
                bprintf(&res->body, "l16ui a13,a4,%d\n", 2 * lane);
                bprintf(&res->body, "addx2 a13,a13,a%d\n", 14 + op->k);
                bprintf(&res->body, "l16si a13,a13,0\n");
                bprintf(&res->body, "s16i a13,a4,%d\n", 2 * lane);
            }
            bprintf(&res->body, "ee.vld.128.ip q%d,a4,0\n", d);
            res->nPie += 2;
            res->nOther += 32;
            break;
        default:
        {
            static const char *const names[] = {"", "", "", "ee.vadds.s16", "ee.vsubs.s16", "ee.vmin.s16", "ee.vmax.s16",
                                                "ee.vcmp.eq.s16", "ee.vcmp.lt.s16", "ee.vcmp.gt.s16", "ee.andq", "ee.orq", "ee.xorq"};
            bprintf(&res->body, "%s q%d,q%d,q%d\n", names[op->kind], d, sr[0], sr[1]);
            res->nPie++;
            break;
        }
        }
    }
    free(work);
    if (!ok)
        return false;
    // the next 8 pixels: 8 more in the x of every lane
    bput(&res->body, "ee.vld.128.ip q0,a6,0\nee.vldbc.16.ip q1,a7,2\nee.vadds.s16 q0,q0,q1\nee.vst.128.ip q0,a6,0\n");
    res->tape.push(-1);
    res->nLoad += 2;
    res->nPie += 2;
    res->pins = npin;
    res->perBlock = res->nPie + res->nLoad + res->nSpill + res->nOther + 3; // + the tape's start, the count and its branch
    res->nOther += 3;
    return true;
}

static void compileVariants()
{
    for (int v = 0; v < S->variants.n; v++)
    {
        Result best;
        memset(&best, 0, sizeof(best));
        bool found = false;
        for (int order = 0; order < 2; order++)
        {
            Arr<Op> ops = {NULL, 0, 0};
            linearize(&ops, S->variants.p[v].root, order == 1);
            for (int pins = 0; pins <= 6; pins++)
            {
                Result r;
                memset(&r, 0, sizeof(r));
                if (allocate(&ops, pins, &r) && (!found || r.perBlock < best.perBlock))
                {
                    dropResult(&best);
                    best = r;
                    best.sourceOrder = order == 1;
                    found = true;
                }
                else
                    dropResult(&r);
            }
            ops.drop();
        }
        if (!found)
        {
            S->where = 0;
            fail("the shader keeps too many values at once for the 8 vector registers: split it in two");
        }
        S->variants.p[v].r = best;
        if (best.nslots > S->nslots)
            S->nslots = best.nslots;
    }
}

// ----------------------------------------------------------- what is written
// A new line of what is written: line `n` of the script, for the messages
// of the compiler (the statements copied from the shader keep their own
// line, the rest has the shader's first).
static void ln(SBuf *b, int n, const char *fmt, ...)
{
    char tmp[200];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (len >= (int)sizeof(tmp))
        len = sizeof(tmp) - 1;
    bprintf(b, "\n%c%d%c", SHADER_LINE_MARK, n, SHADER_LINE_MARK);
    bputn(b, tmp, len);
}

static void writeStatement(SBuf *b, int s, int indent)
{
    SStmt st = S->st.p[s];
    int line = S->tok.p[st.tok].line;
    switch (st.kind)
    {
    case S_DECL:
        ln(b, line, "%*sint %.*s", indent, "", (int)st.len, st.name);
        if (st.expr >= 0)
        {
            bput(b, " = ");
            un(b, st.expr);
        }
        bput(b, ";");
        break;
    case S_ASSIGN:
        ln(b, line, "%*s%.*s = ", indent, "", (int)st.len, st.name);
        un(b, st.expr);
        bput(b, ";");
        break;
    case S_BLOCK:
        for (int i = 0; i < st.count; i++)
            writeStatement(b, S->list.p[st.first + i], indent);
        break;
    default:
        ln(b, line, "%*sif (", indent, "");
        un(b, st.expr);
        bput(b, ")");
        ln(b, line, "%*s{", indent, "");
        writeStatement(b, st.a, indent + 3);
        ln(b, line, "%*s}", indent, "");
        if (st.b >= 0)
        {
            ln(b, line, "%*selse", indent, "");
            ln(b, line, "%*s{", indent, "");
            writeStatement(b, st.b, indent + 3);
            ln(b, line, "%*s}", indent, "");
        }
        break;
    }
}

static bool plainText(const char *t)
{
    if (t[0] == '(' && t[1] == '-')
        return true; // (-12)
    for (; *t != 0; t++)
        if (!isIna_zA_Z_0_9((unsigned char)*t))
            return false;
    return true;
}

static void generate(int line, int lastLine)
{
    SBuf *o = &S->out;
    int nl = S->nameLen;
    const char *nm = S->name;
    bprintf(o, " // shader %.*s:", nl, nm);
    for (int v = 0; v < S->variants.n; v++)
    {
        Result *r = &S->variants.p[v].r;
        bprintf(o, "%s %d instructions for 8 pixels (%d PIE, %d loads, %d to and from slots, %d ordinary; %d ints read)",
                v > 0 ? ";" : "", r->perBlock, r->nPie, r->nLoad, r->nSpill, r->nOther, r->tape.n);
    }
    if (!helperWritten)
    {
        ln(o, line, "__ASM__ uint16_t *sh_align16(uint16_t *sh_p)");
        ln(o, line, "{");
        const char *const lines[] = {"entry a1,32", "addi a2,a2,15", "movi a3,-16", "and a2,a2,a3", "retw.n"};
        for (int i = 0; i < 5; i++)
            ln(o, line, "\"%s\"", lines[i]);
        ln(o, line, "}");
    }
    if (S->rgb888 && !copy888Written)
    {
        // n pixels of the line to the picture, 3 bytes each, from byte o:
        // each 8 are 8 values with the first two bytes, then 8 with the third.
        // The same for a CRGB picture and a uint8_t one (@: their labels).
        // On a picture whose bytes start on 4, 8 pixels at a time: their 24
        // bytes put together in registers (r0 g0 b0 r1, g1 b1 r2 g2, b2 r3
        // g3 b3 for each 4) and stored as 6 words; the rest, or a picture
        // that starts elsewhere, one byte at a time
        const char *const lines[] = {"entry a1,32", "add a2,a2,a3", "extui a6,a2,0,2", "bnez a6,@_block",
                                     "movi a15,8",
                                     "@_fast:", "blt a5,a15,@_block",
                                     // pixels 0-3: a6 = r0 g0 r1 g1, a7 = b0 . b1 ., a8 = r2 g2 r3 g3, a9 = b2 . b3 .
                                     "l32i a6,a4,0", "l32i a7,a4,16", "l32i a8,a4,4", "l32i a9,a4,20",
                                     "extui a10,a6,0,16", "slli a11,a7,16", "or a10,a10,a11", "extui a11,a6,16,8",
                                     "slli a11,a11,24", "or a10,a10,a11", "s32i a10,a2,0",
                                     "extui a10,a6,24,8", "srli a11,a7,8", "or a10,a10,a11", "slli a11,a8,16",
                                     "or a10,a10,a11", "s32i a10,a2,4",
                                     "extui a10,a9,0,8", "extui a11,a8,16,16", "slli a11,a11,8", "or a10,a10,a11",
                                     "extui a11,a9,16,8", "slli a11,a11,24", "or a10,a10,a11", "s32i a10,a2,8",
                                     // pixels 4-7
                                     "l32i a6,a4,8", "l32i a7,a4,24", "l32i a8,a4,12", "l32i a9,a4,28",
                                     "extui a10,a6,0,16", "slli a11,a7,16", "or a10,a10,a11", "extui a11,a6,16,8",
                                     "slli a11,a11,24", "or a10,a10,a11", "s32i a10,a2,12",
                                     "extui a10,a6,24,8", "srli a11,a7,8", "or a10,a10,a11", "slli a11,a8,16",
                                     "or a10,a10,a11", "s32i a10,a2,16",
                                     "extui a10,a9,0,8", "extui a11,a8,16,16", "slli a11,a11,8", "or a10,a10,a11",
                                     "extui a11,a9,16,8", "slli a11,a11,24", "or a10,a10,a11", "s32i a10,a2,20",
                                     "addi a4,a4,32", "addi a2,a2,24", "addi a5,a5,-8", "bnez a5,@_fast", "retw.n",
                                     // one byte at a time
                                     "@_block:", "movi a6,8",
                                     "@_px:", "l16ui a7,a4,0", "l8ui a8,a4,16", "s8i a7,a2,0", "srli a7,a7,8",
                                     "s8i a7,a2,1", "s8i a8,a2,2", "addi a4,a4,2", "addi a2,a2,3", "addi a5,a5,-1",
                                     "beqz a5,@_end", "addi a6,a6,-1", "bnez a6,@_px", "addi a4,a4,16",
                                     "j @_block", "@_end:", "retw.n"};
        for (int pt = 0; pt < 2; pt++)
        {
            const char *label = pt == 0 ? "sh_copy888c" : "sh_copy888b";
            ln(o, line, "__ASM__ void sh_copy888(%s *sh_d, int sh_o, uint16_t *sh_l, int sh_n)", pt == 0 ? "CRGB" : "uint8_t");
            ln(o, line, "{");
            for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
            {
                const char *at = strchr(lines[i], '@');
                if (at == NULL)
                    ln(o, line, "\"%s\"", lines[i]);
                else
                    ln(o, line, "\"%.*s%s%s\"", (int)(at - lines[i]), lines[i], label, at + 1);
            }
            ln(o, line, "}");
        }
    }
    for (int v = 0; v < S->variants.n; v++)
        ln(o, line, "s_int sh_%.*s_tape%d[%d];", nl, nm, v, S->variants.p[v].r.tape.n);
    // the 8 indexes of a lut(), the 8 x, the slots, and room to start on 16 bytes
    ln(o, line, "s_int sh_%.*s_ws[%d];", nl, nm, 8 * (2 + S->nslots) + 8);
    // rgb888: two values for each pixel
    ln(o, line, "uint16_t sh_%.*s_line[%d];", nl, nm, (S->rgb888 ? 2 : 1) * SHADER_CHUNK + 8);

    // the plain ints, once per row, and the tapes
    ln(o, line, "int sh_%.*s_row(int %.*s)", nl, nm, S->yLen, S->yname);
    ln(o, line, "{");
    for (int v = 0; v < S->variants.n; v++)
        ln(o, line, "   sh_%.*s_tape%d[%d] = 8;", nl, nm, v, S->variants.p[v].r.tape.n - 1);
    for (int i = 0; i < S->row.n; i++)
    {
        RowItem it = S->row.p[i];
        if (it.kind == R_STMT)
            writeStatement(o, it.idx, 3);
        else if (it.kind == R_RETURN)
        {
            ln(o, line, "   if (");
            bput(o, S->variants.p[it.idx].cond);
            bput(o, ")");
            ln(o, line, "   {");
            ln(o, line, "      return %d;", it.idx);
            ln(o, line, "   }");
        }
        else
        {
            // through a local int unless it is a name or a number: the value is
            // computed once, at the place of the statement that needs it
            const char *text = S->bc.p[it.idx].text;
            bool direct = plainText(text), used = false;
            for (int v = 0; v < S->variants.n && !used; v++)
                for (int k = 0; k < S->variants.p[v].r.tape.n; k++)
                    if (S->variants.p[v].r.tape.p[k] == it.idx)
                        used = true;
            if (!used)
                continue;
            if (!direct)
            {
                ln(o, line, "   int sh_b%d = ", it.idx);
                bput(o, text);
                bput(o, ";");
            }
            for (int v = 0; v < S->variants.n; v++)
                for (int k = 0; k < S->variants.p[v].r.tape.n; k++)
                    if (S->variants.p[v].r.tape.p[k] == it.idx)
                    {
                        ln(o, line, "   sh_%.*s_tape%d[%d] = ", nl, nm, v, k);
                        if (direct)
                            bput(o, text);
                        else
                            bprintf(o, "sh_b%d", it.idx);
                        bput(o, ";");
                    }
        }
    }
    ln(o, line, "   return %d;", S->variants.n - 1);
    ln(o, line, "}");

    // the pixels: a2 the line, a3 the tape, a4 the work space, a5 the count
    // of 8 pixels; a6 the 8 x, a7 the place in the tape, a8-a12 the slots,
    // a13 scratch, a14 and a15 the tables
    for (int v = 0; v < S->variants.n; v++)
    {
        Result *r = &S->variants.p[v].r;
        ln(o, line, "__ASM__ void sh_%.*s_px%d(uint16_t *sh_d, s_int *sh_t, s_int *sh_s, int sh_n)", nl, nm, v);
        ln(o, line, "{");
        ln(o, line, "\"entry a1,32\"");
        ln(o, line, "\"addi a6,a4,16\"");
        for (int k = 0; k < r->nslots && k < 5; k++)
            ln(o, line, "\"addi a%d,a4,%d\"", 8 + k, 32 + 16 * k);
        for (int t = 0; t < S->ntables; t++)
            ln(o, line, "\"l32r a%d,@_%.*s\"", 14 + t, S->tableLen[t], S->tables[t]);
        for (int part = 0; part < 2; part++)
        {
            if (part == 1)
            {
                ln(o, line, "\"sh_%.*s_loop%d:\"", nl, nm, v);
                ln(o, line, "\"mov a7,a3\"");
            }
            const char *p = part == 0 ? r->prologue.p : r->body.p;
            while (p != NULL && *p != 0)
            {
                const char *e = strchr(p, '\n');
                ln(o, line, "\"%.*s\"", (int)(e - p), p);
                p = e + 1;
            }
        }
        ln(o, line, "\"addi a5,a5,-1\"");
        ln(o, line, "\"bnez a5,sh_%.*s_loop%d\"", nl, nm, v);
        ln(o, line, "\"retw.n\"");
        ln(o, line, "}");
    }

    // the rows: 128 pixels at a time in the line, then copied to the picture.
    // A shader CRGB takes a CRGB picture or a uint8_t one, 3 bytes a pixel:
    // the two functions for each (a function is found by its arguments' types)
    const char *const pixels[2] = {S->rgb888 ? "CRGB" : "uint16_t", "uint8_t"};
    for (int pt = 0; pt < (S->rgb888 ? 2 : 1); pt++)
    {
        const char *pixel = pixels[pt];
        ln(o, line, "void sh_%.*s_rows(%s *sh_dst, int sh_w, int sh_y0, int sh_y1)", nl, nm, pixel);
        ln(o, line, "{");
        ln(o, line, "   uint16_t *sh_line = sh_align16(sh_%.*s_line);", nl, nm);
        ln(o, line, "   s_int *sh_ws = sh_align16(sh_%.*s_ws);", nl, nm);
        ln(o, line, "   int sh_at = 0;");
        ln(o, line, "   for (int sh_y = sh_y0; sh_y < sh_y1; sh_y++)");
        ln(o, line, "   {");
        ln(o, line, "      int sh_way = sh_%.*s_row(sh_y);", nl, nm);
        ln(o, line, "      int sh_x = 0;");
        ln(o, line, "      while (sh_x < sh_w)");
        ln(o, line, "      {");
        ln(o, line, "         int sh_n = sh_w - sh_x;");
        ln(o, line, "         if (sh_n > %d)", SHADER_CHUNK);
        ln(o, line, "         {");
        ln(o, line, "            sh_n = %d;", SHADER_CHUNK);
        ln(o, line, "         }");
        ln(o, line, "         for (int sh_i = 0; sh_i < 8; sh_i++)");
        ln(o, line, "         {");
        ln(o, line, "            sh_ws[8 + sh_i] = sh_x + sh_i;");
        ln(o, line, "         }");
        for (int v = 0; v < S->variants.n; v++)
        {
            ln(o, line, "         if (sh_way == %d)", v);
            ln(o, line, "         {");
            ln(o, line, "            sh_%.*s_px%d(sh_line, sh_%.*s_tape%d, sh_ws, (sh_n + 7) >> 3);", nl, nm, v, nl, nm, v);
            ln(o, line, "         }");
        }
        if (S->rgb888)
            ln(o, line, "         sh_copy888(sh_dst, sh_at * 3, sh_line, sh_n);");
        else
        {
            ln(o, line, "         for (int sh_i = 0; sh_i < sh_n; sh_i++)");
            ln(o, line, "         {");
            ln(o, line, "            sh_dst[sh_at + sh_i] = sh_line[sh_i];");
            ln(o, line, "         }");
        }
        ln(o, line, "         sh_at = sh_at + sh_n;");
        ln(o, line, "         sh_x = sh_x + sh_n;");
        ln(o, line, "      }");
        ln(o, line, "   }");
        ln(o, line, "}");
        ln(o, line, "void sh_%.*s_shade(%s *sh_dst, int sh_w, int sh_h)", nl, nm, pixel);
        ln(o, line, "{");
        ln(o, line, "   sh_%.*s_rows(sh_dst, sh_w, 0, sh_h);", nl, nm);
        if (pt == 0 && S->rgb888)
            ln(o, line, "}");
    }
    // the last closing brace is on the shader's own last line
    ln(o, line == lastLine ? line : lastLine, "}");
}

static void translate(const char *text, int line, int lastLine)
{
    lex(text + 6, line, text);
    S->ti = 0;
    // uint16_t name(vint16 x, int y) {, or CRGB
    S->rgb888 = isWord("CRGB");
    S->ti++;
    S->where = S->ti;
    if (cur()->kind != T_ID)
        fail("the shader's name is expected here");
    S->name = cur()->s;
    S->nameLen = cur()->len;
    for (int i = 0; i < shaderNames.size(); i++)
        if ((int)strlen(shaderNames[i]) == S->nameLen && memcmp(shaderNames[i], S->name, S->nameLen) == 0)
            fail("a shader of this name already exists");
    S->ti++;
    expectOp('(');
    S->where = S->ti;
    if (!isWord("vint16"))
        fail("a shader is `shader uint16_t name(vint16 x, int y)`: x for the 8 pixels, y for their row");
    S->ti++;
    S->where = S->ti;
    if (cur()->kind != T_ID)
        fail("a name for x is expected here");
    S->xname = cur()->s;
    S->xLen = cur()->len;
    S->ti++;
    expectOp(',');
    S->where = S->ti;
    if (!isWord("int"))
        fail("a shader is `shader uint16_t name(vint16 x, int y)`: x for the 8 pixels, y for their row");
    S->ti++;
    S->where = S->ti;
    if (cur()->kind != T_ID)
        fail("a name for y is expected here");
    S->yname = cur()->s;
    S->yLen = cur()->len;
    S->ti++;
    expectOp(')');
    expectOp('{');
    while (!isOp('}'))
    {
        S->where = S->ti;
        if (cur()->kind == T_EOF)
            fail("} expected");
        S->top.push((int16_t)pStmt());
    }
    S->ti++;

    int i = S->vars.add();
    S->vars.p[i].name = S->xname;
    S->vars.p[i].len = (uint16_t)S->xLen;
    S->vars.p[i].t = 'v';
    S->vars.p[i].set = true;
    S->vars.p[i].val = one(cvV(mk(D_X, -1, -1, 0)));
    i = S->vars.add();
    S->vars.p[i].name = S->yname;
    S->vars.p[i].len = (uint16_t)S->yLen;
    S->vars.p[i].t = 's';
    for (int k = 0; k < S->top.n; k++)
        lowerStatement(S->top.p[k]);
    S->where = S->tok.n - 2;
    if (S->variants.n == 0 || S->variants.p[S->variants.n - 1].cond != NULL)
        fail(S->rgb888 ? "the shader must end with `return rgb888(colour);`" : "the shader must end with `return rgb565(colour);`");
    compileVariants();
    generate(line, lastLine);
}

// The translation recurses over the shader's expressions, a few hundred
// bytes of stack a level, and it starts deep in the parser (the tokenizer
// meets the shader while the parser is inside an expression): on an ESP32 it
// runs on a stack of its own, a task of a moment, so that a sketch's loop()
// stack (8 KB) is enough.
struct TranslateJob
{
    const char *text;
    int line, lastLine;
    volatile int result;
    void *done;              // a binary semaphore, given when the translation ends
    volatile bool finished;  // set after the give: the semaphore can go
};

static void translateNow(TranslateJob *job)
{
    if (setjmp(S->jmp) == 0)
        translate(job->text, job->line, job->lastLine);
    else
        job->result = 2;
}

#if defined(ESP_PLATFORM)
#define SHADER_STACK 16384
static void translateTask(void *arg)
{
    TranslateJob *job = (TranslateJob *)arg;
    translateNow(job);
    xSemaphoreGive((SemaphoreHandle_t)job->done);
    job->finished = true;
    vTaskDelete(NULL);
}
#endif

static void runTranslation(TranslateJob *job)
{
#if defined(ESP_PLATFORM)
    // Waiting is a loop: a wait can end early. SolarOS, for one, suspends
    // and resumes the compiling task to spread the load (vTaskSuspend() /
    // vTaskResume() end a block); a task notification would also wake on any
    // other notification sent to the compiling task.
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    TaskHandle_t h = NULL;
    if (done != NULL)
    {
        job->done = done;
        job->finished = false;
        if (xTaskCreatePinnedToCore(translateTask, "shader", SHADER_STACK, job, uxTaskPriorityGet(NULL), &h,
                                    xPortGetCoreID()) == pdPASS)
        {
            while (xSemaphoreTake(done, portMAX_DELAY) != pdTRUE)
                ;
            while (!job->finished)
                vTaskDelay(1);
            vSemaphoreDelete(done);
            return;
        }
        vSemaphoreDelete(done);
    }
    // no room for the stack: on this one, then
#endif
    translateNow(job);
}

static void releaseState()
{
    S->tok.drop();
    S->ex.drop();
    S->args.drop();
    S->st.drop();
    S->list.drop();
    S->top.drop();
    S->vars.drop();
    S->dn.drop();
    S->bc.drop();
    S->row.drop();
    for (int v = 0; v < S->variants.n; v++)
        dropResult(&S->variants.p[v].r);
    S->variants.drop();
    S->stmtNodes.drop();
    for (int i = 0; i < S->strings.n; i++)
        free(S->strings.p[i]);
    S->strings.drop();
    free(S);
    S = NULL;
}
#else
static void failNoMemory() {}
#endif // SHADER_AVAILABLE
} // namespace

int shaderDefinition(Script *script, int line, Token *error)
{
    SBuf text = {NULL, 0, 0};
    int found = readFunction(script, &text);
    if (found == 0 || text.p == NULL)
    {
        if (text.p != NULL)
            free(text.p);
        return 0;
    }
    keptTexts.push_back(text.p);
    *error = Token(TokenShaderError, EOF_VARTYPE, line);
    error->pos = 1;
    error->lineref = text.p;
    if (found == 2)
    {
        snprintf(lastError, sizeof(lastError), "the } that ends the shader is missing");
        return 2;
    }
    if (found == 3)
    {
        snprintf(lastError, sizeof(lastError), "a shader gives uint16_t pixels (rgb565) or CRGB (rgb888): shader uint16_t name(vint16 x, int y)");
        return 2;
    }
#if !SHADER_AVAILABLE
    snprintf(lastError, sizeof(lastError), "a shader needs an ESP32-S3 (PIE instructions)");
    return 2;
#else
    int lastLine = line;
    for (const char *c = text.p; *c != 0; c++)
        if (*c == '\n')
            lastLine++;
    S = (State *)compile_alloc(sizeof(State));
    if (S == NULL)
    {
        snprintf(lastError, sizeof(lastError), "not enough memory to translate the shader");
        return 2;
    }
    memset(S, 0, sizeof(State));
    TranslateJob job = {text.p, line, lastLine, 1, NULL, false};
    runTranslation(&job);
    int result = job.result;
    if (result == 2)
    {
        snprintf(lastError, sizeof(lastError), "%s", S->msg);
        if (S->where >= 0 && S->where < S->tok.n)
        {
            STok *t = &S->tok.p[S->where];
            error->line = t->line;
            error->lineref = (char *)t->lineStart;
            error->pos = (uint8_t)(t->s - t->lineStart + 1);
        }
        if (S->out.p != NULL)
            free(S->out.p);
    }
    else
    {
        char *name = (char *)malloc(S->nameLen + 1);
        if (name != NULL)
        {
            memcpy(name, S->name, S->nameLen);
            name[S->nameLen] = 0;
            shaderNames.push_back(name);
        }
        keptTexts.push_back(S->out.p);
        generatedTexts.push_back(S->out.p);
        helperWritten = true;
        if (S->rgb888)
            copy888Written = true;
        script->insert(S->out.p);
    }
    releaseState();
    return result;
#endif
}

bool shaderCall(Script *script, bool rows)
{
    if (shaderNames.size() == 0)
        return false;
    SBuf args = {NULL, 0, 0};
    int read = 0, depth = 0, lastComma = -1;
    char c;
    do
    {
        c = script->nextChar();
        read++;
    } while (c == ' ' || c == '\t' || c == '\n' || c == '\r');
    bool ok = c == '(';
    while (ok)
    {
        c = script->nextChar();
        read++;
        if (c == EOF_TEXT || args.len > 400)
            ok = false;
        else if (c == ')' && depth == 0)
            break;
        else
        {
            if (c == '(' || c == '[')
                depth++;
            if (c == ')' || c == ']')
                depth--;
            if (c == ',' && depth == 0)
                lastComma = args.len;
            bputn(&args, &c, 1);
        }
    }
    // the last argument: a shader's name?
    const char *name = NULL;
    if (ok && lastComma >= 0)
    {
        char *last = args.p + lastComma + 1;
        while (*last == ' ' || *last == '\t' || *last == '\n' || *last == '\r')
            last++;
        int len = (int)strlen(last);
        while (len > 0 && (last[len - 1] == ' ' || last[len - 1] == '\t' || last[len - 1] == '\n' || last[len - 1] == '\r'))
            len--;
        for (int i = 0; i < shaderNames.size(); i++)
            if ((int)strlen(shaderNames[i]) == len && memcmp(shaderNames[i], last, len) == 0)
                name = shaderNames[i];
    }
    if (name == NULL)
    {
        for (int i = 0; i < read; i++)
            script->previousChar();
        if (args.p != NULL)
            free(args.p);
        return false;
    }
    SBuf call = {NULL, 0, 0};
    bprintf(&call, " sh_%s_%s(", name, rows ? "rows" : "shade");
    bputn(&call, args.p, lastComma);
    bput(&call, ")");
    free(args.p);
    keptTexts.push_back(call.p);
    script->insert(call.p);
    return true;
}

void shaderErrorDetail(char *into, int size)
{
    snprintf(into, size, "%s", lastError);
}

void shaderCopyLine(char *into, int size, const char *line)
{
    int n = 0;
    bool mark = false;
    for (; *line != 0 && *line != '\n' && n < size - 1; line++)
    {
        if (*line == SHADER_LINE_MARK)
            mark = !mark;
        else if (!mark)
            into[n++] = *line;
    }
    into[n] = 0;
}

void shaderKeepGenerated(bool on)
{
    keepGenerated = on;
}

const char *shaderGenerated()
{
    if (generatedTexts.size() == 0)
        return generatedCopy;
    if (generatedCopy != NULL)
        free(generatedCopy);
    size_t total = 1;
    for (int i = 0; i < generatedTexts.size(); i++)
        total += strlen(generatedTexts[i]) + 1;
    generatedCopy = (char *)malloc(total);
    if (generatedCopy == NULL)
        return NULL;
    char *d = generatedCopy;
    for (int i = 0; i < generatedTexts.size(); i++)
    {
        // without the line numbers
        bool mark = false;
        for (const char *t = generatedTexts[i]; *t != 0; t++)
        {
            if (*t == SHADER_LINE_MARK)
                mark = !mark;
            else if (!mark)
                *d++ = *t;
        }
        *d++ = '\n';
    }
    *d = 0;
    return generatedCopy;
}

void shaderRelease()
{
    if (keepGenerated)
        shaderGenerated();
    for (int i = 0; i < keptTexts.size(); i++)
        free(keptTexts[i]);
    keptTexts.clear();
    generatedTexts.clear();
}

static void forgetShaders()
{
    shaderRelease();
    for (int i = 0; i < shaderNames.size(); i++)
        free(shaderNames[i]);
    shaderNames.clear();
    helperWritten = false;
    copy888Written = false;
    lastError[0] = 0;
}

void shaderNewScript()
{
    // also what a compile that failed, or one driven by hand, left behind
    forgetShaders();
    if (generatedCopy != NULL)
        free(generatedCopy);
    generatedCopy = NULL;
}

void shaderReset()
{
    forgetShaders();
    if (!keepGenerated && generatedCopy != NULL)
    {
        free(generatedCopy);
        generatedCopy = NULL;
    }
}
