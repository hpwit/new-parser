#pragma once
#ifndef __SHADER__
#define __SHADER__
// Shaders for the ESP32-S3: a function run for every pixel of a picture,
// 8 pixels at a time, in PIE instructions (see shader.cpp).
#include "tokenize.h"

// The tokenizer has just read the word `shader`. If a shader function
// follows (`shader uint16_t name(vint16 x, int y) { ... }`) it is read to
// its closing brace and what replaces it is put in the script, to be read
// next: plain LiveScript and an __ASM__ function in PIE instructions.
//   0  some other use of the word: nothing was read
//   1  replaced
//   2  an error in the shader: *error is the token to give the parser
//      (TokenShaderError, at the place of the error)
// vector true: the word was `vector`, and what follows may be a vector
// function (`vector void name(vint16 a, vint16 b, int k) { ... }`, or
// `vector int`): each vint16 parameter is 8 numbers of an s_int array. It
// is called as it is declared, name(x, y, k), for 8 numbers.
int shaderDefinition(Script *script, int line, Token *error, bool vector = false);

// The tokenizer has just read `vloop`. When the call's second argument is a
// vector function, vloop(count, name, x, y, k) is replaced by a call of the
// function that runs it over count numbers: true. False: nothing was read.
bool vectorLoopCall(Script *script);

// The tokenizer has just read `shade` (rows false) or `shadeRows` (rows
// true). When the call's last argument is a shader, the call is replaced
// by a call of that shader's own function: true. False: nothing was read.
bool shaderCall(Script *script, bool rows);

// What the last error was, for the parser's message.
void shaderErrorDetail(char *into, int size);

// A line of the script for an error message, to its end, without the line
// numbers the translator puts in what it writes.
void shaderCopyLine(char *into, int size, const char *line);

// The LiveScript written for the shaders of the last script compiled, one
// after the other; each starts with a comment giving its cost. NULL when
// there is none. After a compile it is only there if asked for before
// (shaderKeepGenerated(true)): for the tests and for curiosity.
const char *shaderGenerated();
void shaderKeepGenerated(bool on);

// A script starts being read.
void shaderNewScript();
// The end of a compile that went well: the texts are no longer needed.
void shaderRelease();
// Nothing is left of the last compile (but the text asked for with
// shaderKeepGenerated(), until the next script).
void shaderReset();

// The line number of what follows in a text written by the translator:
// this character, the number in decimal, this character again.
#define SHADER_LINE_MARK '\x01'

#endif
