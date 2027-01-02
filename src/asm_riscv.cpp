// asm_riscv.cpp: Xtensa assembly text to RISC-V machine code (asm_riscv.h).
#include "asm_riscv.h"
#if ASM_TARGET_RISCV
#include "asm_pie_riscv.h"
#include "parser_define.h"
#include "string_functions.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
enum
{
    rZero = 0,
    rRa = 1,
    rSp = 2,
    rT0 = 5,
    rT1 = 6,
    rT2 = 7,
    rS0 = 8,
    rS1 = 9,
    rA0 = 10,
    rA6 = 16,
    rA7 = 17,
    rS2 = 18,
    rS11 = 27,
    rT3 = 28,
    rT4 = 29,
    rT5 = 30,
    rT6 = 31
};
const int rTemp = rT0, rTemp2 = rT3, rCount = rT4, rShift = rT5, rBool = rT6;
const int fTemp = 28; // ft8

vect<uint32_t> *out = NULL;
uint32_t base = 0;
const RiscvLabels *names = NULL;
char *problem = NULL;

void fail(const char *line, const char *why)
{
    if (problem == NULL)
        problem = string_format("\"%s\": %s", line, why);
}

// ---- the instructions ----
void put(uint32_t code) { out->push_back(code); }
uint32_t here() { return base + (uint32_t)out->size() * 4; }

void typeR(uint32_t op, int f3, int f7, int rd, int rs1, int rs2)
{
    put(op | (uint32_t)rd << 7 | (uint32_t)f3 << 12 | (uint32_t)rs1 << 15 | (uint32_t)rs2 << 20 | (uint32_t)f7 << 25);
}
void typeI(uint32_t op, int f3, int rd, int rs1, int imm)
{
    put(op | (uint32_t)rd << 7 | (uint32_t)f3 << 12 | (uint32_t)rs1 << 15 | (uint32_t)(imm & 0xFFF) << 20);
}
void typeS(uint32_t op, int f3, int rs2, int rs1, int imm)
{
    put(op | (uint32_t)(imm & 0x1F) << 7 | (uint32_t)f3 << 12 | (uint32_t)rs1 << 15 | (uint32_t)rs2 << 20 |
        (uint32_t)((imm >> 5) & 0x7F) << 25);
}
uint32_t bitsB(int off)
{
    return (uint32_t)((off >> 11) & 1) << 7 | (uint32_t)((off >> 1) & 0xF) << 8 | (uint32_t)((off >> 5) & 0x3F) << 25 |
           (uint32_t)((off >> 12) & 1) << 31;
}
uint32_t bitsJ(int off)
{
    return (uint32_t)((off >> 12) & 0xFF) << 12 | (uint32_t)((off >> 11) & 1) << 20 | (uint32_t)((off >> 1) & 0x3FF) << 21 |
           (uint32_t)((off >> 20) & 1) << 31;
}
void lui(int rd, uint32_t upper) { put(0x37 | (uint32_t)rd << 7 | (upper & 0xFFFFF000u)); }
void addi(int rd, int rs, int imm) { typeI(0x13, 0, rd, rs, imm); }
void add(int rd, int a, int b) { typeR(0x33, 0, 0, rd, a, b); }
void sub(int rd, int a, int b) { typeR(0x33, 0, 0x20, rd, a, b); }
void slli(int rd, int rs, int n) { typeI(0x13, 1, rd, rs, n); }
void srli(int rd, int rs, int n) { typeI(0x13, 5, rd, rs, n); }
void srai(int rd, int rs, int n) { typeI(0x13, 5, rd, rs, 0x400 | n); }
void mv(int rd, int rs)
{
    if (rd != rs)
        addi(rd, rs, 0);
}
bool fits12(int v) { return v >= -2048 && v <= 2047; }
void li(int rd, int32_t v)
{
    if (fits12(v))
    {
        addi(rd, rZero, v);
        return;
    }
    const uint32_t upper = ((uint32_t)v + 0x800u) & 0xFFFFF000u;
    lui(rd, upper);
    const int low = (int)(v - (int32_t)upper);
    if (low != 0)
        addi(rd, rd, low);
}
// rd = rs + v, whatever v is
void addAny(int rd, int rs, int32_t v)
{
    if (fits12(v))
    {
        if (v != 0 || rd != rs)
            addi(rd, rs, v);
        return;
    }
    li(rTemp, v);
    add(rd, rs, rTemp);
}
// a load or a store at any offset
void access(bool store, uint32_t op, int f3, int reg, int from, int32_t offset)
{
    if (!fits12(offset))
    {
        li(rTemp2, offset);
        add(rTemp2, rTemp2, from);
        from = rTemp2;
        offset = 0;
    }
    if (store)
        typeS(op, f3, reg, from, offset);
    else
        typeI(op, f3, reg, from, offset);
}
void lw(int rd, int from, int32_t off) { access(false, 0x03, 2, rd, from, off); }
void sw(int reg, int from, int32_t off) { access(true, 0x23, 2, reg, from, off); }
void fmvToFloat(int fd, int rs) { typeR(0x53, 0, 0x78, fd, rs, 0); }
void fmvToInt(int rd, int fs) { typeR(0x53, 0, 0x70, rd, fs, 0); }

// ---- the functions with float parameters ----
struct External
{
    char *label;
    uint32_t mask;
};
vect<External> externals;

uint32_t externalMask(const char *label)
{
    for (int i = 0; i < externals.size(); i++)
        if (strcmp(externals.getptr(i)->label, label) == 0)
            return externals.getptr(i)->mask;
    return 0;
}

// ---- the calls between functions ----
struct Function
{
    char *label;
    uint32_t address; // 1: not translated yet
};
struct Call
{
    uint32_t at; // the jal's place in the code
    int function;
};
vect<Function> functions;
vect<Call> calls;

int functionNumber(const char *label)
{
    for (int i = functions.size() - 1; i >= 0; i--)
        if (strcmp(functions.getptr(i)->label, label) == 0)
            return i;
    Function f = {string_format("%s", label), 1};
    functions.push_back(f);
    return functions.size() - 1;
}

// ---- a line of the text ----
struct Line
{
    char text[200];
    char *op;
    char *arg[4];
    int count;
};

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// false: nothing on it
bool split(const char *from, Line &l)
{
    l.op = NULL;
    l.count = 0;
    if (from == NULL)
        return false;
    snprintf(l.text, sizeof(l.text), "%s", from);
    char *comment = strstr(l.text, "//");
    if (comment != NULL)
        *comment = 0;
    char *p = l.text;
    while (blank(*p))
        p++;
    char *end = p + strlen(p);
    while (end > p && blank(end[-1]))
        *--end = 0;
    if (*p == 0)
        return false;
    l.op = p;
    if (end[-1] == ':') // (a label, its signature's spaces included)
        return true;
    while (*p != 0 && !blank(*p))
        p++;
    if (*p == 0)
        return true;
    *p++ = 0;
    while (l.count < 4)
    {
        while (blank(*p))
            p++;
        l.arg[l.count++] = p;
        char *comma = l.count < 4 ? strchr(p, ',') : NULL;
        char *stop = comma != NULL ? comma : p + strlen(p);
        char *last = stop;
        while (last > p && blank(last[-1]))
            last--;
        *last = 0;
        if (comma == NULL)
            break;
        p = comma + 1;
    }
    return true;
}

bool isLabel(const Line &l) { return l.op[strlen(l.op) - 1] == ':'; }
bool isFunction(const char *text)
{
    while (blank(*text))
        text++;
    const size_t n = strlen(text);
    return n > 2 && text[0] == '@' && text[1] == '_' && strchr(text, ':') != NULL;
}

// a14 or f3: its number; -1: another operand
int numberOf(const char *s, char prefix)
{
    if (s[0] != prefix || s[1] < '0' || s[1] > '9')
        return -1;
    const int n = atoi(s + 1);
    return n < 16 ? n : -1;
}

// ---- a function ----
struct Function_
{
    Text *text;
    int from, to; // its lines
    int map[16];  // each Xtensa register's own
    bool leaf;
    int frame;    // the bytes sp goes down by; 0: none
    int original; // what the text's `entry` says
    bool savesRa;
    int saved[12], savedCount;
    bool returnsValue; // a2 is used in it
    bool vectors;      // it has vector instructions (ee.*)
};
Function_ now;

struct Place
{
    const char *name; // in the text, which stays until the function is done
    int length;
    uint32_t address;
};
struct Jump
{
    uint32_t at;
    const char *name;
    int length;
    bool conditional;
};
vect<Place> places;
vect<Jump> jumps;
vect<uint32_t> before; // at most how many bytes come before each line of the function

int reg(const Line &l, int i)
{
    const int n = i < l.count ? numberOf(l.arg[i], 'a') : -1;
    if (n < 0)
    {
        fail(l.op, "a register is expected");
        return rTemp;
    }
    return now.map[n];
}
int freg(const Line &l, int i)
{
    const int n = i < l.count ? numberOf(l.arg[i], 'f') : -1;
    if (n < 0)
    {
        fail(l.op, "a float register is expected");
        return fTemp;
    }
    return n < 8 ? n : n + 2; // ft0...ft7, fa0...fa7
}
int32_t number(const Line &l, int i)
{
    return i < l.count ? (int32_t)strtoll(l.arg[i], NULL, 0) : 0;
}

// the most bytes a line can become
int mostBytes(const Line &l)
{
    if (isLabel(l))
        return 8; // (a loop's end)
    if (strcmp(l.op, "callExt") == 0)
        return 120;
    if (strncmp(l.op, "retw", 4) == 0 || strcmp(l.op, "entry") == 0)
        return 72;
    if (l.op[0] == 'b')
        return 16;
    return 24;
}

// where the label of a jump written at line `i` is: how many bytes away at most
uint32_t distance(int i, const char *label, int *line)
{
    const size_t n = strlen(label);
    // (from the jump outwards: it is near, most of the time)
    for (int d = 1; now.from + i + d < now.to || i - d >= 0; d++)
        for (int side = 0; side < 2; side++)
        {
            const int at = side == 0 ? i + d : i - d;
            if (at < 0 || now.from + at >= now.to)
                continue;
            const char *t = now.text->getText(now.from + at);
            if (t == NULL)
                continue;
            while (blank(*t))
                t++;
            if (strncmp(t, label, n) == 0 && t[n] == ':')
            {
                *line = at;
                const uint32_t a = before[i], b = before[at];
                return a > b ? a - b : b - a;
            }
        }
    *line = -1;
    return 0;
}

void jumpTo(const char *label, bool conditional, int i)
{
    // (the label's text: the one at its place, which stays)
    int line = -1;
    distance(i, label, &line);
    if (line < 0)
    {
        fail(label, "label not found");
        return;
    }
    const char *t = now.text->getText(now.from + line);
    while (blank(*t))
        t++;
    Jump j = {(uint32_t)out->size(), t, (int)strlen(label), conditional};
    jumps.push_back(j);
}

// if (a f3 b) goto label: f3 0 ==, 1 !=, 4 <, 5 >=, 6 < and 7 >= unsigned
void branch(int f3, int a, int b, const char *label, int i)
{
    int line;
    if (distance(i, label, &line) < 4000)
    {
        jumpTo(label, true, i);
        typeR(0x63, f3, 0, 0, a, b);
        return;
    }
    // too far for a branch: the opposite one over a jump
    typeR(0x63, f3 ^ 1, 0, 0, a, b);
    out->getptr(out->size() - 1)[0] |= bitsB(8);
    jumpTo(label, false, i);
    put(0x6F);
}

void branchImmediate(int f3, const Line &l, int i)
{
    // (written as Xtensa encodes it: its place in a table of 16 constants)
    static const int32_t constants[16] = {-1, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 16, 32, 64, 128, 256};
    const int at = number(l, 1) & 15;
    const int32_t v = f3 >= 6 && at < 2 ? (at == 0 ? 32768 : 65536) : constants[at];
    li(rTemp, v);
    branch(f3, reg(l, 0), rTemp, l.arg[2], i);
}

// the address kept at a place of the table at the code's start
void fromTable(int rd, const char *label, bool call = false)
{
    const int slot = names->slot(label, call);
    if (slot < 0)
    {
        fail(label, "label not found");
        return;
    }
    const int offset = slot - ASM_RISCV_TABLE_BIAS;
    if (fits12(offset))
    {
        typeI(0x03, 2, rd, rS11, offset);
        return;
    }
    const uint32_t upper = ((uint32_t)offset + 0x800u) & 0xFFFFF000u;
    lui(rd, upper);
    add(rd, rd, rS11);
    typeI(0x03, 2, rd, rd, (int)(offset - (int32_t)upper));
}

// ---- shifts by a register: Xtensa sets the amount first, then shifts ----
int shiftBy = rShift;    // the register the amount is in
bool shiftLeft = false;  // it was set for a left shift (ssl)
int shiftConstant = -1;  // ssai: the amount itself
bool setsShift(const char *op) { return strcmp(op, "ssl") == 0 || strcmp(op, "wsr") == 0 || strcmp(op, "ssai") == 0; }
bool usesShift(const char *op)
{
    return strcmp(op, "sll") == 0 || strcmp(op, "srl") == 0 || strcmp(op, "sra") == 0 || strcmp(op, "src") == 0;
}

// the vector unit has a shift amount of its own
void vectorShift(int amount)
{
    if (!now.vectors)
        return;
    mv(rTemp2, amount);
    put(RISCV_PIE_SAR_FROM_T3);
}

// The amount set at line i: used by the next line alone, it can stay where
// it is; else it is kept in its own register.
void setShift(int amount, bool left, int i)
{
    shiftLeft = left;
    shiftConstant = -1;
    vectorShift(amount);
    int uses = 0;
    bool next = false, first = true;
    Line l;
    for (int k = i + 1; now.from + k < now.to; k++)
    {
        if (!split(now.text->getText(now.from + k), l))
            continue;
        if (setsShift(l.op))
            break;
        if (usesShift(l.op))
        {
            uses++;
            next = next || first;
        }
        first = false;
        if (uses > 1 || (uses == 1 && !next))
            break;
    }
    if (uses == 1 && next)
        shiftBy = amount;
    else
    {
        shiftBy = rShift;
        mv(rShift, amount);
    }
}

void shift(const Line &l)
{
    const int rd = reg(l, 0), rs = reg(l, 1);
    const bool toLeft = l.op[1] == 'l';
    if (strcmp(l.op, "src") == 0)
    {
        // the 32 bits of a pair of registers, from the amount's bit on
        const int low = reg(l, 2);
        if (shiftConstant < 0)
        {
            fail(l.op, "after ssai only");
            return;
        }
        if (shiftConstant == 0)
        {
            mv(rd, low);
            return;
        }
        srli(rTemp, low, shiftConstant);
        slli(rTemp2, rs, 32 - shiftConstant);
        typeR(0x33, 6, 0, rd, rTemp, rTemp2);
        return;
    }
    if (shiftConstant >= 0)
    {
        if (toLeft)
            slli(rd, rs, (32 - shiftConstant) & 31);
        else if (l.op[2] == 'a')
            srai(rd, rs, shiftConstant);
        else
            srli(rd, rs, shiftConstant);
        return;
    }
    int by = shiftBy;
    if (toLeft != shiftLeft)
    {
        // (set for the other side: what is left of 32)
        sub(rTemp, rZero, by);
        by = rTemp;
    }
    typeR(0x33, toLeft ? 1 : 5, l.op[2] == 'a' ? 0x20 : 0, rd, rs, by);
}

// the hardware loop being translated ("": none)
char loopEnd[64] = "";
uint32_t loopStart = 0;

// ---- a call to C ----
int stackWords = 0; // the most arguments past the sixth that a call of this function has

void callExternal(const Line &l)
{
    const char *label = l.arg[1];
    if (loopEnd[0] != 0)
        fail(l.op, "a call inside a hardware loop");
    int count = 0;
    const char *open = strchr(label, '(');
    const bool any = open != NULL && strstr(open, "Args") != NULL;
    if (open != NULL && open[1] != ')')
    {
        count = 1;
        for (const char *p = open; *p != 0; p++)
            count += *p == '|';
    }
    if (any) // (printfln()'s: as many as any call here gives; the text does not say)
        count = 6 + stackWords;
    const uint32_t mask = any ? 0 : externalMask(label);
    // the floats first, to their own registers; the others then close up,
    // each going down or staying: none is written over before it is read
    int floats = 0;
    for (int i = 0; i < count && i < 31; i++)
        if ((mask >> i & 1) != 0 && floats < 8)
        {
            if (i < 6)
                fmvToFloat(10 + floats, rA0 + i);
            else
                typeI(0x07, 2, 10 + floats, rSp, (i - 6) * 4);
            floats++;
        }
    int place = 0, seen = 0;
    for (int i = 0; i < count; i++)
    {
        if (i < 31 && (mask >> i & 1) != 0 && seen < 8)
        {
            seen++;
            continue;
        }
        if (place < 8)
        {
            if (i < 6)
                mv(rA0 + place, rA0 + i);
            else
                typeI(0x03, 2, rA0 + place, rSp, (i - 6) * 4);
        }
        else if (place - 8 != i - 6)
        {
            typeI(0x03, 2, rTemp, rSp, (i - 6) * 4);
            typeS(0x23, 2, rTemp, rSp, (place - 8) * 4);
        }
        place++;
    }
    fromTable(rT1, label, true);
    typeI(0x67, 0, rRa, rT1, 0);
    if ((mask >> 31) != 0)
        fmvToInt(rA0, 10);
}

// ---- the start and the end of a function ----

// Whether an instruction's first operand is one it reads (it writes it else).
bool readsFirst(const char *op)
{
    return op[0] == 'b' || strncmp(op, "loop", 4) == 0 || strncmp(op, "ee.", 3) == 0 || strcmp(op, "s32i") == 0 ||
           strcmp(op, "s16i") == 0 || strcmp(op, "s8i") == 0 || setsShift(op);
}

int lineOfLabel(int i, const char *label)
{
    int line = -1;
    distance(i, label, &line);
    return line;
}

// Which of a2...a7 (bit n) hold, at a line of the function, something that is
// read later: each way on from there, until all of them are read or written.
uint32_t neededAt(int start)
{
    struct Way
    {
        int line;
        uint32_t open; // neither read nor written yet
    };
    vect<Way> ways;
    vect<uint8_t> passed; // with which ones open each line was passed
    for (int i = now.from; i < now.to; i++)
        passed.push_back(0);
    uint32_t needed = 0;
    ways.push_back({start, 0xFC});
    Line l;
    while (ways.size() > 0)
    {
        Way w = *ways.getptr(ways.size() - 1);
        ways.pop_back();
        for (int i = w.line; now.from + i < now.to; i++)
        {
            w.open &= ~needed;
            uint8_t *was = passed.getptr(i);
            if ((w.open & ~(uint32_t)*was) == 0)
                break;
            *was |= (uint8_t)w.open;
            if (!split(now.text->getText(now.from + i), l) || isLabel(l) || strcmp(l.op, "entry") == 0)
                continue;
            if (strncmp(l.op, "retw", 4) == 0)
            {
                needed |= w.open & 4u; // (the result)
                break;
            }
            const bool first = readsFirst(l.op);
            for (int k = first ? 0 : 1; k < l.count; k++)
            {
                const int n = numberOf(l.arg[k], 'a');
                if (n >= 2 && n < 8)
                    needed |= w.open & 1u << n;
            }
            if (!first && l.count > 0)
            {
                const int n = numberOf(l.arg[0], 'a');
                if (n >= 2 && n < 8)
                    w.open &= ~(1u << n);
            }
            const bool jump = strcmp(l.op, "j") == 0;
            if (jump || l.op[0] == 'b' || strncmp(l.op, "loop", 4) == 0)
            {
                const int to = lineOfLabel(i, l.arg[l.count - 1]);
                if (to < 0)
                    return 0xFC; // (said where it is translated)
                ways.push_back({to, w.open});
                if (jump)
                    break;
            }
        }
    }
    return needed;
}

// `if (n < 2) return n;` at the start of a function that calls others: such
// a way out needs no register saved. From line i on: plain instructions on
// a2...a9, a branch, plain instructions, a return, and the label of the
// branch, which nothing else goes to. The label's line, or -1.
int earlyReturn(int i)
{
    Line l;
    char label[sizeof(l.text)] = "";
    int branchAt = -1;
    bool returned = false, found = false;
    for (int lines = 0; now.from + i < now.to && lines < 24; i++, lines++)
    {
        if (!split(now.text->getText(now.from + i), l))
            continue;
        if (returned)
        {
            if (!isLabel(l) || strlen(l.op) != strlen(label) + 1 || strncmp(l.op, label, strlen(label)) != 0)
                return -1;
            found = true;
            break;
        }
        if (isLabel(l) || l.op[0] == 'j' || strncmp(l.op, "call", 4) == 0 || strncmp(l.op, "loop", 4) == 0 ||
            strncmp(l.op, "ee.", 3) == 0)
            return -1;
        if (strncmp(l.op, "retw", 4) == 0)
        {
            if (branchAt < 0)
                return -1;
            returned = true;
            continue;
        }
        for (int k = 0; k < l.count; k++)
        {
            const int n = numberOf(l.arg[k], 'a');
            if (n >= 0 && (n < 2 || n > 9))
                return -1;
        }
        if (l.op[0] == 'b')
        {
            if (branchAt >= 0)
                return -1;
            branchAt = i;
            snprintf(label, sizeof(label), "%s", l.arg[l.count - 1]);
        }
    }
    if (!found)
        return -1;
    for (int k = now.from; k < now.to; k++)
    {
        const char *t = now.text->getText(k);
        if (t == NULL || k == now.from + branchAt || k == now.from + i || strstr(t, label) == NULL)
            continue;
        if (split(t, l) && !isLabel(l) && l.count > 0 && strcmp(l.arg[l.count - 1], label) == 0)
            return -1;
    }
    return i;
}

void prologue(int frame)
{
    now.original = frame;
    // C wants sp on a multiple of 16
    now.frame = frame + (16 - frame % 16) % 16;
    if (frame < 32 && (now.savesRa || now.savedCount > 0))
        now.frame += 32;
    if (now.frame == 0)
        return;
    addAny(rSp, rSp, -now.frame);
    int at = now.frame - 4;
    if (now.savesRa)
        sw(rRa, rSp, at);
    for (int i = 0; i < now.savedCount; i++)
        sw(now.saved[i], rSp, at - 4 * (i + 1));
}

// The instruction before the return makes the result: it can make it in a0.
int lineBefore = -1; // where its code starts (-1: not one of those)
bool resultInPlace()
{
    if (lineBefore < 0 || lineBefore >= out->size())
        return false;
    uint32_t *last = out->getptr(out->size() - 1);
    const uint32_t op = *last & 0x7F;
    if ((op != 0x33 && op != 0x13 && op != 0x37 && op != 0x03) || (int)(*last >> 7 & 31) != now.map[2])
        return false;
    *last = (*last & ~(31u << 7)) | (uint32_t)rA0 << 7;
    if (*last == (0x13u | (uint32_t)rA0 << 7 | (uint32_t)rA0 << 15)) // (mv a0, a0)
        out->pop_back();
    return true;
}
bool plainResult(const Line &l)
{
    static const char *const ops[] = {"mov",  "movr",  "movi",  "add",  "addi", "sub",  "and",  "or",  "xor",
                                      "mull", "l32i",  "l16ui", "l16si", "l8ui", "slli", "srli", "srai"};
    if (l.count < 2 || strcmp(l.arg[0], "a2") != 0)
        return false;
    for (const char *op : ops)
        if (strcmp(l.op, op) == 0)
            return true;
    return false;
}

void epilogue()
{
    if (!now.leaf && now.returnsValue && !resultInPlace())
        mv(rA0, now.map[2]);
    if (now.frame > 0)
    {
        const int at = now.frame - 4;
        if (now.savesRa)
            lw(rRa, rSp, at);
        for (int i = 0; i < now.savedCount; i++)
            lw(now.saved[i], rSp, at - 4 * (i + 1));
        addAny(rSp, rSp, now.frame);
    }
    typeI(0x67, 0, rZero, rRa, 0);
}

// An offset from a1: past the frame are the function's arguments after the
// sixth, in its caller's frame, further by what the frame grew.
int32_t stackOffset(int from, int32_t offset)
{
    return from == rSp && offset >= now.original ? offset + now.frame - now.original : offset;
}

void loadStore(const Line &l, bool store, uint32_t op, int f3, int r)
{
    const int from = reg(l, 1);
    const int32_t offset = number(l, 2);
    access(store, op, f3, r, from, stackOffset(from, offset));
}

void floatOperation(int f7, const Line &l) { typeR(0x53, 7, f7, freg(l, 0), freg(l, 1), freg(l, 2)); }

void multiplyByPower(int fd, int fs, int power)
{
    lui(rTemp, (uint32_t)(127 + power) << 23);
    fmvToFloat(fTemp, rTemp);
    typeR(0x53, 7, 0x08, fd, fs, fTemp);
}

// A vector instruction, by the ESP32-S3's name: this chip's own for it
// (asm_pie_riscv.h). An address must be in x8 to x15 or x24 to x31: one that
// is elsewhere goes through t3.
bool addressable(int r) { return (r & 8) != 0; }
void vectorInstruction(const Line &l)
{
    const RiscvPieOp *op = NULL;
    for (const RiscvPieOp &o : riscvPieOps)
        if (strcmp(o.name, l.op) == 0)
            op = &o;
    if (op == NULL || l.count != op->count)
    {
        fail(l.op, "this chip has no such vector instruction");
        return;
    }
    uint32_t code = op->base;
    int through = -1;
    for (int i = 0; i < op->count; i++)
    {
        const RiscvPieField &f = riscvPieFields[op->first + i];
        int value;
        if (f.kind == 'Q')
            value = numberOf(l.arg[i], 'q');
        else if (f.kind == 'A')
        {
            int r = reg(l, i);
            if (!addressable(r))
            {
                through = r;
                r = rTemp2;
            }
            value = (r & 7) | (r >> 4 & 1) << 3;
        }
        else
        {
            value = number(l, i);
            const int least = f.kind == 'I' ? -(1 << (f.bits - 1)) : 0, most = f.kind == 'I' ? (1 << (f.bits - 1)) - 1 : (1 << f.bits) - 1;
            if (value % f.step != 0 || value / f.step < least || value / f.step > most)
                fail(l.op, "a number out of range");
            value /= f.step;
        }
        if (f.kind == 'Q' && (value < 0 || value > 7))
            fail(l.op, "a vector register is expected");
        for (int b = 0; b < f.bits; b++)
            code |= (uint32_t)(value >> b & 1) << f.at[b];
    }
    if (through >= 0)
        mv(rTemp2, through);
    put(code);
    if (through >= 0) // (it moves on, in most of them)
        mv(through, rTemp2);
}

void instruction(const Line &l, int i)
{
    const char *op = l.op;
    auto is = [op](const char *name) { return strcmp(op, name) == 0; };

    if (strncmp(op, "ee.", 3) == 0)
        vectorInstruction(l);
    else if (is("entry"))
        prologue(number(l, 1));
    else if (is("retw.n") || is("retw"))
        epilogue();
    else if (is("mov") || is("movr"))
        mv(reg(l, 0), reg(l, 1));
    else if (is("movi"))
        li(reg(l, 0), number(l, 1));
    else if (is("l32r") || is("movExt"))
        fromTable(reg(l, 0), l.arg[1]);
    else if (is("l32i"))
        loadStore(l, false, 0x03, 2, reg(l, 0));
    else if (is("s32i"))
        loadStore(l, true, 0x23, 2, reg(l, 0));
    else if (is("l8ui"))
        loadStore(l, false, 0x03, 4, reg(l, 0));
    else if (is("s8i"))
        loadStore(l, true, 0x23, 0, reg(l, 0));
    else if (is("l16ui"))
        loadStore(l, false, 0x03, 5, reg(l, 0));
    else if (is("l16si"))
        loadStore(l, false, 0x03, 1, reg(l, 0));
    else if (is("s16i"))
        loadStore(l, true, 0x23, 1, reg(l, 0));
    else if (is("lsi"))
        loadStore(l, false, 0x07, 2, freg(l, 0));
    else if (is("ssi"))
        loadStore(l, true, 0x27, 2, freg(l, 0));
    else if (is("add"))
        add(reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("addi"))
    {
        const int from = reg(l, 1);
        addAny(reg(l, 0), from, stackOffset(from, number(l, 2)));
    }
    else if (is("sub"))
        sub(reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("neg"))
        sub(reg(l, 0), rZero, reg(l, 1));
    else if (strncmp(op, "addx", 4) == 0 || strncmp(op, "subx", 4) == 0)
    {
        const int by = op[4] == '2' ? 1 : op[4] == '4' ? 2 : 3;
        if (op[0] == 'a' && ASM_RISCV_B)
            typeR(0x33, by * 2, 0x10, reg(l, 0), reg(l, 1), reg(l, 2));
        else
        {
            slli(rTemp, reg(l, 1), by);
            if (op[0] == 'a')
                add(reg(l, 0), rTemp, reg(l, 2));
            else
                sub(reg(l, 0), rTemp, reg(l, 2));
        }
    }
    else if (is("and"))
        typeR(0x33, 7, 0, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("or"))
        typeR(0x33, 6, 0, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("xor"))
        typeR(0x33, 4, 0, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("mull"))
        typeR(0x33, 0, 1, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("mulsh"))
        typeR(0x33, 1, 1, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("quos"))
        typeR(0x33, 4, 1, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("quou"))
        typeR(0x33, 5, 1, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("rems"))
        typeR(0x33, 6, 1, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("remu"))
        typeR(0x33, 7, 1, reg(l, 0), reg(l, 1), reg(l, 2));
    else if (is("mul16u") || is("mul16s"))
    {
        slli(rTemp, reg(l, 1), 16);
        slli(rTemp2, reg(l, 2), 16);
        if (op[5] == 'u')
        {
            srli(rTemp, rTemp, 16);
            srli(rTemp2, rTemp2, 16);
        }
        else
        {
            srai(rTemp, rTemp, 16);
            srai(rTemp2, rTemp2, 16);
        }
        typeR(0x33, 0, 1, reg(l, 0), rTemp, rTemp2);
    }
    else if (is("slli"))
        slli(reg(l, 0), reg(l, 1), number(l, 2) & 31);
    else if (is("srli"))
        srli(reg(l, 0), reg(l, 1), number(l, 2) & 31);
    else if (is("srai"))
        srai(reg(l, 0), reg(l, 1), number(l, 2) & 31);
    else if (is("extui"))
    {
        const int rd = reg(l, 0), rs = reg(l, 1), at = number(l, 2), wide = number(l, 3);
        if (at + wide >= 32)
            srli(rd, rs, at);
        else if (at == 0 && wide <= 11)
            typeI(0x13, 7, rd, rs, (1 << wide) - 1);
        else if (at == 0 && wide == 16 && ASM_RISCV_B)
            typeR(0x33, 4, 4, rd, rs, 0); // zext.h
        else if (wide <= 11)
        {
            srli(rd, rs, at);
            typeI(0x13, 7, rd, rd, (1 << wide) - 1);
        }
        else
        {
            slli(rd, rs, 32 - at - wide);
            srli(rd, rd, 32 - wide);
        }
    }
    else if (is("sext"))
    {
        const int top = number(l, 2);
        if (ASM_RISCV_B && (top == 7 || top == 15))
            typeI(0x13, 1, reg(l, 0), reg(l, 1), top == 7 ? 0x604 : 0x605); // sext.b, sext.h
        else
        {
            slli(reg(l, 0), reg(l, 1), 31 - top);
            srai(reg(l, 0), reg(l, 0), 31 - top);
        }
    }
    else if (is("abs"))
    {
        const int rs = reg(l, 1);
        srai(rTemp, rs, 31);
        typeR(0x33, 4, 0, rTemp2, rs, rTemp);
        sub(reg(l, 0), rTemp2, rTemp);
    }
    else if (is("min") || is("max") || is("minu") || is("maxu"))
    {
        const bool most = op[1] == 'a', without = op[3] == 'u';
        const int rd = reg(l, 0), a = reg(l, 1), b = reg(l, 2);
        if (ASM_RISCV_B)
            typeR(0x33, (most ? 6 : 4) + (without ? 1 : 0), 5, rd, a, b);
        else
        {
            // t = a; if (!(a < b, or b < a)) t = b
            mv(rTemp, a);
            typeR(0x63, without ? 6 : 4, 0, 0, most ? b : a, most ? a : b);
            out->getptr(out->size() - 1)[0] |= bitsB(8);
            addi(rTemp, b, 0);
            mv(rd, rTemp);
        }
    }
    else if (is("clamps"))
    {
        // between -2^t and 2^t - 1
        const int rd = reg(l, 0), rs = reg(l, 1), t = number(l, 2);
        li(rTemp, (1 << t) - 1);
        if (ASM_RISCV_B)
        {
            typeR(0x33, 4, 5, rd, rs, rTemp);
            typeI(0x13, 4, rTemp, rTemp, -1);
            typeR(0x33, 6, 5, rd, rd, rTemp);
        }
        else
        {
            mv(rTemp2, rs);
            typeR(0x63, 5, 0, 0, rTemp, rTemp2);
            out->getptr(out->size() - 1)[0] |= bitsB(8);
            addi(rTemp2, rTemp, 0);
            typeI(0x13, 4, rTemp, rTemp, -1);
            typeR(0x63, 5, 0, 0, rTemp2, rTemp);
            out->getptr(out->size() - 1)[0] |= bitsB(8);
            addi(rTemp2, rTemp, 0);
            mv(rd, rTemp2);
        }
    }
    else if (is("nsau"))
    {
        const int rd = reg(l, 0), rs = reg(l, 1);
        if (ASM_RISCV_B)
            typeI(0x13, 1, rd, rs, 0x600); // clz
        else
        {
            // counted: up to 32 turns
            mv(rTemp, rs);
            li(rTemp2, 32);
            typeR(0x63, 0, 0, 0, rTemp, rZero);
            out->getptr(out->size() - 1)[0] |= bitsB(16);
            addi(rTemp2, rTemp2, -1);
            srli(rTemp, rTemp, 1);
            put(0x6F | bitsJ(-12));
            mv(rd, rTemp2);
        }
    }
    else if (is("ssl"))
        setShift(reg(l, 0), true, i);
    else if (is("wsr"))
    {
        if (l.count < 2 || (strcmp(l.arg[1], "3") != 0 && strcmp(l.arg[1], "sar") != 0))
            fail(op, "only the shift amount can be written on this chip");
        else
            setShift(reg(l, 0), false, i);
    }
    else if (is("rsr"))
    {
        if (l.count < 2 || (strcmp(l.arg[1], "234") != 0 && strcmp(l.arg[1], "ccount") != 0))
            fail(op, "only the cycle counter can be read on this chip");
        else
            typeI(0x73, 2, reg(l, 0), rZero, 0xC00); // rdcycle
    }
    else if (is("ssai"))
    {
        shiftConstant = number(l, 0) & 31;
        if (now.vectors)
        {
            li(rTemp2, shiftConstant);
            put(RISCV_PIE_SAR_FROM_T3);
        }
    }
    else if (usesShift(op))
        shift(l);
    else if (is("j"))
    {
        jumpTo(l.arg[0], false, i);
        put(0x6F);
    }
    else if (is("beqz"))
        branch(0, reg(l, 0), rZero, l.arg[1], i);
    else if (is("bnez"))
        branch(1, reg(l, 0), rZero, l.arg[1], i);
    else if (is("bltz"))
        branch(4, reg(l, 0), rZero, l.arg[1], i);
    else if (is("bgez"))
        branch(5, reg(l, 0), rZero, l.arg[1], i);
    else if (is("beq"))
        branch(0, reg(l, 0), reg(l, 1), l.arg[2], i);
    else if (is("bne"))
        branch(1, reg(l, 0), reg(l, 1), l.arg[2], i);
    else if (is("blt"))
        branch(4, reg(l, 0), reg(l, 1), l.arg[2], i);
    else if (is("bge"))
        branch(5, reg(l, 0), reg(l, 1), l.arg[2], i);
    else if (is("bltu"))
        branch(6, reg(l, 0), reg(l, 1), l.arg[2], i);
    else if (is("bgeu"))
        branch(7, reg(l, 0), reg(l, 1), l.arg[2], i);
    else if (is("beqi"))
        branchImmediate(0, l, i);
    else if (is("bnei"))
        branchImmediate(1, l, i);
    else if (is("blti"))
        branchImmediate(4, l, i);
    else if (is("bgei"))
        branchImmediate(5, l, i);
    else if (is("bltui"))
        branchImmediate(6, l, i);
    else if (is("bgeui"))
        branchImmediate(7, l, i);
    else if (is("bf"))
        branch(0, rBool, rZero, l.arg[1], i);
    else if (is("bt"))
        branch(1, rBool, rZero, l.arg[1], i);
    else if (is("loop") || is("loopnez") || is("loopgtz"))
    {
        const int count = reg(l, 0);
        if (loopEnd[0] != 0)
            fail(op, "a loop inside another");
        if (!is("loop"))
            branch(op[4] == 'n' ? 0 : 5, op[4] == 'n' ? count : rZero, op[4] == 'n' ? rZero : count, l.arg[1], i);
        mv(rCount, count);
        snprintf(loopEnd, sizeof(loopEnd), "%s", l.arg[1]);
        loopStart = here();
    }
    else if (is("call8"))
    {
        if (strncmp(l.arg[0], "@___div(", 8) == 0)
        {
            // (the division of floats, a routine there, an instruction here)
            typeR(0x53, 7, 0x0C, 0, 1, 2);
            return;
        }
        if (loopEnd[0] != 0)
            fail(op, "a call inside a hardware loop");
        Call c = {(uint32_t)out->size(), functionNumber(l.arg[0])};
        calls.push_back(c);
        put(0xEF);
    }
    else if (is("callExt"))
        callExternal(l);
    else if (is("rfr"))
        fmvToInt(reg(l, 0), freg(l, 1));
    else if (is("wfr"))
        fmvToFloat(freg(l, 0), reg(l, 1));
    else if (is("add.s"))
        floatOperation(0x00, l);
    else if (is("sub.s"))
        floatOperation(0x04, l);
    else if (is("mul.s"))
        floatOperation(0x08, l);
    else if (is("maddn.s"))
        put(0x43 | (uint32_t)freg(l, 0) << 7 | 7u << 12 | (uint32_t)freg(l, 1) << 15 | (uint32_t)freg(l, 2) << 20 | (uint32_t)freg(l, 0) << 27);
    else if (is("mov.s"))
        typeR(0x53, 0, 0x10, freg(l, 0), freg(l, 1), freg(l, 1));
    else if (is("neg.s"))
        typeR(0x53, 1, 0x10, freg(l, 0), freg(l, 1), freg(l, 1));
    else if (is("abs.s"))
        typeR(0x53, 2, 0x10, freg(l, 0), freg(l, 1), freg(l, 1));
    else if (is("float.s"))
    {
        const int fd = freg(l, 0), power = number(l, 2);
        typeR(0x53, 7, 0x68, fd, reg(l, 1), 0);
        if (power != 0)
            multiplyByPower(fd, fd, -power);
    }
    else if (is("trunc.s"))
    {
        int fs = freg(l, 1);
        const int power = number(l, 2);
        if (power != 0)
        {
            multiplyByPower(fTemp, fs, power);
            fs = fTemp;
        }
        typeR(0x53, 1, 0x60, reg(l, 0), fs, 0); // toward zero
    }
    else if (is("const.s"))
    {
        static const uint32_t bits[] = {0, 0x3F800000, 0x40000000, 0x3F000000};
        const uint32_t v = bits[number(l, 1) & 3];
        if (v != 0)
            lui(rTemp, v);
        fmvToFloat(freg(l, 0), v != 0 ? rTemp : rZero);
    }
    else if (is("oeq.s") || is("olt.s") || is("ole.s"))
    {
        if (strcmp(l.arg[0], "b0") != 0)
            fail(op, "b0 only on this chip");
        typeR(0x53, op[1] == 'e' ? 2 : op[2] == 't' ? 1 : 0, 0x50, rBool, freg(l, 1), freg(l, 2));
    }
    else if (is("memw") || is("extw"))
        put(0x0FF0000F); // fence
    else if (is("isync"))
        put(0x0000100F); // fence.i
    else if (is("nop"))
        addi(0, 0, 0);
    else
        fail(op, "this chip has no such instruction (an __ASM__ function written for another?)");
}

void translateFunction(Text *text, int from, int to)
{
    now.text = text;
    now.from = from;
    now.to = to;
    places.clear();
    jumps.clear();
    before.clear();
    loopEnd[0] = 0;
    stackWords = 0;
    shiftBy = rShift;
    shiftLeft = false;
    shiftConstant = -1;

    Line l;
    if (!split(text->getText(from), l))
        return;
    l.op[strlen(l.op) - 1] = 0; // (its ':')
    const int own = functionNumber(l.op);
    functions.getptr(own)->address = here();
    names->function(l.op, here());
    if (strncmp(l.op, "@___div(", 8) == 0)
    {
        typeR(0x53, 7, 0x0C, 0, 1, 2); // f0 = f1 / f2
        typeI(0x67, 0, rZero, rRa, 0);
        return;
    }

    // what it uses
    bool uses[16] = {}, addresses[16] = {}, bools = false, shifts = false, loops = false;
    now.vectors = false;
    now.leaf = true;
    uint32_t bytes = 0;
    for (int i = from; i < to; i++)
    {
        before.push_back(bytes);
        if (!split(text->getText(i), l))
            continue;
        bytes += mostBytes(l);
        if (isLabel(l))
            continue;
        if (strcmp(l.op, "callExt") == 0 || (strcmp(l.op, "call8") == 0 && strncmp(l.arg[0], "@___div(", 8) != 0))
            now.leaf = false;
        if ((strcmp(l.op, "s32i") == 0 || strcmp(l.op, "ssi") == 0) && l.count == 3 && strcmp(l.arg[1], "a1") == 0)
        {
            const int32_t offset = number(l, 2);
            if (offset >= 0 && offset < _START_2 && offset / 4 + 1 > stackWords)
                stackWords = offset / 4 + 1;
        }
        const bool vector = strncmp(l.op, "ee.", 3) == 0;
        now.vectors = now.vectors || vector;
        shifts = shifts || (setsShift(l.op) && strcmp(l.op, "ssai") != 0);
        loops = loops || strncmp(l.op, "loop", 4) == 0;
        if (strcmp(l.op, "entry") == 0)
            continue;
        for (int k = 0; k < l.count; k++)
        {
            const int n = numberOf(l.arg[k], 'a');
            if (n >= 0)
                uses[n] = true;
            if (n >= 0 && vector)
                addresses[n] = true;
            bools = bools || (l.arg[k][0] == 'b' && l.arg[k][1] == '0');
        }
    }

    // `int f(int a, int b) { b = g(1); return a; }` names a2 nowhere and
    // returns it all the same: kept through the calls as an argument read
    // later is (retw reads it, neededAt() knows), and given back at the end
    if (!now.leaf && !uses[2])
    {
        const char *name = text->getText(from);
        const char *open = name != NULL ? strchr(name, '(') : NULL;
        if (open != NULL && open[1] != ')')
            uses[2] = true;
    }

    // where each of its registers is
    now.savedCount = 0;
    now.savesRa = !now.leaf;
    now.returnsValue = uses[2];
    static const int keeps[6] = {rS0, rS1, rS2, rS2 + 1, rS2 + 2, rS2 + 3};
    now.map[0] = rRa;
    now.map[1] = rSp;
    now.map[8] = rT1;
    now.map[9] = rT2;
    if (now.leaf && now.vectors)
    {
        // the addresses of the vector instructions where those can have them
        int good[8], goods = 0, other[8] = {rA6, rA7, rT1, rT2}, others = 4, nextGood = 0, nextOther = 0;
        if (!bools)
            good[goods++] = rBool;
        if (!shifts)
            good[goods++] = rShift;
        if (!loops)
            good[goods++] = rCount;
        const int freeGood = goods;
        static const int kept[] = {rS0, rS1, 24, 25, 26};
        for (int k : kept)
            if (goods < 8)
                good[goods++] = k;
        for (int n = 2; n < 8; n++)
            now.map[n] = rA0 + n - 2;
        for (int n = 8; n < 16; n++)
        {
            now.map[n] = rTemp;
            if (!uses[n])
                continue;
            if (!addresses[n] && nextOther < others)
                now.map[n] = other[nextOther++];
            else if (nextGood < goods)
            {
                if (nextGood >= freeGood)
                    now.saved[now.savedCount++] = good[nextGood];
                now.map[n] = good[nextGood++];
            }
            else if (nextOther < others)
                now.map[n] = other[nextOther++];
            else
                fail(l.op, "too many registers in a function with vector instructions");
        }
    }
    else if (now.leaf)
    {
        int pool[16], count = 0, next = 0;
        pool[count++] = rA6;
        pool[count++] = rA7;
        if (!bools)
            pool[count++] = rBool;
        if (!shifts)
            pool[count++] = rShift;
        if (!loops)
            pool[count++] = rCount;
        const int free = count;
        for (int k : keeps)
            pool[count++] = k;
        for (int n = 2; n < 8; n++)
            now.map[n] = rA0 + n - 2;
        for (int n = 10; n < 16; n++)
        {
            now.map[n] = rTemp;
            if (!uses[n])
                continue;
            if (next >= free)
                now.saved[now.savedCount++] = pool[next];
            now.map[n] = pool[next++];
        }
    }
    else
        for (int n = 2; n < 8; n++)
        {
            now.map[n] = keeps[n - 2];
            now.map[n + 8] = rA0 + n - 2;
            if (uses[n])
                now.saved[now.savedCount++] = keeps[n - 2];
        }

    // the ways out at the start that need no frame, the arguments where they
    // came; then the frame, at the label that follows them
    int frameAt = -1;
    if (!now.leaf)
    {
        const Function_ whole = now;
        now.leaf = true;
        now.savesRa = false;
        now.savedCount = now.frame = now.original = 0;
        for (int n = 2; n < 8; n++)
            now.map[n] = rA0 + n - 2;
        int at = 0, entry = -1;
        for (int i = 1; from + i < to && entry < 0; i++)
            if (split(text->getText(from + i), l))
                entry = strcmp(l.op, "entry") == 0 ? i : 0;
        for (int next = entry > 0 ? earlyReturn(entry + 1) : -1; next >= 0; next = earlyReturn(next + 1))
        {
            for (int i = (at == 0 ? entry : at) + 1; i < next && problem == NULL; i++)
                if (split(text->getText(from + i), l))
                    instruction(l, i);
            at = next;
            const char *t = text->getText(from + at);
            while (blank(*t))
                t++;
            Place p = {t, (int)(strchr(t, ':') - t), here()};
            places.push_back(p);
        }
        const int32_t frame = split(text->getText(from + (entry > 0 ? entry : 1)), l) ? number(l, 1) : 0;
        now = whole;
        if (at > 0)
        {
            frameAt = at;
            prologue(frame);
            const uint32_t needed = neededAt(at + 1);
            for (int n = 2; n < 8; n++)
                if (uses[n] && (needed >> n & 1) != 0)
                    mv(now.map[n], rA0 + n - 2);
        }
    }

    lineBefore = -1;
    for (int i = frameAt >= 0 ? from + frameAt + 1 : from + 1; i < to && problem == NULL; i++)
    {
        const char *t = text->getText(i);
        if (!split(t, l))
            continue;
        if (!isLabel(l))
        {
            const int codeAt = out->size();
            const bool plain = plainResult(l);
            // a function that keeps nothing on the stack needs no frame
            if (strcmp(l.op, "entry") == 0 && now.leaf && now.savedCount == 0 && !uses[1])
                now.frame = now.original = 0;
            else
                instruction(l, i - from);
            lineBefore = plain ? codeAt : -1;
            // the arguments, from where they come to where they are kept
            if (strcmp(l.op, "entry") == 0 && !now.leaf)
            {
                const uint32_t needed = neededAt(i - from + 1);
                for (int n = 2; n < 8; n++)
                    if (uses[n] && (needed >> n & 1) != 0)
                        mv(now.map[n], rA0 + n - 2);
            }
            continue;
        }
        lineBefore = -1;
        const int length = (int)strlen(l.op) - 1;
        if (loopEnd[0] != 0 && (int)strlen(loopEnd) == length && strncmp(loopEnd, l.op, (size_t)length) == 0)
        {
            // the body's end: once more, or on
            addi(rCount, rCount, -1);
            typeR(0x63, 1, 0, 0, rCount, rZero);
            out->getptr(out->size() - 1)[0] |= bitsB((int)(loopStart - (here() - 4)));
            loopEnd[0] = 0;
        }
        while (blank(*t))
            t++;
        Place p = {t, length, here()};
        places.push_back(p);
    }

    for (int i = 0; i < jumps.size() && problem == NULL; i++)
    {
        const Jump *j = jumps.getptr(i);
        const Place *to_ = NULL;
        for (int k = 0; k < places.size() && to_ == NULL; k++)
            if (places.getptr(k)->length == j->length && strncmp(places.getptr(k)->name, j->name, (size_t)j->length) == 0)
                to_ = places.getptr(k);
        if (to_ == NULL)
        {
            fail(j->name, "label not found");
            break;
        }
        const int off = (int)(to_->address - (base + j->at * 4));
        if (j->conditional && (off < -4096 || off > 4094))
            fail(j->name, "a branch too far");
        *out->getptr((int)j->at) |= j->conditional ? bitsB(off) : bitsJ(off);
    }
}
} // namespace

void riscvExternalFloats(const char *label, uint32_t mask)
{
    if (mask == 0)
        return;
    for (int i = 0; i < externals.size(); i++)
        if (strcmp(externals.getptr(i)->label, label) == 0)
        {
            externals.getptr(i)->mask = mask;
            return;
        }
    External e = {string_format("%s", label), mask};
    externals.push_back(e);
}

void riscvExternalFloatsReset()
{
    for (int i = 0; i < externals.size(); i++)
        free(externals.getptr(i)->label);
    externals.clear();
}

char *riscvTranslate(Text *text, vect<uint32_t> &code, uint32_t start, const RiscvLabels &labels)
{
    out = &code;
    base = start;
    names = &labels;
    problem = NULL;
    const int size = text->size();
    int from = 0;
    while (from < size && (text->getText(from) == NULL || !isFunction(text->getText(from))))
        from++;
    while (from < size && problem == NULL)
    {
        int to = from + 1;
        while (to < size && (text->getText(to) == NULL || !isFunction(text->getText(to))))
            to++;
        translateFunction(text, from, to);
        for (int i = from; i < to; i++)
            text->releaseLine(i);
        from = to;
    }
    places.clear();
    jumps.clear();
    before.clear();
    return problem;
}

char *riscvLinkCalls(vect<uint32_t> &code, uint32_t start)
{
    problem = NULL;
    for (int i = 0; i < calls.size() && problem == NULL; i++)
    {
        const Call *c = calls.getptr(i);
        const Function *f = functions.getptr(c->function);
        if (f->address == 1)
            fail(f->label, "function not found");
        else
            *code.getptr((int)c->at) |= bitsJ((int)(f->address - (start + c->at * 4)));
    }
    calls.clear();
    for (int i = 0; i < functions.size(); i++)
        free(functions.getptr(i)->label);
    functions.clear();
    return problem;
}
#endif
