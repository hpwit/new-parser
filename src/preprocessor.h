#pragma once
#ifndef __PREPROCESSOR__
#define __PREPROCESSOR__
// The lines that start with # (#define, #undef, #if, #ifdef, #ifndef,
// #elif, #else, #endif, #error) and the macros with parameters. The
// tokenizer calls this as it reads: there is no pass over the whole script
// before, nor a copy of it.
#include "tokenize.h"

// In what a macro call becomes: the end of it (the position in the script's
// line is again the script's own), and a name that is not to be replaced
// (a macro inside its own text, as in C).
#define MACRO_END_MARK '\x02'
#define MACRO_KEEP_MARK '\x03'

// A script starts being read; nothing is left of the last one.
void preprocessorNewScript();
// The script has been read to its end: an #if left open is an error.
void preprocessorEnd();

// The tokenizer has just read a #: the line is read to its end (not the end
// of line itself), and so are the lines that an #if leaves out.
void preprocessorLine(Script *script, bool countLines);

// The tokenizer has just read a word that a #define gave.
//   0  it is not to be replaced (a macro with parameters without its
//      parenthesis): nothing was read
//   1  its text is in the script, to be read next (or it is empty)
int macroUse(Script *script, char *deb, char *end, bool countLines);

// After MACRO_END_MARK.
void macroEnd();
// Not 0: the tokens come from a macro's text; where its call is in the line.
int macroPosition();

// The text of a shader or vector function (malloc()ed), which the
// translator reads by itself: its # lines done and blanked, its macros
// replaced, the same lines. NULL when there is nothing to do, or an error.
char *preprocessShader(const char *text, int line);

// The first error in all this: false when there was none. The token has
// its place; `into` gets what is wrong.
bool preprocessorError(Token *at, char *into, int size);

#endif
