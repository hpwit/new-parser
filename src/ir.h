#pragma once
// A line of the compiler's assembly text, decoded once into numbers: the
// first step of the struct IR (docs/struct_ir_plan.md). The optimizer's
// analyses asked the same questions of the same text again and again --
// which registers a line reads or writes, whether it is a label or a
// call -- re-reading the characters each time (liveAcrossCall() parsed
// every line once per register it looked for). They now decode a line
// once and test bits.
//
// The answers are exactly the text functions' (regRole(),
// registerUseDef(), isCallLine(), callArgumentCount() in optimize.cpp):
// built with IR_VERIFY, optimize.cpp computes both and stops at the first
// difference, over every script of test/corpus.
//
// Registers are bits: a0..a15 are bits 0..15, f0..f15 bits 16..31.
#include <stddef.h>
#include <stdint.h>

enum IRKind : uint8_t
{
    IR_EMPTY,  // nothing but blanks
    IR_LABEL,  // a ':' anywhere in the line
    IR_CALL,   // `call8 ` or `callExt `
    IR_BARE,   // one word, no operands (`nop.n`, `retw.n`), or a mnemonic too long to be one
    IR_INSTR,  // a mnemonic and its operands
};

enum IRFlag : uint8_t
{
    IR_WRITES_FIRST = 1, // the first operand is written, not read (see writesFirstOperandOnly())
    IR_RETW = 2,         // starts with `retw`
    IR_RETW_N = 4,       // is exactly `retw.n`
    IR_JUMP = 8,         // starts with `j ` (an unconditional jump)
};

struct IRLine
{
    // Registers named, spelled exactly a0..a15 / f0..f15: as the first
    // operand, and as any later one (what regRole() compares).
    uint32_t first;
    uint32_t later;
    // What registerUseDef() gives: read and written.
    uint32_t use;
    uint32_t def;
    IRKind kind;
    uint8_t flags;
    // A call's argument registers from a10 (callArgumentCount()): by its
    // signature, and with a variadic one counted as six.
    uint8_t callArgs;
    uint8_t callArgsAll;
};

// What a line does to a register (optimize.cpp's RegRole, same values).
enum IRRole : uint8_t
{
    IR_UNTOUCHED,
    IR_READ,
    IR_WRITTEN,
};

// Decodes `line` (blanks around it are skipped).
void irDecode(const char *line, IRLine *out);

// The bit of a register spelled exactly a0..a15 or f0..f15 (`n` characters
// at `s`), 0 for anything else.
uint32_t irRegisterBit(const char *s, size_t n);
inline uint32_t irRegisterBit(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return irRegisterBit(s, n);
}

// regRole() for the register `bit`: a call reads its argument registers
// (all six of a variadic one when `allVarargs`), an instruction reads a
// register it names after the first operand, and writes the first one
// when it is known to write it only.
inline IRRole irRole(const IRLine &l, uint32_t bit, bool allVarargs = false)
{
    switch (l.kind)
    {
    case IR_CALL:
    {
        int n = allVarargs ? l.callArgsAll : l.callArgs;
        return (bit & (((1u << n) - 1) << 10)) ? IR_READ : IR_UNTOUCHED;
    }
    case IR_INSTR:
        if (l.later & bit)
            return IR_READ;
        if (l.first & bit)
            return (l.flags & IR_WRITES_FIRST) ? IR_WRITTEN : IR_READ;
        return IR_UNTOUCHED;
    default:
        return IR_UNTOUCHED;
    }
}

// Whether `op` (a mnemonic) writes its first operand without reading it.
bool irWritesFirstOperandOnly(const char *op, size_t n);

// Decoded lines kept for a pass that reads the same lines again and again
// (the loop-register pass rebuilds a function's flow after each round of
// changes). Keyed by the line's address in its Text: Text tells
// irLineFreed() when it frees a line, so a new line that gets the same
// address is decoded afresh. One cache is active at a time, from its
// construction to its destruction; while none is, irDecodeCached() just
// decodes. Meant to live for one function: its memory is its lines'.
class IRCache
{
public:
    IRCache();
    ~IRCache();
    const IRLine &get(const char *line);
    void forget(const char *line);
    void forgetAll();
    IRCache *_previousCache() const { return _previous; }

private:
    struct Entry
    {
        const char *line; // NULL empty, (const char *)1 removed
        IRLine d;
    };
    Entry *_e = nullptr;
    uint32_t _cap = 0, _used = 0;
    IRCache *_previous;
    bool grow();
};

// The decoded `line`, from the active cache, or decoded into `scratch`.
const IRLine &irDecodeCached(const char *line, IRLine &scratch);

// For Text: a line was freed, or all of a Text's lines were.
void irLineFreed(const char *line);
void irLinesFreed();
