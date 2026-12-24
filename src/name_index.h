#pragma once
// A name -> number table for the passes over the assembly text: which
// line a label is on, the last line that branches to it. Replaces the
// scans of the whole text per branch that made relaxBranches(),
// findLoopHeads() and buildFlow() grow with the square of a script's
// size. Open addressing, FNV-1a, its own copies of the names; lives for
// one pass (compile_alloc()/free(), nothing kept between compiles).
// NameIndex(true) borrows the names instead: it keeps the pointers it is
// given, for a pass whose names stay where they are for as long as the
// index lives (labels in the lines of a text no line of which is freed
// meanwhile). No allocation for each name then.
#include "vect.h" // compile_alloc()
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

class NameIndex
{
public:
    explicit NameIndex(bool borrowNames = false) : _borrow(borrowNames) {}
    ~NameIndex() { clear(); }

    // The number stored for the `len` characters at `name`, or `missing`.
    int get(const char *name, size_t len, int missing = -1) const
    {
        if (_cap == 0)
            return missing;
        for (uint32_t i = hash(name, len) & (_cap - 1);; i = (i + 1) & (_cap - 1))
        {
            const Entry &e = _e[i];
            if (e.name == NULL)
                return missing;
            if (e.len == len && memcmp(e.name, name, len) == 0)
                return e.value;
        }
    }
    int get(const char *name, int missing = -1) const { return get(name, strlen(name), missing); }

    // Stores `value` for the name; with `keepFirst`, a name already there
    // keeps the number it has. Returns false only out of memory.
    bool put(const char *name, size_t len, int value, bool keepFirst = false)
    {
        if ((_used + 1) * 4 >= _cap * 3 && !grow())
            return false;
        uint32_t i = hash(name, len) & (_cap - 1);
        for (;; i = (i + 1) & (_cap - 1))
        {
            Entry &e = _e[i];
            if (e.name == NULL)
                break;
            if (e.len == len && memcmp(e.name, name, len) == 0)
            {
                if (!keepFirst)
                    e.value = value;
                return true;
            }
        }
        char *copy;
        if (_borrow)
            copy = (char *)name; // (never written through, never freed)
        else
        {
            copy = (char *)malloc(len + 1);
            if (copy == NULL)
                return false;
            memcpy(copy, name, len);
            copy[len] = 0;
        }
        _e[i].name = copy;
        _e[i].len = (uint32_t)len;
        _e[i].value = value;
        _used++;
        return true;
    }
    bool put(const char *name, int value, bool keepFirst = false) { return put(name, strlen(name), value, keepFirst); }

    // Adds `by` to every number above `after` (lines inserted after line
    // `after` move the ones below them down).
    void shiftAbove(int after, int by)
    {
        for (uint32_t i = 0; i < _cap; i++)
            if (_e[i].name != NULL && _e[i].value > after)
                _e[i].value += by;
    }

    int size() const { return (int)_used; }

    void clear()
    {
        if (!_borrow)
            for (uint32_t i = 0; i < _cap; i++)
                free(_e[i].name);
        free(_e);
        _e = NULL;
        _cap = _used = 0;
    }

private:
    struct Entry
    {
        char *name;
        uint32_t len;
        int value;
    };
    Entry *_e = NULL;
    uint32_t _cap = 0, _used = 0;
    bool _borrow = false;

    static uint32_t hash(const char *s, size_t len)
    {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < len; i++)
        {
            h ^= (uint8_t)s[i];
            h *= 16777619u;
        }
        return h;
    }

    bool grow()
    {
        uint32_t cap = _cap == 0 ? 64 : _cap * 2;
        Entry *e = (Entry *)compile_alloc(cap * sizeof(Entry));
        if (e == NULL)
            return false;
        memset(e, 0, cap * sizeof(Entry));
        for (uint32_t i = 0; i < _cap; i++)
            if (_e[i].name != NULL)
            {
                uint32_t k = hash(_e[i].name, _e[i].len) & (cap - 1);
                while (e[k].name != NULL)
                    k = (k + 1) & (cap - 1);
                e[k] = _e[i];
            }
        free(_e);
        _e = e;
        _cap = cap;
        return true;
    }
};
