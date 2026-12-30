// asm_riscv.h: the back end for the RISC-V chips with a floating point unit
// (ESP32-S31, ESP32-P4).
//
// The compiler ends with a text of Xtensa instructions, optimized: this
// turns that text into RISC-V machine code, function by function, just
// before it would be assembled. What the language means, the optimizer and
// the format of a compiled script are the same on every chip.
//
// The registers. Xtensa's calls turn the register window: what a function
// calls a10...a15 is a2...a7 for the function it calls, and its own a2...a7
// come back untouched. Here:
//
//     a10...a15 (arguments given, result)   a0...a5, where C has them too
//     a2...a7   (kept through a call)       s0...s5, saved by who uses them;
//                                           a0...a5 themselves in a function
//                                           that calls nothing
//     a8, a9                                t1, t2
//     a1                                    sp
//     f0...f7, f8...f15                     ft0...ft7, fa0...fa7
//     the shift amount, b0, a loop's count  t5, t6, t4
//     (the translation's own)               t0, t3, ft8
//     the table of addresses at the code's start, + 2048   s11
//
// The 32 bytes Xtensa keeps free at the top of a frame for its window hold
// ra and s0...s5.
#pragma once
#include <stdint.h>
#include "vect.h"
#include "stackfunctions.h"

#if defined(__riscv) && !defined(__riscv_flen)
#error "ESPLiveScript 2: this chip has no floating point unit (the RISC-V chips it works on: ESP32-S31, ESP32-P4)"
#endif

// On such a chip always; on a computer with -DASM_TARGET_RISCV (the tests).
#if defined(__riscv) && !defined(ASM_TARGET_RISCV)
#define ASM_TARGET_RISCV 1
#endif
#ifndef ASM_TARGET_RISCV
#define ASM_TARGET_RISCV 0
#endif

// The address calculation and bit instructions (Zba, Zbb): the ESP32-S31 has
// them, the ESP32-P4 has not.
#ifndef ASM_RISCV_B
#if defined(__riscv) && !defined(__riscv_zba)
#define ASM_RISCV_B 0
#else
#define ASM_RISCV_B 1
#endif
#endif

#if ASM_TARGET_RISCV

// s11 is the code's start plus this: a slot of the table is one load away
#define ASM_RISCV_TABLE_BIAS 2048

// Which parameters of a C function are floats (bit i), and whether it
// returns one (bit 31): C passes those in the floating point registers. The
// code generator says it at each call (visitnode.cpp); label: "@_name(...)".
void riscvExternalFloats(const char *label, uint32_t mask);
void riscvExternalFloatsReset();

// What the translation asks of the assembler.
struct RiscvLabels
{
    // the place in the code's table of a label of the header (-1: none);
    // call: it is a C function's, called (its address is put there when the
    // script is loaded)
    int (*slot)(const char *label, bool call);
    // a function starts at this address
    void (*function)(const char *label, uint32_t address);
};

// The text's functions as machine code, appended to `code`, whose first
// instruction is at address `base` of the script's code. The text's lines
// are freed as they are translated. NULL, or what is wrong (malloc()ed).
char *riscvTranslate(Text *text, vect<uint32_t> &code, uint32_t base, const RiscvLabels &labels);
// the calls between functions, once every text is translated
char *riscvLinkCalls(vect<uint32_t> &code, uint32_t base);

#endif
