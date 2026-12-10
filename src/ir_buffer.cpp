#include "ir_buffer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "parser_enum.h"
#include "string_constants.h"
#include "ir_mnemonics.h"

// Each method is Text's (stackfunctions.cpp) with an index for its
// iterator: _it == _size where Text's points at end().

IRBuffer::IRBuffer(Text *dest) : _dest(dest) {}

IRBuffer::~IRBuffer()
{
    // the Texts are globals too: at exit, nothing to give back
    ::free(_lines);
}

static int mnemonicIndex(const char *s, int n)
{
    int lo = 0, hi = IR_MNEMONICS - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        int c = strncmp(irMnemonics[mid], s, n);
        if (c == 0 && irMnemonics[mid][n] != 0)
            c = 1; // longer than s
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

int IRBuffer::addName(const char *s, int n)
{
    if (_nnames == _capNames)
    {
        int cap = _capNames ? _capNames * 2 : 32;
        char **m = (char **)realloc(_names, sizeof(char *) * cap);
        assert(m != NULL);
        _names = m;
        _capNames = cap;
    }
    char *c = (char *)malloc(n + 1);
    assert(c != NULL);
    memcpy(c, s, n);
    c[n] = 0;
    _names[_nnames] = _dest->acquire(c);
    return _nnames++;
}

void IRBuffer::releaseNames()
{
    for (int i = 0; i < _nnames; i++)
        _dest->release(_names[i]);
    ::free(_names);
    _names = nullptr;
    _nnames = _capNames = 0;
}

// a0..a15 / f0..f15 spelled as printed; -1 otherwise
static int registerNumber(const char *s, int n)
{
    if (n < 2 || n > 3)
        return -1;
    int v = 0;
    for (int i = 1; i < n; i++)
    {
        if (s[i] < '0' || s[i] > '9')
            return -1;
        v = v * 10 + (s[i] - '0');
    }
    return v <= 15 ? v : -1;
}

// a number as %d prints it; false otherwise
static bool number(const char *s, int n, int32_t *out)
{
    int i = s[0] == '-' ? 1 : 0;
    if (i == n || n - i > 10)
        return false;
    int64_t v = 0;
    for (int k = i; k < n; k++)
    {
        if (s[k] < '0' || s[k] > '9')
            return false;
        v = v * 10 + (s[k] - '0');
    }
    if (i)
        v = -v;
    if (v < INT32_MIN || v > INT32_MAX)
        return false;
    *out = (int32_t)v;
    return true;
}

// Operand k of l: the n characters at p, a register, a number or a name.
void IRBuffer::operand(const char *p, int n, IRInstr *l, int k)
{
    int32_t v;
    int r = (p[0] == 'a' || p[0] == 'f') ? registerNumber(p, n) : -1;
    if (r >= 0)
    {
        l->v[k] = r;
        l->flags |= (p[0] == 'a' ? IR_REG_A : IR_REG_F) << (1 + 2 * k);
    }
    else if (number(p, n, &v))
    {
        l->v[k] = v;
        l->flags |= IR_NUMBER << (1 + 2 * k);
    }
    else
    {
        l->v[k] = addName(p, n);
        l->flags |= IR_NAME << (1 + 2 * k);
    }
}

// emit()'s record, from op's format: `movi a%d,%d` is movi, a register and
// a number taken from args; a fixed operand (the a1 of `entry a1,%d`, the
// b0 of a float compare) is kept as it is. False when the format is not
// one mnemonic and up to three such operands.
bool IRBuffer::fromFormat(const char *f, const int *args, int nargs, IRInstr *l)
{
    const char *sp = strchr(f, ' ');
    int m = sp ? (int)(sp - f) : (int)strlen(f);
    int op = mnemonicIndex(f, m);
    if (op < 0)
        return false;
    l->op = (uint16_t)op;
    l->nops = 0;
    l->flags = 0;
    l->v[0] = l->v[1] = l->v[2] = 0;
    int used = 0, names = _nnames;
    const char *p = sp ? sp + 1 : NULL;
    while (p != NULL)
    {
        const char *e = strchr(p, ',');
        int n = e ? (int)(e - p) : (int)strlen(p);
        int k = l->nops;
        if (k == 3 || n == 0)
            break;
        if (n == 3 && p[0] == 'a' && p[1] == '%' && p[2] == 'd' && used < nargs)
        {
            l->v[k] = args[used++];
            l->flags |= IR_REG_A << (1 + 2 * k);
        }
        else if (n == 3 && p[0] == 'f' && p[1] == '%' && p[2] == 'd' && used < nargs)
        {
            l->v[k] = args[used++];
            l->flags |= IR_REG_F << (1 + 2 * k);
        }
        else if (n == 2 && p[0] == '%' && p[1] == 'd' && used < nargs)
        {
            l->v[k] = args[used++];
            l->flags |= IR_NUMBER << (1 + 2 * k);
        }
        else if (memchr(p, '%', n) == NULL && memchr(p, ' ', n) == NULL)
            operand(p, n, l, k);
        else
            break;
        l->nops++;
        p = e ? e + 1 : NULL;
    }
    if (p != NULL || used != nargs)
    {
        while (_nnames > names)
            _dest->release(_names[--_nnames]);
        return false;
    }
    return true;
}

// The record of a line, when it has one: a label, or a known mnemonic and
// at most three operands. Whether it prints back the same is textLine()'s
// to check.
bool IRBuffer::decode(const char *s, IRInstr *l)
{
    int len = (int)strlen(s);
    if (strcmp(s, " ") == 0)
    {
        l->op = IR_OP_BLANK;
        l->nops = 0;
        l->flags = 0;
        return true;
    }
    if (len == 0 || len > 150 || s[0] == ' ')
        return false;
    for (int i = 0; i < len; i++)
        if (s[i] == '\n' || s[i] == '\t')
            return false;
    l->flags = 0;
    l->nops = 0;
    l->v[0] = l->v[1] = l->v[2] = 0;
    if (s[len - 1] == ':')
    {
        for (int i = 0; i < len; i++)
            if (s[i] == ' ' || s[i] == ',')
                return false;
        l->op = IR_OP_LABEL;
        l->v[0] = addName(s, len - 1);
        return true;
    }
    const char *sp = strchr(s, ' ');
    int m = sp ? (int)(sp - s) : len;
    int op = mnemonicIndex(s, m);
    if (op < 0)
        return false;
    l->op = (uint16_t)op;
    if (sp == NULL)
        return true;
    const char *p = sp + 1;
    while (true)
    {
        const char *e = strchr(p, ',');
        int n = e ? (int)(e - p) : (int)(s + len - p);
        if (n == 0 || memchr(p, ' ', n) != NULL)
            return false;
        int k = l->nops;
        int32_t v;
        if (k == 3)
        {
            // a fourth, the last: a number, packed with the third
            if (e != NULL || !number(p, n, &v) || v < 0 || v > 0xFFFF || irKind(l->flags, 2) != IR_NUMBER ||
                l->v[2] < 0 || l->v[2] > 0xFFFF)
                return false;
            l->v[2] = (l->v[2] << 16) | v;
            l->nops = 4;
            return true;
        }
        operand(p, n, l, k);
        l->nops++;
        if (e == NULL)
            return true;
        p = e + 1;
    }
}

IRInstr IRBuffer::textLine(char *s)
{
    IRInstr l;
    int names = _nnames;
    if (decode(s, &l))
    {
        char buf[160];
        if (strcmp(printed(l, buf, sizeof(buf)), s) == 0)
        {
            free(s);
            return l;
        }
    }
    // not one: the names it took given back
    while (_nnames > names)
        _dest->release(_names[--_nnames]);
    l.op = IR_OP_TEXT;
    l.nops = 0;
    l.flags = 0;
    l.text = _dest->acquire(s);
    return l;
}

void IRBuffer::release(IRInstr &l)
{
    if (l.op == IR_OP_TEXT)
        _dest->release(l.text);
}

int IRBuffer::insertAt(int at, const IRInstr &l)
{
    if (_size == _cap)
    {
        int cap = _cap ? _cap * 2 : 64;
        IRInstr *n = (IRInstr *)realloc(_lines, sizeof(IRInstr) * cap);
        assert(n != NULL);
        _lines = n;
        _cap = cap;
    }
    memmove(_lines + at + 1, _lines + at, sizeof(IRInstr) * (_size - at));
    _lines[at] = l;
    _size++;
    return at;
}

int IRBuffer::childAt(int pos)
{
    if (pos >= _size || pos < 0)
        return _size;
    return pos;
}

char *IRBuffer::printed(const IRInstr &l, char *out, size_t n)
{
    if (l.op == IR_OP_TEXT)
        return l.text;
    if (l.op == IR_OP_LABEL)
    {
        snprintf(out, n, "%s:", _names[l.v[0]]);
        return out;
    }
    if (l.op == IR_OP_BLANK)
    {
        snprintf(out, n, " ");
        return out;
    }
    if (!(l.flags & IR_FORMAT))
    {
        int w = snprintf(out, n, "%s", irMnemonics[l.op]);
        for (int k = 0; k < l.nops && k < 3 && w < (int)n; k++)
        {
            const char *sep = k == 0 ? " " : ",";
            switch (irKind(l.flags, k))
            {
            case IR_REG_A:
                w += snprintf(out + w, n - w, "%sa%d", sep, (int)l.v[k]);
                break;
            case IR_REG_F:
                w += snprintf(out + w, n - w, "%sf%d", sep, (int)l.v[k]);
                break;
            case IR_NUMBER:
                if (k == 2 && l.nops == 4)
                    w += snprintf(out + w, n - w, ",%d,%d", (int)(l.v[2] >> 16), (int)(l.v[2] & 0xFFFF));
                else
                    w += snprintf(out + w, n - w, "%s%d", sep, (int)l.v[k]);
                break;
            default:
                w += snprintf(out + w, n - w, "%s%s", sep, _names[l.v[k]]);
                break;
            }
        }
        return out;
    }
    const char *f = asmInstructionsName[l.op];
    switch (l.nops)
    {
    case 0:
        snprintf(out, n, "%s", f);
        break;
    case 1:
        snprintf(out, n, f, l.v[0]);
        break;
    case 2:
        snprintf(out, n, f, l.v[0], l.v[1]);
        break;
    default:
        snprintf(out, n, f, l.v[0], l.v[1], l.v[2]);
        break;
    }
    return out;
}

// Text::addAfter(char *)
void IRBuffer::addLine(const IRInstr &l)
{
    if (_beforeFirst)
    {
        _beforeFirst = false;
        _it = insertAt(0, l);
    }
    else if (_it == _size)
    {
        _it = insertAt(_size, l);
    }
    else
    {
        _it = insertAt(_it + 1, l);
    }
    position++;
}

static void checkFormat(int op, int nops)
{
#ifndef NDEBUG
    // only numbers: no name (%s) can be kept as one
    const char *f = asmInstructionsName[op];
    int n = 0;
    for (const char *p = f; *p; p++)
        if (*p == '%')
        {
            assert(p[1] == 'd');
            n++;
        }
    assert(n == nops);
#else
    (void)op;
    (void)nops;
#endif
}

void IRBuffer::emitN(int op, int nops, int a, int b, int c)
{
    checkFormat(op, nops);
    IRInstr l;
    const int args[3] = {a, b, c};
    if (fromFormat(asmInstructionsName[op], args, nops, &l))
    {
        addLine(l);
        return;
    }
    l.op = (uint16_t)op;
    l.nops = (uint8_t)nops;
    l.flags = IR_FORMAT;
    l.v[0] = a;
    l.v[1] = b;
    l.v[2] = c;
    addLine(l);
}
void IRBuffer::emit(int op) { emitN(op, 0, 0, 0, 0); }
void IRBuffer::emit(int op, int a) { emitN(op, 1, a, 0, 0); }
void IRBuffer::emit(int op, int a, int b) { emitN(op, 2, a, b, 0); }
void IRBuffer::emit(int op, int a, int b, int c) { emitN(op, 3, a, b, c); }

void IRBuffer::addAfter(char *s)
{
    addLine(textLine(s));
}

void IRBuffer::addAfter(const char *s)
{
    addAfter(strdup(s));
}

// Text::addAfter(int, char *)
void IRBuffer::addAfter(int pos, char *s)
{
    _beforeFirst = false;
    if (pos < 0)
    {
        insertAt(0, textLine(s));
        position++;
        _it = childAt(position - 1);
        return;
    }
    _it = childAt(pos);
    addAfter(s);
    position--;
    _it = childAt(position);
    position++;
}

// Text::addBefore(char *)
void IRBuffer::addBefore(char *s)
{
    _it = insertAt(_it, textLine(s));
    _it++;
    position++;
}

void IRBuffer::addBefore(const char *s)
{
    addBefore(strdup(s));
}

// Text::addBefore(int, char *)
void IRBuffer::addBefore(int pos, char *s)
{
    _beforeFirst = false;
    _it = childAt(pos - 1);
    addBefore(s);
    position--;
    _it = childAt(position);
    position++;
}

void IRBuffer::addAfterNoDouble(char *s)
{
    if (_it != _size && strcmp(current(), s) == 0)
    {
        free(s);
        return;
    }
    addAfter(s);
}

void IRBuffer::replaceText(int pos, char *s)
{
    if (pos >= 0 && pos < _size)
    {
        // pooled before the old use goes back (Text::replaceText())
        IRInstr l = textLine(s);
        release(_lines[pos]);
        _lines[pos] = l;
    }
    else
        free(s);
}

void IRBuffer::replaceText(int pos, const char *s)
{
    replaceText(pos, strdup(s));
}

void IRBuffer::blankCurrent()
{
    int i = currentPos();
    if (i < 0 || i >= _size)
        return;
    if (_lines[i].op == IR_OP_BLANK)
        return;
    release(_lines[i]);
    _lines[i].op = IR_OP_BLANK;
    _lines[i].nops = 0;
    _lines[i].flags = 0;
}

bool IRBuffer::currentMovi(int reg, int32_t *value)
{
    static int moviOp = -2;
    if (moviOp == -2)
        moviOp = mnemonicIndex("movi", 4);
    if (_it >= _size)
        return false;
    const IRInstr &l = _lines[_it];
    if (l.op != moviOp || (l.flags & IR_FORMAT) || l.nops != 2 || irKind(l.flags, 0) != IR_REG_A ||
        irKind(l.flags, 1) != IR_NUMBER || l.v[0] != reg)
        return false;
    *value = l.v[1];
    return true;
}

char *IRBuffer::current()
{
    if (_it >= _size)
        return _end_text; // Text read past its last line here
    return printed(_lines[_it], _print, sizeof(_print));
}

char *IRBuffer::back()
{
    if (_size == 0)
        return _end_text;
    return printed(_lines[_size - 1], _print, sizeof(_print));
}

void IRBuffer::putIteratorAtPos(int pos)
{
    _beforeFirst = pos < 0 && _size > 0;
    _it = childAt(pos);
}

int IRBuffer::currentPos()
{
    if (_it == _size)
        return _size - 1;
    return _it;
}

void IRBuffer::begin()
{
    _beforeFirst = false;
    _it = 0;
    position = 0;
}

void IRBuffer::end()
{
    _beforeFirst = false;
    _it = childAt(_size - 1);
}

void IRBuffer::pop()
{
    if (_size > 0)
    {
        release(_lines[_size - 1]);
        _size--;
        position--;
        _it = _size - 1;
        if (_it < 0)
            _it = 0;
    }
}

int IRBuffer::get()
{
    return position - 1;
}

int IRBuffer::size()
{
    return _size;
}

void IRBuffer::clear()
{
    for (int i = 0; i < _size; i++)
        release(_lines[i]);
    ::free(_lines);
    _lines = nullptr;
    _size = _cap = 0;
    _it = 0;
    position = 0;
    _beforeFirst = false;
    sp.clear();
    releaseNames();
}

#ifdef IR_STATS
// -DIR_STATS: how many lines were records, by shape, and the text ones
long irStats[4];
#endif

void IRBuffer::flush()
{
    _dest->end();
    for (int i = 0; i < _size; i++)
    {
        IRInstr &l = _lines[i];
#ifdef IR_STATS
        irStats[l.op == IR_OP_TEXT ? 3 : (l.op == IR_OP_LABEL || l.op == IR_OP_BLANK) ? 2 : (l.flags & IR_FORMAT) ? 0 : 1]++;
        if (l.op == IR_OP_TEXT && getenv("IR_STATS_TEXT"))
            fprintf(stderr, "TEXT|%s|\n", l.text);
#endif
        if (l.op == IR_OP_TEXT)
            _dest->appendPooled(l.text); // the use moves to the Text
        else
        {
            char buf[160];
            printed(l, buf, sizeof(buf));
            _dest->appendPooled(_dest->acquire(strdup(buf)));
        }
    }
    ::free(_lines);
    _lines = nullptr;
    _size = _cap = 0;
    _it = 0;
    position = 0;
    _beforeFirst = false;
    sp.clear();
    releaseNames();
}

extern Text functionText, footer, asmFunctions; // visitnode.cpp
IRBuffer irContent(&functionText), irFooter(&footer), irAsmFunctions(&asmFunctions);
