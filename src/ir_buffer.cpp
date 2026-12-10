#include "ir_buffer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "parser_enum.h"
#include "string_constants.h"

// Each method is Text's (stackfunctions.cpp) with an index for its
// iterator: _it == _size where Text's points at end().

IRBuffer::IRBuffer(Text *dest) : _dest(dest) {}

IRBuffer::~IRBuffer()
{
    // the Texts are globals too: at exit, nothing to give back
    ::free(_lines);
}

IRInstr IRBuffer::textLine(char *s)
{
    IRInstr l;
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
    l.op = (uint16_t)op;
    l.nops = (uint8_t)nops;
    l.flags = 0;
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
    if (_lines[i].op == IR_OP_TEXT && strcmp(_lines[i].text, " ") == 0)
        return;
    replaceText(i, " ");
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
}

void IRBuffer::flush()
{
    _dest->end();
    for (int i = 0; i < _size; i++)
    {
        IRInstr &l = _lines[i];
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
}

extern Text content, footer, asmFunctions; // visitnode.cpp
IRBuffer irContent(&content), irFooter(&footer), irAsmFunctions(&asmFunctions);
