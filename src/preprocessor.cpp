// preprocessor.cpp: the # lines and the macros with parameters (see
// preprocessor.h).
#include "preprocessor.h"
#include "binding.h"
#include "shader.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// In a macro's text, a parameter: one of these, then its number from 1. The
// argument with its own macros replaced; as it is written (next to ##); in
// quotes (after #).
#define PARAM_MARK '\x04'
#define PARAM_RAW_MARK '\x05'
#define PARAM_STRING_MARK '\x06'

#define MACRO_PARAMS_MOST 32
#define MACRO_DEPTH_MOST 32       // macros inside macros
#define MACRO_TEXT_MOST (64 * 1024) // what one call may become

extern int pos_in_line;

namespace
{
struct PBuf
{
    char *p;
    int len, cap;
    bool failed;
};

void put(PBuf *b, const char *s, int n)
{
    if (b->failed)
        return;
    if (b->len + n + 1 > b->cap)
    {
        int cap = b->cap ? b->cap * 2 : 64;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *p = (char *)realloc(b->p, cap);
        if (p == NULL)
        {
            b->failed = true;
            return;
        }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}
void put(PBuf *b, char c) { put(b, &c, 1); }
char *textOf(PBuf *b)
{
    static char none[1] = "";
    return b->p != NULL ? b->p : none;
}
void drop(PBuf *b)
{
    free(b->p);
    memset(b, 0, sizeof(*b));
}

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

// ---- the first error ----
bool failed = false;
int failedLine;
int failedPos;
char *failedText; // the script's line
char failedWhy[120];

void fail(int line, int pos, char *text, const char *format, ...)
{
    if (failed)
        return;
    failed = true;
    failedLine = line;
    failedPos = pos;
    failedText = text;
    va_list args;
    va_start(args, format);
    vsnprintf(failedWhy, sizeof(failedWhy), format, args);
    va_end(args);
}
// (where the tokenizer is)
int whereLine, wherePos;
char *whereText;
void here()
{
    whereLine = _token_line;
    wherePos = pos_in_line;
    whereText = line_ref;
}
#define FAIL(...) fail(whereLine, wherePos, whereText, __VA_ARGS__)
// In a shader's text, which is read apart: the place goes with the lines.
bool follow = false;
void followLine()
{
    char *next = whereText != NULL ? strchr(whereText, '\n') : NULL;
    if (next != NULL)
        whereText = next + 1;
    whereLine++;
}

// ---- the #ifs open ----
struct Condition
{
    int line, pos;
    char *text;
    bool taken;   // one of its parts has been read
    bool hasElse; // #else has come
};
vect<Condition> conditions;
// 0: the lines are read. Otherwise they are left out, until the #else,
// #elif or #endif of the last condition; more than 1 inside #ifs left out.
int leftOut = 0;

// what the macro calls became: the script's text while it is read
vect<char *> expansions;
int callPosition = 0;  // see macroPosition()
int afterPosition = 0; // the position in the line after the call

int findDefine(const char *s, int n)
{
    for (int i = 0; i < define_list.size(); i++)
    {
        const char *name = all_text.getText(define_list[i].name);
        if (name[0] == s[0] && strncmp(name, s, n) == 0 && name[n] == 0)
            return i;
    }
    return -1;
}
int wordLength(const char *s)
{
    int n = 0;
    if (isIna_zA_Z_((unsigned char)s[0]))
        while (isIna_zA_Z_0_9((unsigned char)s[n]))
            n++;
    return n;
}

// ---- the macros ----
// the macros being replaced: not replaced again inside their own text
struct Inside
{
    int define;
    const Inside *up;
};
bool isInside(const Inside *in, int define)
{
    for (; in != NULL; in = in->up)
        if (in->define == define)
            return true;
    return false;
}
// "..." or '...' at s: its length (an apostrophe alone: 1)
int quotedLength(const char *s)
{
    int n = 1;
    while (s[n] != 0 && s[n] != '\n' && s[n] != s[0])
        n += s[n] == '\\' && s[n + 1] != 0 && s[n + 1] != '\n' ? 2 : 1;
    return s[n] == s[0] ? n + 1 : s[0] == '\'' ? 1 : n;
}

bool expand(PBuf *out, const char *s, const Inside *in, int depth);

// The arguments of a call, s after its "(": each a text in args (no end:
// PBuf). Returns what follows the ")", NULL when it is missing.
const char *readArguments(const char *s, vect<char *> *args, int named, bool variadic)
{
    PBuf one = {NULL, 0, 0, false};
    int depth = 0;
    for (;;)
    {
        if (*s == 0)
        {
            drop(&one);
            return NULL;
        }
        if (*s == '"' || *s == '\'')
        {
            int n = quotedLength(s);
            put(&one, s, n);
            s += n;
            continue;
        }
        const bool more = *s == ',' && depth == 0 && !(variadic && args->size() >= named - 1);
        if ((*s == ')' && depth == 0) || more)
        {
            const char *t = textOf(&one);
            while (blank(*t) || *t == '\n')
                t++;
            int n = (int)strlen(t);
            while (n > 0 && (blank(t[n - 1]) || t[n - 1] == '\n'))
                n--;
            char *kept = (char *)malloc(n + 1);
            if (kept == NULL)
            {
                drop(&one);
                return NULL;
            }
            memcpy(kept, t, n);
            kept[n] = 0;
            args->push_back(kept);
            drop(&one);
            s++;
            if (!more)
                return s;
            continue;
        }
        if (*s == '(' || *s == '[' || *s == '{')
            depth++;
        if ((*s == ')' || *s == ']' || *s == '}') && depth > 0)
            depth--;
        put(&one, *s == '\n' || *s == '\r' ? ' ' : *s);
        s++;
    }
}

void freeArguments(vect<char *> *args)
{
    for (int i = 0; i < args->size(); i++)
        free((*args)[i]);
    args->clear();
}

// A call of the macro d with these arguments, all its macros replaced.
bool expandCall(PBuf *out, int d, vect<char *> *args, const Inside *in, int depth)
{
    const char *name = all_text.getText(define_list[d].name);
    const bool variadic = (define_list[d].params & MACRO_VARIADIC) != 0;
    const int params = (define_list[d].params & ~MACRO_VARIADIC) - 1;
    // `f()` has no argument, or one that is empty
    if (args->size() == 1 && params == 0 && (*args)[0][0] == 0)
        freeArguments(args);
    if (variadic && args->size() == params - 1)
        args->push_back(strdup("")); // nothing for the ...
    if (args->size() != params)
    {
        FAIL("the macro %s takes %d argument%s%s, %d given", name, variadic ? params - 1 : params,
             (variadic ? params - 1 : params) == 1 ? "" : "s", variadic ? " or more" : "", args->size());
        return false;
    }
    if (depth > MACRO_DEPTH_MOST)
    {
        FAIL("too many macros inside one another (%s)", name);
        return false;
    }
    PBuf body = {NULL, 0, 0, false};
    bool ok = true;
    for (const char *s = all_text.getText(define_list[d].content); *s != 0 && ok; s++)
    {
        if (*s != PARAM_MARK && *s != PARAM_RAW_MARK && *s != PARAM_STRING_MARK)
        {
            put(&body, *s);
            continue;
        }
        const char kind = *s++;
        const char *arg = (*args)[(unsigned char)*s - 1];
        if (kind == PARAM_MARK)
            ok = expand(&body, arg, in, depth + 1);
        else if (kind == PARAM_RAW_MARK)
            put(&body, arg, (int)strlen(arg));
        else
        {
            put(&body, '"');
            bool inside = false;
            for (; *arg != 0; arg++)
            {
                if (*arg == '"')
                    inside = !inside;
                if (*arg == '"' || (*arg == '\\' && inside))
                {
                    put(&body, '\\');
                    if (*arg == '\\' && arg[1] != 0)
                    {
                        put(&body, *arg++);
                        if (*arg == '"' || *arg == '\\')
                            put(&body, '\\');
                    }
                }
                put(&body, *arg);
            }
            put(&body, '"');
        }
    }
    if (ok)
    {
        const Inside self = {d, in};
        ok = expand(out, textOf(&body), &self, depth + 1);
    }
    if (body.failed || out->failed)
    {
        FAIL("not enough memory for the macro %s", name);
        ok = false;
    }
    if (out->len > MACRO_TEXT_MOST)
    {
        FAIL("the macro %s becomes too long a text", name);
        ok = false;
    }
    drop(&body);
    return ok;
}

// The text s with its macros replaced, added to out.
bool expand(PBuf *out, const char *s, const Inside *in, int depth)
{
    if (depth > MACRO_DEPTH_MOST)
    {
        FAIL("too many macros inside one another");
        return false;
    }
    const bool places = follow && depth == 0;
    const char *lineStart = s;
    while (*s != 0)
    {
        if (places && *s == '\n')
        {
            followLine();
            lineStart = s + 1;
        }
        if (*s == '"' || *s == '\'')
        {
            const int n = quotedLength(s);
            put(out, s, n);
            s += n;
            continue;
        }
        if (*s == '/' && (s[1] == '/' || s[1] == '*'))
        {
            // (a shader's text has its comments)
            const char *e = s[1] == '/' ? strchr(s, '\n') : strstr(s + 2, "*/");
            const int n = e == NULL ? (int)strlen(s) : (int)(e - s) + (s[1] == '/' ? 0 : 2);
            put(out, s, n);
            for (int k = 0; places && k < n; k++)
                if (s[k] == '\n')
                {
                    followLine();
                    lineStart = s + k + 1;
                }
            s += n;
            continue;
        }
        if (isIn0_9((unsigned char)*s))
        {
            // 0x10, 1.5
            while (isIna_zA_Z_0_9((unsigned char)*s) || *s == '.')
                put(out, *s++);
            continue;
        }
        const bool kept = *s == MACRO_KEEP_MARK;
        const int n = wordLength(kept ? s + 1 : s);
        if (n == 0)
        {
            put(out, *s++);
            continue;
        }
        if (kept)
        {
            put(out, s, n + 1);
            s += n + 1;
            continue;
        }
        const int d = findDefine(s, n);
        const char *after = s + n;
        if (places)
            wherePos = (int)(s - lineStart) + 1;
        if (d >= 0 && isInside(in, d))
        {
            put(out, MACRO_KEEP_MARK);
            put(out, s, n);
            s = after;
            continue;
        }
        if (d >= 0 && define_list[d].params == 0)
        {
            const Inside self = {d, in};
            if (!expand(out, all_text.getText(define_list[d].content), &self, depth + 1))
                return false;
            s = after;
            continue;
        }
        if (d >= 0)
        {
            const char *open = after;
            while (blank(*open) || *open == '\n')
                open++;
            if (*open == '(')
            {
                vect<char *> args;
                const int count = (define_list[d].params & ~MACRO_VARIADIC) - 1;
                after = readArguments(open + 1, &args, count, (define_list[d].params & MACRO_VARIADIC) != 0);
                bool ok = after != NULL;
                if (!ok)
                    FAIL("the ) of the macro %.*s is missing", n, s);
                else
                    ok = expandCall(out, d, &args, in, depth);
                freeArguments(&args);
                if (!ok)
                    return false;
                // the same number of lines (a shader's text)
                for (const char *c = s; c < after; c++)
                    if (*c == '\n')
                    {
                        put(out, '\n');
                        if (places)
                        {
                            followLine();
                            lineStart = c + 1;
                        }
                    }
                s = after;
                continue;
            }
        }
        put(out, s, n);
        s = after;
    }
    return true;
}

// ---- #if ----
// The value of an #if's expression, C's priorities: numbers, defined, !, ~,
// * / %, + -, << >>, comparisons, &, |, &&, ||.
struct Reader
{
    const char *s;
    bool ok;
};
void skipBlanks(Reader *r)
{
    while (blank(*r->s) || *r->s == '\n')
        r->s++;
}
const struct
{
    const char *text;
    int level;
} operators[] = {{"||", 1}, {"&&", 2}, {"==", 5}, {"!=", 5}, {"<=", 6}, {">=", 6}, {"<<", 7}, {">>", 7},
                 {"|", 3},  {"&", 4},  {"<", 6},  {">", 6},  {"+", 8},  {"-", 8},  {"*", 9},  {"/", 9},  {"%", 9}};
int64_t valueOf(Reader *r, int level, int depth);

int64_t oneValue(Reader *r, int depth)
{
    skipBlanks(r);
    const char c = *r->s;
    if (depth > MACRO_DEPTH_MOST)
    {
        r->ok = false;
        return 0;
    }
    if (c == '!' || c == '~' || c == '-' || c == '+')
    {
        r->s++;
        const int64_t v = oneValue(r, depth + 1);
        return c == '!' ? !v : c == '~' ? ~v : c == '-' ? -v : v;
    }
    if (c == '(')
    {
        r->s++;
        const int64_t v = valueOf(r, 1, depth + 1);
        skipBlanks(r);
        if (*r->s == ')')
            r->s++;
        else
            r->ok = false;
        return v;
    }
    if (c == '\'' && r->s[1] != 0 && r->s[1] != '\\' && r->s[2] == '\'')
    {
        r->s += 3;
        return (unsigned char)r->s[-2];
    }
    if (isIn0_9((unsigned char)c))
    {
        char *end;
        const bool binary = c == '0' && (r->s[1] == 'b' || r->s[1] == 'B');
        const bool hexa = c == '0' && (r->s[1] == 'x' || r->s[1] == 'X');
        const int64_t v = binary ? strtoll(r->s + 2, &end, 2) : strtoll(r->s, &end, hexa ? 16 : 10);
        while (*end == 'u' || *end == 'U' || *end == 'l' || *end == 'L')
            end++;
        if (*end == '.' || isIna_zA_Z_0_9((unsigned char)*end))
            r->ok = false;
        r->s = end;
        return v;
    }
    if (c == MACRO_KEEP_MARK)
        r->s++;
    const int n = wordLength(r->s);
    if (n == 0)
        r->ok = false;
    r->s += n;
    return 0; // a name that no #define gives
}

int64_t valueOf(Reader *r, int level, int depth)
{
    int64_t v = oneValue(r, depth);
    while (r->ok)
    {
        skipBlanks(r);
        int o = 0;
        const int count = (int)(sizeof(operators) / sizeof(operators[0]));
        while (o < count && strncmp(r->s, operators[o].text, strlen(operators[o].text)) != 0)
            o++;
        if (o == count || operators[o].level < level)
            break;
        const char *t = operators[o].text;
        r->s += strlen(t);
        const int64_t w = valueOf(r, operators[o].level + 1, depth + 1);
        const char a = t[0], b = t[1];
        if ((a == '/' || a == '%') && (w == 0 || w == -1))
        {
            // (the smallest number by -1 stops a computer)
            if (w == 0)
                r->ok = false;
            v = w == 0 ? 0 : a == '/' ? (int64_t)(0 - (uint64_t)v) : 0;
            continue;
        }
        if (b == a && (a == '<' || a == '>') && (w < 0 || w > 63))
        {
            r->ok = false;
            continue;
        }
        v = a == '|'   ? (b != 0 ? v != 0 || w != 0 : v | w)
            : a == '&' ? (b != 0 ? v != 0 && w != 0 : v & w)
            : a == '=' ? v == w
            : a == '!' ? v != w
            : a == '<' ? (b == '=' ? v <= w : b == '<' ? (int64_t)((uint64_t)v << w) : v < w)
            : a == '>' ? (b == '=' ? v >= w : b == '>' ? v >> w : v > w)
            : a == '+' ? (int64_t)((uint64_t)v + (uint64_t)w)
            : a == '-' ? (int64_t)((uint64_t)v - (uint64_t)w)
            : a == '*' ? (int64_t)((uint64_t)v * (uint64_t)w)
            : a == '/' ? v / w
                       : v % w;
    }
    return v;
}

bool conditionValue(const char *s, bool *value)
{
    // `defined X` and `defined(X)` before the macros are replaced
    PBuf known = {NULL, 0, 0, false}, text = {NULL, 0, 0, false};
    while (*s != 0)
    {
        const int n = wordLength(s);
        if (n == 0)
        {
            put(&known, *s++);
            continue;
        }
        if (n == 7 && strncmp(s, "defined", 7) == 0)
        {
            s += 7;
            while (blank(*s))
                s++;
            const bool open = *s == '(';
            if (open)
                s++;
            while (blank(*s))
                s++;
            const int m = wordLength(s);
            const bool is = m > 0 && findDefine(s, m) >= 0;
            s += m;
            while (open && blank(*s))
                s++;
            if (m == 0 || (open && *s != ')'))
            {
                FAIL("defined is followed by a name: defined(NAME)");
                drop(&known);
                return false;
            }
            if (open)
                s++;
            put(&known, is ? " 1 " : " 0 ", 3);
            continue;
        }
        put(&known, s, n);
        s += n;
    }
    bool ok = expand(&text, textOf(&known), NULL, 0);
    if (ok)
    {
        Reader r = {textOf(&text), true};
        *value = valueOf(&r, 1, 0) != 0;
        skipBlanks(&r);
        ok = r.ok && *r.s == 0;
        if (!ok)
            FAIL("the condition of this #if can't be computed: whole numbers, names of #define, defined(NAME)");
    }
    drop(&known);
    drop(&text);
    return ok;
}

// ---- the lines ----
// `NAME value` or `NAME(a, b) text`, comments gone
void defineLine(const char *s)
{
    const int n = wordLength(s);
    if (n == 0)
    {
        FAIL("#define is followed by a name");
        return;
    }
    const char *name = s;
    s += n;
    char *params[MACRO_PARAMS_MOST];
    int lengths[MACRO_PARAMS_MOST];
    int count = -1; // not a macro with parameters
    bool variadic = false;
    if (*s == '(')
    {
        s++;
        count = 0;
        for (;;)
        {
            while (blank(*s))
                s++;
            if (*s == ')' && count == 0)
                break;
            const int m = variadic ? 0 : wordLength(s);
            if (m == 0 && !variadic && strncmp(s, "...", 3) == 0)
            {
                variadic = true;
                params[count] = (char *)"__VA_ARGS__";
                lengths[count] = 11;
                s += 3;
            }
            else if (m == 0)
            {
                FAIL("the parameters of the macro %.*s are names: #define %.*s(a, b) ...", n, name, n, name);
                return;
            }
            else
            {
                params[count] = (char *)s;
                lengths[count] = m;
                s += m;
            }
            count++;
            while (blank(*s))
                s++;
            if (*s == ')')
                break;
            if (*s != ',' || count == MACRO_PARAMS_MOST)
            {
                if (*s == ',')
                    FAIL("a macro has %d parameters at most", MACRO_PARAMS_MOST);
                else
                    FAIL("the ) after the parameters of the macro %.*s is missing", n, name);
                return;
            }
            s++;
        }
        s++;
    }
    while (blank(*s) || *s == '\n')
        s++;
    PBuf content = {NULL, 0, 0, false};
    if (count < 0)
        put(&content, s, (int)strlen(s));
    bool glued = false; // ## came just before
    while (count >= 0 && *s != 0)
    {
        if (*s == '"' || *s == '\'')
        {
            const int m = quotedLength(s);
            put(&content, s, m);
            s += m;
            glued = false;
            continue;
        }
        if (*s == '#' && s[1] == '#')
        {
            while (content.len > 0 && blank(content.p[content.len - 1]))
                content.p[--content.len] = 0;
            // a parameter just before: as it is written
            if (content.len >= 2 && content.p[content.len - 2] == PARAM_MARK)
                content.p[content.len - 2] = PARAM_RAW_MARK;
            s += 2;
            while (blank(*s))
                s++;
            glued = true;
            continue;
        }
        const bool string = *s == '#';
        const char *word = s + (string ? 1 : 0);
        while (string && blank(*word))
            word++;
        const int m = wordLength(word);
        int k = 0;
        while (k < count && !(m == lengths[k] && strncmp(word, params[k], m) == 0))
            k++;
        if (m > 0 && k < count)
        {
            put(&content, string ? PARAM_STRING_MARK : glued ? PARAM_RAW_MARK : PARAM_MARK);
            put(&content, (char)(k + 1));
        }
        else if (string)
        {
            FAIL("# in the macro %.*s is followed by one of its parameters", n, name);
            drop(&content);
            return;
        }
        else if (m > 0)
            put(&content, word, m);
        else if (isIn0_9((unsigned char)*s))
        {
            while (isIna_zA_Z_0_9((unsigned char)*s) || *s == '.')
                put(&content, *s++);
            glued = false;
            continue;
        }
        else
            put(&content, *s);
        glued = false;
        s = m > 0 ? word + m : s + 1;
    }
    while (content.len > 0 && (blank(content.p[content.len - 1]) || content.p[content.len - 1] == '\n'))
        content.p[--content.len] = 0;
    if (content.failed)
        FAIL("not enough memory for the macro %.*s", n, name);
    else
        defineSet(name, n, textOf(&content), count < 0 ? 0 : (count + 1) | (variadic ? MACRO_VARIADIC : 0));
    drop(&content);
}

// #include "net.h" or <net.h>: no file is read, the name is one of the
// sketch's headers (binding.h's scriptHeaderBegin()), whose functions and
// variables the script has from here on.
void includeLine(const char *s)
{
    const char close = *s == '"' ? '"' : *s == '<' ? '>' : 0;
    const char *end = close != 0 ? strchr(s + 1, close) : NULL;
    if (end == NULL || end == s + 1)
    {
        FAIL("#include is followed by a header's name, as in #include \"net.h\"");
        return;
    }
    const int n = (int)(end - s - 1);
    if (scriptHeaderInclude(s + 1, n))
        return;
    // the library's own, there when the sketch has switched them on
    if (n == 5 && strncmp(s + 1, "net.h", 5) == 0)
    {
        FAIL("#include \"net.h\": the network is not in this program; its sketch needs the line #define USE_SCRIPT_NET "
             "before its #include");
        return;
    }
    char names[160];
    if (scriptHeaderNames(names, sizeof(names)))
        FAIL("#include \"%.*s\": this program does not have it; it has %s", n, s + 1, names);
    else
        FAIL("#include \"%.*s\": this program has no header, and can't read another file into the script", n, s + 1);
}

// A # line, what follows the #, its comments gone.
void doLine(char *s)
{
    // (the marks above have no place in a script)
    for (char *c = s; *c != 0; c++)
        if (*c >= 1 && *c <= PARAM_STRING_MARK)
            *c = ' ';
    while (blank(*s))
        s++;
    const int n = wordLength(s);
    const char *word = s;
    s += n;
    while (blank(*s))
        s++;
    auto is = [&](const char *w) { return (int)strlen(w) == n && strncmp(word, w, n) == 0; };
    const bool ifdef = is("ifdef"), ifndef = is("ifndef");
    if (ifdef || ifndef || is("if"))
    {
        if (leftOut > 0)
        {
            leftOut++;
            return;
        }
        Condition c = {whereLine, wherePos, whereText, false, false};
        bool value = false;
        if (ifdef || ifndef)
        {
            const int m = wordLength(s);
            if (m == 0)
                FAIL("#%.*s is followed by a name", n, word);
            value = (m > 0 && findDefine(s, m) >= 0) == ifdef;
        }
        else
            conditionValue(s, &value);
        c.taken = value;
        conditions.push_back(c);
        leftOut = value ? 0 : 1;
        return;
    }
    if (is("elif") || is("else"))
    {
        if (leftOut > 1)
            return;
        if (conditions.size() == 0)
        {
            FAIL("#%.*s without its #if", n, word);
            return;
        }
        Condition *c = conditions.backptr();
        if (c->hasElse)
        {
            FAIL("#%.*s after the #else of this #if", n, word);
            return;
        }
        bool value = !c->taken;
        if (is("else"))
            c->hasElse = true;
        else if (value)
            conditionValue(s, &value);
        c->taken = c->taken || value;
        leftOut = value ? 0 : 1;
        return;
    }
    if (is("endif"))
    {
        if (leftOut > 1)
        {
            leftOut--;
            return;
        }
        if (conditions.size() == 0)
        {
            FAIL("#endif without its #if");
            return;
        }
        conditions.pop_back();
        leftOut = 0;
        return;
    }
    if (leftOut > 0)
        return;
    if (is("define"))
        defineLine(s);
    else if (is("undef"))
    {
        const int m = wordLength(s);
        if (m == 0)
            FAIL("#undef is followed by a name");
        const int d = m > 0 ? findDefine(s, m) : -1;
        if (d >= 0)
            define_list.erase(d);
    }
    else if (is("error"))
        FAIL("#error %s", s);
    else if (is("include"))
        includeLine(s);
    else if (n > 0 && !is("pragma") && !is("warning"))
        FAIL("#%.*s is not known: #define, #undef, #if, #ifdef, #ifndef, #elif, #else, #endif, #error", n, word);
    else if (n == 0 && *s != 0)
        FAIL("a # is followed by define, if, ifdef...");
}

// ---- in the script ----
// the next character, the lines counted
char take(Script *script, bool countLines)
{
    const char c = script->nextChar();
    if (c == '\n')
    {
        if (countLines)
            _token_line++;
        line_ref = script->currentCharPtr() + 1;
        pos_in_line = 0;
    }
    else
        pos_in_line++;
    return c;
}

// The rest of a line, without its end, which is left to read; a \ at the
// end goes on with the next one, a comment is a space. (kept NULL: read only.)
void readLine(Script *script, bool countLines, PBuf *kept)
{
    char quote = 0;
    char c = script->nextChar();
    for (;;)
    {
        if (c == '\n' || c == EOF_TEXT)
        {
            script->previousChar();
            return;
        }
        pos_in_line++;
        if (c == '\\' && kept != NULL)
        {
            char d = script->nextChar();
            const bool carriage = d == '\r';
            if (carriage)
                d = script->nextChar();
            if (d == '\n')
            {
                if (countLines)
                    _token_line++;
                line_ref = script->currentCharPtr() + 1;
                pos_in_line = 0;
                put(kept, ' ');
                c = script->nextChar();
                continue;
            }
            put(kept, '\\');
            if (quote != 0 && !carriage && d != EOF_TEXT)
            {
                put(kept, d);
                pos_in_line++;
                d = script->nextChar();
            }
            c = d;
            continue;
        }
        if (quote != 0)
        {
            if (c == quote)
                quote = 0;
        }
        else if (c == '"' || (c == '\'' && kept != NULL))
            quote = c;
        else if (c == '/')
        {
            const char d = script->nextChar();
            if (d == '/')
            {
                do
                    c = script->nextChar();
                while (c != '\n' && c != EOF_TEXT);
                continue;
            }
            if (d == '*')
            {
                char before = 0;
                while ((c = take(script, countLines)) != EOF_TEXT && !(before == '*' && c == '/'))
                    before = c;
                if (c == EOF_TEXT)
                    continue;
                if (kept != NULL)
                    put(kept, ' ');
                c = script->nextChar();
                continue;
            }
            if (kept != NULL)
                put(kept, c);
            c = d;
            continue;
        }
        if (kept != NULL)
            put(kept, c);
        c = script->nextChar();
    }
}
} // namespace

void preprocessorNewScript()
{
    failed = false;
    scriptHeadersNewScript();
    conditions.clear();
    leftOut = 0;
    callPosition = afterPosition = 0;
    for (int i = 0; i < expansions.size(); i++)
        free(expansions[i]);
    expansions.clear();
}

void preprocessorEnd()
{
    if (conditions.size() == 0)
        return;
    Condition *c = conditions.backptr();
    fail(c->line, c->pos, c->text, "the #endif of this #if is missing");
    conditions.clear();
}

void preprocessorLine(Script *script, bool countLines)
{
    PBuf line = {NULL, 0, 0, false};
    here();
    readLine(script, countLines, &line);
    doLine(textOf(&line));
    drop(&line);
    while (leftOut > 0)
    {
        // on the end of a line: the next one
        char c = take(script, countLines);
        if (c == EOF_TEXT)
        {
            script->previousChar();
            return;
        }
        do
            c = take(script, countLines);
        while (blank(c));
        if (c == '#')
        {
            here();
            readLine(script, countLines, &line);
            doLine(textOf(&line));
            drop(&line);
            continue;
        }
        script->previousChar();
        if (c == '\n')
        {
            // an empty line: its end is read again, and counted once
            if (countLines)
                _token_line--;
        }
        else if (c != EOF_TEXT)
            readLine(script, countLines, NULL);
    }
}

int macroUse(Script *script, char *deb, char *end, bool countLines)
{
    const int d = findDefine(deb, (int)(end - deb) + 1);
    if (d < 0)
        return 0;
    if (define_list[d].params == 0)
    {
        char *content = all_text.getText(define_list[d].content);
        if (content[0] == 0)
            return 1;
        // a name in it that is a #define too: all replaced here (A that is
        // B that is A ends), and the common case, a number, is read as it is
        bool names = false;
        for (const char *s = content; *s != 0 && !names;)
        {
            const int n = *s == '"' || *s == '\'' ? quotedLength(s) : 0;
            const int w = wordLength(s);
            if (w > 0)
                names = findDefine(s, w) >= 0;
            s += n > 0 ? n : w > 0 ? w : 1;
        }
        if (!names)
        {
            script->insert(content);
            return 1;
        }
        here();
        PBuf out = {NULL, 0, 0, false};
        const Inside self = {d, NULL};
        if (!expand(&out, content, &self, 0) || out.p == NULL)
        {
            drop(&out);
            return 1;
        }
        expansions.push_back(out.p);
        script->insert(out.p);
        return 1;
    }
    here();
    // its ( can be further, on another line even
    int read = 0;
    char c;
    do
    {
        c = script->nextChar();
        read++;
    } while (blank(c) || c == '\n' || c == MACRO_END_MARK);
    if (c != '(')
    {
        while (read-- > 0)
            script->previousChar();
        return 0;
    }
    while (read-- > 0)
        script->previousChar();
    const int position = pos_in_line;
    pos_in_line = position + (int)(end - deb);
    while ((c = take(script, countLines)) != '(')
        ;
    PBuf call = {NULL, 0, 0, false};
    int depth = 1;
    while (depth > 0)
    {
        c = take(script, countLines);
        if (c == MACRO_END_MARK)
            continue;
        if (c == EOF_TEXT)
        {
            script->previousChar();
            FAIL("the ) of the macro %.*s is missing", (int)(end - deb) + 1, deb);
            drop(&call);
            return 1;
        }
        if (c == '"' || c == '\'')
        {
            const char quote = c;
            put(&call, c);
            while ((c = take(script, countLines)) != quote && c != '\n' && c != EOF_TEXT)
            {
                put(&call, c);
                if (c == '\\' && (c = take(script, countLines)) != EOF_TEXT)
                    put(&call, c);
                if (c == EOF_TEXT)
                    break;
            }
            if (c == EOF_TEXT)
                script->previousChar();
            else
                put(&call, c == '\n' ? ' ' : c);
            continue;
        }
        if (c == '/')
        {
            const char n = script->nextChar();
            script->previousChar();
            if (n == '/')
            {
                while (c != '\n' && c != EOF_TEXT)
                    c = take(script, countLines);
                if (c == EOF_TEXT)
                    script->previousChar();
                put(&call, ' ');
                continue;
            }
            if (n == '*')
            {
                take(script, countLines);
                char before = 0;
                while ((c = take(script, countLines)) != EOF_TEXT && !(before == '*' && c == '/'))
                    before = c;
                if (c == EOF_TEXT)
                    script->previousChar();
                put(&call, ' ');
                continue;
            }
        }
        depth += c == '(' ? 1 : c == ')' ? -1 : 0;
        put(&call, c);
    }
    vect<char *> args;
    PBuf out = {NULL, 0, 0, false};
    const bool variadic = (define_list[d].params & MACRO_VARIADIC) != 0;
    const char *rest = readArguments(textOf(&call), &args, (define_list[d].params & ~MACRO_VARIADIC) - 1, variadic);
    if (rest == NULL)
        FAIL("the arguments of the macro %.*s can't be read", (int)(end - deb) + 1, deb);
    else if (expandCall(&out, d, &args, NULL, 0))
    {
        put(&out, MACRO_END_MARK);
        if (!out.failed)
        {
            expansions.push_back(out.p);
            script->insert(out.p);
            out.p = NULL;
            callPosition = position;
            afterPosition = pos_in_line;
        }
    }
    freeArguments(&args);
    drop(&call);
    drop(&out);
    return 1;
}

void macroEnd()
{
    callPosition = 0;
    pos_in_line = afterPosition;
}

int macroPosition()
{
    return callPosition;
}

// some lines of a shader, which start at this line of the script
static bool expandLines(PBuf *out, PBuf *lines, int line, char *text)
{
    whereLine = line;
    whereText = text;
    follow = true;
    const bool ok = expand(out, textOf(lines), NULL, 0);
    follow = false;
    drop(lines);
    return ok;
}

char *preprocessShader(const char *text, int line)
{
    bool macros = strchr(text, '#') != NULL;
    for (int i = 0; i < define_list.size() && !macros; i++)
        macros = define_list[i].params != 0;
    if (!macros || failed)
        return NULL;
    PBuf lines = {NULL, 0, 0, false}, one = {NULL, 0, 0, false}, out = {NULL, 0, 0, false};
    const int open = conditions.size();
    // where what is in lines starts
    int linesAt = line;
    char *linesText = (char *)text;
    whereLine = line;
    bool comment = false; // in one that goes on with the next line
    for (const char *s = text; *s != 0 && !failed;)
    {
        const char *end = strchr(s, '\n');
        if (end == NULL)
            end = s + strlen(s);
        const char *first = s;
        while (blank(*first))
            first++;
        whereText = (char *)s;
        wherePos = (int)(first - s) + 1;
        int blanked = 1;
        if (*first == '#' && !comment)
        {
            // the line, and those a \ at its end goes on with
            for (;;)
            {
                const char *last = end;
                while (last > first && blank(last[-1]))
                    last--;
                const bool more = *end == '\n' && last > first && last[-1] == '\\';
                put(&one, first, (int)(last - first) - (more ? 1 : 0));
                if (!more)
                    break;
                put(&one, ' ');
                first = end + 1;
                end = strchr(first, '\n');
                if (end == NULL)
                    end = first + strlen(first);
                blanked++;
            }
            for (char *c = one.p; c != NULL && *c != 0; c++)
            {
                if (*c == '"' || *c == '\'')
                    c += quotedLength(c) - 1;
                else if (c[0] == '/' && c[1] == '/')
                    *c = 0;
                else if (c[0] == '/' && c[1] == '*')
                {
                    char *close = strstr(c + 2, "*/");
                    if (close == NULL)
                        *c = 0;
                    else
                        memset(c, ' ', close + 2 - c);
                }
                if (*c == 0)
                    break;
            }
            // what was read so far has the #defines of before
            const int hereLine = whereLine;
            char *hereText = whereText;
            const int herePos = wherePos;
            if (!expandLines(&out, &lines, linesAt, linesText))
                break;
            whereLine = linesAt = hereLine;
            whereText = linesText = hereText;
            wherePos = herePos;
            doLine(textOf(&one) + 1);
            drop(&one);
        }
        else
        {
            for (const char *c = s; c < end; c++)
            {
                if (comment)
                    comment = !(c[0] == '*' && c[1] == '/');
                else if (c[0] == '/' && c[1] == '/')
                    break;
                else if (c[0] == '/' && c[1] == '*')
                {
                    comment = true;
                    c++;
                }
            }
            if (leftOut == 0)
                put(&lines, s, (int)(end - s));
        }
        whereLine += blanked;
        while (*end == '\n' && blanked-- > 0)
            put(&lines, '\n');
        s = *end == '\n' ? end + 1 : end;
    }
    bool ok = !failed && expandLines(&out, &lines, linesAt, linesText);
    if (ok && conditions.size() != open)
    {
        whereLine = line;
        whereText = (char *)text;
        wherePos = 1;
        FAIL("an #if of this function has no #endif, or an #endif no #if");
        ok = false;
    }
    drop(&lines);
    drop(&one);
    if (!ok || out.failed || out.p == NULL)
    {
        drop(&out);
        return NULL;
    }
    // the names kept as they are need no mark here
    char *to = out.p;
    for (const char *from = out.p; *from != 0; from++)
        if (*from != MACRO_KEEP_MARK)
            *to++ = *from;
    *to = 0;
    return out.p;
}

bool preprocessorError(Token *at, char *into, int size)
{
    if (!failed)
        return false;
    *at = Token(TokenUnknown, EOF_VARTYPE, failedLine);
    at->pos = (uint8_t)(failedPos > 255 ? 255 : failedPos);
    at->lineref = failedText;
    snprintf(into, size, "%s", failedWhy);
    return true;
}
