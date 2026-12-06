#include "ir.h"
#include "vect.h" // compile_alloc()
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The instructions that write their first operand without reading it. For
// anything not listed (stores, branches, maddn.s-style accumulating ops,
// anything unknown), a register named first is taken to be read: the safe
// direction, at worst a save/restore that was not needed.
static const char *const kWritesFirst[] = {
    "movi", "mov", "movr", "fill", "pop", "mov.s", "l32i", "l16i", "l16ui", "l16si", "l8ui", "l8si", "lsi", "l32r", "movExt",
    "add", "addi", "sub", "mull", "quos", "quou", "remu", "rems", "and", "or", "xor", "extui", "sext",
    "slli", "srli", "srai", "sll", "srl", "sra", "addx2", "addx4", "addx8", "subx8", "neg", "neg.s", "abs.s", "abs", "mulsh", "src",
    "float.s", "ufloat.s", "trunc.s", "wfr", "rfr", "add.s", "sub.s", "mul.s", "const.s",
    "nexp01.s", "div0.s"};

// kWritesFirst by hash: 128 slots, FNV-1a, linear probing; filled on
// first use (a function's static, so once even with two compiling tasks)
struct WritesFirstTable
{
    const char *slot[128];
    static uint32_t hash(const char *s, size_t n)
    {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; i++)
            h = (h ^ (uint8_t)s[i]) * 16777619u;
        return h;
    }
    WritesFirstTable()
    {
        memset(slot, 0, sizeof(slot));
        for (size_t i = 0; i < sizeof(kWritesFirst) / sizeof(kWritesFirst[0]); i++)
        {
            uint32_t k = hash(kWritesFirst[i], strlen(kWritesFirst[i])) & 127;
            while (slot[k] != NULL)
                k = (k + 1) & 127;
            slot[k] = kWritesFirst[i];
        }
    }
};

bool irWritesFirstOperandOnly(const char *op, size_t n)
{
    static const WritesFirstTable table;
    for (uint32_t k = WritesFirstTable::hash(op, n) & 127; table.slot[k] != NULL; k = (k + 1) & 127)
        if (strncmp(op, table.slot[k], n) == 0 && table.slot[k][n] == 0)
            return true;
    return false;
}

uint32_t irRegisterBit(const char *s, size_t n)
{
    if (n < 2 || n > 3 || (s[0] != 'a' && s[0] != 'f') || !isdigit((unsigned char)s[1]))
        return 0;
    int r = s[1] - '0';
    if (n == 3)
    {
        // two digits: 10..15, never a leading zero
        if (s[1] != '1' || !isdigit((unsigned char)s[2]) || s[2] > '5')
            return 0;
        r = 10 + (s[2] - '0');
    }
    return 1u << (s[0] == 'f' ? 16 + r : r);
}

// What registerUseDef() takes for a register: a or f, then one or two
// digits, below 16 (a05 included, which irRegisterBit() is not).
static uint32_t useDefBit(const char *p, size_t len)
{
    if ((p[0] == 'a' || p[0] == 'f') && (len == 2 || len == 3) && isdigit((unsigned char)p[1]) &&
        (len == 2 || isdigit((unsigned char)p[2])))
    {
        int r = atoi(p + 1);
        if (r < 16)
            return 1u << (p[0] == 'f' ? 16 + r : r);
    }
    return 0;
}

// callArgumentCount() of optimize.cpp, on `line` (no leading blank).
static int callArgs(const char *line, bool allVarargs)
{
    const char *open = strchr(line, '(');
    if (open == NULL)
        return 0;
    if (allVarargs && strstr(open, "Args") != NULL)
        return 6;
    const char *label = strchr(line, '@');
    int n = 0;
    if (label != NULL)
        n = (label <= open ? memchr(label, '.', (size_t)(open - label)) != NULL : strchr(label, '.') != NULL) ? 1 : 0;
    if (open[1] != ')')
    {
        n++;
        for (const char *p = open + 1; *p && *p != ')'; p++)
            if (*p == '|')
                n++;
    }
    return n > 6 ? 6 : n;
}

void irDecode(const char *line, IRLine *out)
{
    memset(out, 0, sizeof(*out));
    if (line == NULL)
        return;
    while (*line == ' ')
        line++;
    size_t len = strlen(line);
    size_t trimmed = len;
    while (trimmed > 0 && line[trimmed - 1] == ' ')
        trimmed--;
    if (trimmed == 0)
        return; // IR_EMPTY
    if (memchr(line, ':', len) != NULL)
    {
        out->kind = IR_LABEL;
        return;
    }
    if (strncmp(line, "retw", 4) == 0)
    {
        out->flags |= IR_RETW;
        if (trimmed == 6 && strncmp(line, "retw.n", 6) == 0)
            out->flags |= IR_RETW_N;
        // registerUseDef(): returns a2, and f0/f2 for a float
        out->use = (1u << 2) | (1u << 16) | (1u << 18);
    }
    if (strncmp(line, "j ", 2) == 0)
        out->flags |= IR_JUMP;
    if (strncmp(line, "callExt ", 8) == 0 || strncmp(line, "call8 ", 6) == 0)
    {
        out->kind = IR_CALL;
        out->callArgs = (uint8_t)callArgs(line, false);
        out->callArgsAll = (uint8_t)callArgs(line, true);
        for (int k = 0; k < out->callArgsAll; k++)
            out->use |= 1u << (10 + k);
        out->use |= (1u << 17) | (1u << 18); // f1/f2, ___div's arguments
        return;
    }
    // regRole() reads the trimmed line, registerUseDef() the line with its
    // trailing blanks: a word alone is the same to both, nothing named
    const char *sp = (const char *)memchr(line, ' ', trimmed);
    if (sp == NULL || (size_t)(sp - line) >= 24)
    {
        out->kind = IR_BARE;
        return;
    }
    out->kind = IR_INSTR;
    if (irWritesFirstOperandOnly(line, (size_t)(sp - line)))
        out->flags |= IR_WRITES_FIRST;
    bool writes = (out->flags & IR_WRITES_FIRST) != 0;
    // registerUseDef() stops at `retw`, which it knows reads a2 and f0/f2
    bool useDef = !(out->flags & IR_RETW);
    int index = 0;
    for (const char *p = sp; *p;)
    {
        while (*p == ' ' || *p == ',')
            p++;
        size_t n = strcspn(p, ", ");
        if (n == 0)
            break;
        uint32_t exact = irRegisterBit(p, n);
        uint32_t loose = useDefBit(p, n);
        if (index == 0)
        {
            out->first |= exact;
            if (useDef && writes)
                out->def |= loose;
            else if (useDef)
                out->use |= loose;
        }
        else
        {
            out->later |= exact;
            if (useDef)
                out->use |= loose;
        }
        index++;
        p += n;
    }
}

// ---- IRCache ----

static IRCache *g_activeCache = nullptr;

IRCache::IRCache() : _previous(g_activeCache)
{
    g_activeCache = this;
}

IRCache::~IRCache()
{
    free(_e);
    g_activeCache = _previous;
}

static inline uint32_t pointerHash(const char *p)
{
    uintptr_t v = (uintptr_t)p;
    v ^= v >> 15;
    return (uint32_t)(v * 2654435761u);
}

bool IRCache::grow()
{
    uint32_t live = 0;
    for (uint32_t i = 0; i < _cap; i++)
        if (_e[i].line != nullptr && _e[i].line != (const char *)1)
            live++;
    uint32_t cap = _cap == 0 ? 256 : (live * 2 < _cap ? _cap : _cap * 2);
    Entry *e = (Entry *)compile_alloc((size_t)cap * sizeof(Entry));
    if (e == nullptr)
        return false;
    memset(e, 0, (size_t)cap * sizeof(Entry));
    for (uint32_t i = 0; i < _cap; i++)
        if (_e[i].line != nullptr && _e[i].line != (const char *)1)
        {
            uint32_t k = pointerHash(_e[i].line) & (cap - 1);
            while (e[k].line != nullptr)
                k = (k + 1) & (cap - 1);
            e[k] = _e[i];
        }
    free(_e);
    _e = e;
    _cap = cap;
    _used = live;
    return true;
}

// The reference stays good until the next get() (which may move the table).
const IRLine &IRCache::get(const char *line)
{
    if (_cap != 0)
        for (uint32_t k = pointerHash(line) & (_cap - 1); _e[k].line != nullptr; k = (k + 1) & (_cap - 1))
            if (_e[k].line == line)
                return _e[k].d;
    if ((_used + 1) * 4 >= _cap * 3 && !grow())
    {
        static IRLine spare; // out of memory: decoded, not kept
        irDecode(line, &spare);
        return spare;
    }
    uint32_t k = pointerHash(line) & (_cap - 1);
    while (_e[k].line != nullptr && _e[k].line != (const char *)1)
        k = (k + 1) & (_cap - 1);
    if (_e[k].line == nullptr)
        _used++;
    _e[k].line = line;
    irDecode(line, &_e[k].d);
    return _e[k].d;
}

void IRCache::forget(const char *line)
{
    if (_cap == 0)
        return;
    for (uint32_t k = pointerHash(line) & (_cap - 1); _e[k].line != nullptr; k = (k + 1) & (_cap - 1))
        if (_e[k].line == line)
        {
            _e[k].line = (const char *)1;
            return;
        }
}

void IRCache::forgetAll()
{
    for (uint32_t i = 0; i < _cap; i++)
        _e[i].line = nullptr;
    _used = 0;
}

const IRLine &irDecodeCached(const char *line, IRLine &scratch)
{
    if (g_activeCache != nullptr && line != nullptr)
    {
#ifdef IR_VERIFY
        const IRLine &d = g_activeCache->get(line);
        irDecode(line, &scratch);
        if (memcmp(&d, &scratch, sizeof(IRLine)) != 0)
        {
            fprintf(stderr, "IR_VERIFY: a stale decoded line for \"%s\"\n", line);
            abort();
        }
        return d;
#else
        return g_activeCache->get(line);
#endif
    }
    irDecode(line, &scratch);
    return scratch;
}

void irLineFreed(const char *line)
{
    for (IRCache *c = g_activeCache; c != nullptr; c = c->_previousCache())
        c->forget(line);
}

void irLinesFreed()
{
    for (IRCache *c = g_activeCache; c != nullptr; c = c->_previousCache())
        c->forgetAll();
}
