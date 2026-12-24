#pragma once
// SplitResult: a line of assembly cut at a delimiter, for optimize.cpp and
// asm_parser.cpp (one definition: two different structs of this name in
// two files made the linker use one's get() for the other's object).
#include <stdlib.h>
#include <string.h>

// A space/comma split of an assembly-line fragment, with str_split()'s
// pieces: the text between two delimiters, empty ones included, and the
// rest after the last one unless it is empty. str_split() allocated every
// piece; here the line is copied once (into the object for a short one)
// and cut in place -- a fifth of optimize()'s time was those allocations.
// The pieces live as long as the SplitResult.
struct SplitResult
{
    SplitResult(const char *str, const char *delim)
    {
        size_t len = strlen(str);
        buf = len < sizeof(inlineBuf) ? inlineBuf : (char *)malloc(len + 1);
        memcpy(buf, str, len + 1);
        size_t dl = strlen(delim);
        char *last = buf, *p = buf;
        if (dl == 1)
        {
            // (one character between the parts, as nearly always: compared
            // as it is, not by a call for each character of the line)
            const char c = delim[0];
            for (; *p; p++)
                if (*p == c)
                {
                    *p = 0;
                    add(last);
                    last = p + 1;
                }
        }
        else
            while (*p)
            {
                if (strncmp(delim, p, dl) == 0)
                {
                    *p = 0;
                    add(last);
                    p += dl;
                    last = p;
                }
                else
                    p++;
            }
        if (last < buf + len)
            add(last);
    }
    ~SplitResult()
    {
        if (buf != inlineBuf)
            free(buf);
        if (more != NULL)
            free(more);
    }
    int size() { return n; }
    char *get(int i) { return i < kInline ? parts[i] : more[i - kInline]; }

private:
    static const int kInline = 8;
    char inlineBuf[96];
    char *buf;
    char *parts[kInline];
    char **more = NULL;
    int n = 0, moreCap = 0;
    void add(char *s)
    {
        if (n < kInline)
            parts[n++] = s;
        else
        {
            if (n - kInline == moreCap)
            {
                moreCap = moreCap ? moreCap * 2 : 8;
                more = (char **)realloc(more, moreCap * sizeof(char *));
            }
            more[n++ - kInline] = s;
        }
    }
    SplitResult(const SplitResult &) = delete;
    SplitResult &operator=(const SplitResult &) = delete;
};
