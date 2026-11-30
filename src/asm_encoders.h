#pragma once
#ifndef __ASM_ENCODERS__
#define __ASM_ENCODERS__
// Per-instruction Xtensa bit encoders and their operand-type signatures.
// Ported verbatim (pure integer bit math, no strings/containers involved)
// from the upstream ESPLiveScript asm_parser_LMbin.h.
#include "asm_types.h"
#include <stdint.h>
#include <stdio.h>

// Base 2/3-operand shape tables, several bin_* encoders below alias
// against these (e.g. op_and = op_add: "and"/"or"/"add"/"sub" all take
// three registers). Ported from the (otherwise-superseded) old operand
// table in upstream asm_struct_enum.h -- these specific declarations are
// still live dependencies of asm_parser_LMbin.h.
const operandeType op_mov_n[2] = {operandeType::registers, operandeType::registers};
const operandeType *const op_mov = op_mov_n;
const operandeType op_l8ui[3] = {operandeType::registers, operandeType::registers, operandeType::l0_255};
const operandeType *const op_s8i = op_l8ui;
const operandeType op_l16si[3] = {operandeType::registers, operandeType::registers, operandeType::l0_510};
const operandeType *const op_l16ui = op_l16si;
const operandeType *const op_s16i = op_l16si;
const operandeType op_l32i_n[3] = {operandeType::registers, operandeType::registers, operandeType::l0_60};
const operandeType op_s32i[3] = {operandeType::registers, operandeType::registers, operandeType::l0_1020};
const operandeType *const op_s32i_n = op_l32i_n;
const operandeType *const op_l32i = op_s32i;
const operandeType op_lsi[3] = {operandeType::floatregisters, operandeType::registers, operandeType::l0_1020};
const operandeType *const op_ssi = op_lsi;
const operandeType op_rfr[2] = {operandeType::registers, operandeType::floatregisters};
const operandeType op_wfr[2] = {operandeType::floatregisters, operandeType::registers};
const operandeType op_add[3] = {operandeType::registers, operandeType::registers, operandeType::registers};
const operandeType *const op_quou = op_add;
const operandeType *const op_sub = op_add;
const operandeType *const op_mull = op_add;
const operandeType *const op_addx2 = op_add;
const operandeType *const op_addx4 = op_add;
const operandeType *const op_addx8 = op_add;
const operandeType *const op_subx2 = op_add;
const operandeType *const op_subx4 = op_add;
const operandeType *const op_subx8 = op_add;

const operandeType op_rsr[2] = {operandeType::registers, operandeType::l0_255};

uint32_t bin_rsr(uint32_t *values)
{
    return 0x0 + ((values[0] << 4) & 0xF0) + ((values[1] << 8) & 0xFF00) + 0x030000;
}

uint32_t bin_wsr(uint32_t *values)
{
    return 0x0 + ((values[0] << 4) & 0xF0) + ((values[1] << 8) & 0xFF00) + 0x130000;
}

uint32_t bin_mov_n(uint32_t *values)
{
    return 0xd + ((values[0] << 4) & 0xF0) + ((values[1] << 8) & 0xF00);
}

uint32_t bin_sll(uint32_t *values)
{
    return ((values[0] << 12) & 0xF000) + ((values[1] << 8) & 0xF00) + 0xa10000;
}
const operandeType op_ssl[1] = {operandeType::registers};
uint32_t bin_ssl(uint32_t *values)
{
    return ((values[0] << 8) & 0xF00) + 0x401000;
}

uint32_t bin_srl(uint32_t *values)
{
    return ((values[0] << 12) & 0xF000) + ((values[1] << 4) & 0xF0) + 0x910000;
}
uint32_t bin_sra(uint32_t *values) // sra ar, at: by SAR, the sign kept
{
    return ((values[0] << 12) & 0xF000) + ((values[1] << 4) & 0xF0) + 0xB10000;
}
uint32_t bin_or(uint32_t *values)
{
    return ((values[0] << 12) & 0xF000) + ((values[1] << 8) & 0xF00) + ((values[2] << 4) & 0xF0) + 0x200000;
}
uint32_t bin_mov(uint32_t *values)
{
    return ((values[0] << 12) & 0xF000) + ((values[1] << 8) & 0xF00) + ((values[1] << 4) & 0xF0) + 0x200000;
}
uint32_t bin_abs(uint32_t *values)
{
    return ((values[0] << 12) & 0xF000) + ((values[1] << 4) & 0xF0) + 0x600100;
}

uint32_t bin_neg(uint32_t *values)
{
    return ((values[0] << 12) & 0xF000) + ((values[1] << 4) & 0xF0) + 0x600000;
}

uint32_t bin_l32i(uint32_t *values)
{
    return 0x2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x2000 + ((((values[2] / 4) << 16) & 0xFF0000));
}

uint32_t bin_l8ui(uint32_t *values)
{
    return 0x2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + ((((values[2]) << 16) & 0xFF0000));
}

uint32_t bin_s8i(uint32_t *values)
{
    return 0x2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x4000 + ((((values[2]) << 16) & 0xFF0000));
}

uint32_t bin_l16si(uint32_t *values)
{
    return 0x2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x9000 + ((((values[2] / 2) << 16) & 0xFF0000));
}

uint32_t bin_l16ui(uint32_t *values)
{
    return 0x2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x1000 + ((((values[2] / 2) << 16) & 0xFF0000));
}

uint32_t bin_s16i(uint32_t *values)
{
    return 0x2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x5000 + ((((values[2] / 2) << 16) & 0xFF0000));
}

uint32_t bin_l32i_n(uint32_t *values)
{
    return 0x8 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + ((((values[2] / 4) << 12) & 0xF000));
}

uint32_t bin_add(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0x800000;
}
uint32_t bin_salt(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0x720000;
}

uint32_t bin_quou(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xC20000;
}
uint32_t bin_quos(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xD20000;
}

uint32_t bin_sub(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xc00000;
}

uint32_t bin_mull(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0x820000;
}

// "ar,as,at" -- ar = (as << {1,2,3}) + at (addx*) / ar = (as << {1,2,3}) - at
// (subx*). Same RRR shape and field layout as add/sub (op1=0, r/s/t in the
// same nibbles), just op2=0x9/0xA/0xB (addx2/4/8) and 0xD/0xE/0xF
// (subx2/4/8) instead of add's 0x8/sub's 0xC -- confirmed against real
// assembled output from both xtensa-esp32-elf-gcc (LX6/ESP32) and
// xtensa-esp32s3-elf-gcc (LX7/ESP32-S2/S3): byte-identical encoding on
// both, so one encoder covers every ESP32-family target this project
// supports. Xtensa doesn't have a single-cycle general multiplier
// mandated on every core config, but these *are* single-cycle ALU
// instructions wherever the base ISA is present -- useful for the small
// constant multiplies (2/3/4/5/8/9x, e.g. `n*4` as `addx4 aY,aY,aY`,
// `n*3` as `addx2 aY,aY,aN`-into-add, etc.) codegen currently always
// routes through a full movi+mull instead.
uint32_t bin_addx2(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0x900000;
}
uint32_t bin_addx4(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xA00000;
}
uint32_t bin_addx8(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xB00000;
}
uint32_t bin_subx2(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xD00000;
}
uint32_t bin_subx4(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xE00000;
}
uint32_t bin_subx8(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000)) + 0xF00000;
}

uint32_t bin_add_n(uint32_t *values)
{
    return 10 + (((values[2] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + (((values[0] << 12) & 0xF000));
}
const operandeType op_addi[3] = {operandeType::registers, operandeType::registers, operandeType::lm128_127};
uint32_t bin_addi(uint32_t *values)
{
    return 2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0xc000 + (((values[2] << 16) & 0xFF0000));
}
const operandeType op_addi_n[3] = {operandeType::registers, operandeType::registers, operandeType::lm1_15};
uint32_t bin_addi_n(uint32_t *values)
{
    int v = values[2];
    if (values[2] == (uint32_t)-1)
        v = 0;
    return 0xb + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + ((v << 4) & 0xF0);
}

uint32_t bin_s32i(uint32_t *values)
{
    return 0x2 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x6000 + ((((values[2] / 4) << 16) & 0xFF0000));
}

uint32_t bin_s32i_n(uint32_t *values)
{
    return 0x9 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + ((((values[2] / 4) << 12) & 0xF000));
}

const operandeType op_bnez[2] = {operandeType::registers, operandeType::label};
uint32_t bin_bnez(uint32_t *values)
{
    return 0x56 + (((values[0] << 8) & 0xF00));
}
uint32_t bin_beqz(uint32_t *values)
{
    return 0x16 + (((values[0] << 8) & 0xF00));
}
// Same BRI12 form as beqz/bnez (m field 2 and 3), checked against
// xtensa-esp32-elf-as.
uint32_t bin_bltz(uint32_t *values)
{
    return 0x96 + (((values[0] << 8) & 0xF00));
}
uint32_t bin_bgez(uint32_t *values)
{
    return 0xd6 + (((values[0] << 8) & 0xF00));
}
uint32_t jump_bnez(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    uint32_t dif = destination_address - current_address - 4;
    return value + ((dif << 12) & 0xFFF000);
}
// The zero-overhead loops (BRI8, op0 6, m 1, n 3, r 8/9/10 for loop,
// loopnez, loopgtz), checked against xtensa-esp32-elf-as: `loop a2,L`
// runs the instructions from the next one up to L, a2 times. The offset
// is unsigned: LEND = pc + 4 + imm8.
uint32_t bin_loop(uint32_t *values)
{
    return 0x8076 + (((values[0] << 8) & 0xF00));
}
uint32_t bin_loopnez(uint32_t *values)
{
    return 0x9076 + (((values[0] << 8) & 0xF00));
}
uint32_t bin_loopgtz(uint32_t *values)
{
    return 0xA076 + (((values[0] << 8) & 0xF00));
}
uint32_t jump_loop(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    uint32_t dif = destination_address - current_address - 4;
    return value + ((dif << 16) & 0xFF0000);
}
const operandeType op_blti[3] = {operandeType::registers, operandeType::l0_15, operandeType::label};
uint32_t bin_blti(uint32_t *values)
{
    return 0xA6 + (((values[1] << 12) & 0xF000)) + (((values[0] << 8) & 0xF00));
}
uint32_t bin_bgei(uint32_t *values)
{
    return 0xE6 + (((values[1] << 12) & 0xF000)) + (((values[0] << 8) & 0xF00));
}
// unsigned: the same constants from index 2 up (0 and 1 are 32768, 65536)
uint32_t bin_bltui(uint32_t *values)
{
    return 0xB6 + (((values[1] << 12) & 0xF000)) + (((values[0] << 8) & 0xF00));
}
uint32_t bin_bgeui(uint32_t *values)
{
    return 0xF6 + (((values[1] << 12) & 0xF000)) + (((values[0] << 8) & 0xF00));
}
uint32_t bin_bnei(uint32_t *values)
{
    return 0x66 + (((values[1] << 12) & 0xF000)) + (((values[0] << 8) & 0xF00));
}
uint32_t bin_beqi(uint32_t *values)
{
    return 0x26 + (((values[1] << 12) & 0xF000)) + (((values[0] << 8) & 0xF00));
}
const operandeType op_blt[3] = {operandeType::registers, operandeType::registers, operandeType::label};
uint32_t bin_blt(uint32_t *values)
{
    return 0x7 + (((values[1] << 4) & 0xF0)) + (((values[0] << 8) & 0xF00)) + 0x2000;
}
uint32_t bin_bltu(uint32_t *values)
{
    return 0x7 + (((values[1] << 4) & 0xF0)) + (((values[0] << 8) & 0xF00)) + 0x3000;
}
uint32_t jump_blt(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    uint32_t dif = destination_address - current_address - 4;
    return value + ((dif << 16) & 0xFF0000);
}

const operandeType op_bge[3] = {operandeType::registers, operandeType::registers, operandeType::label};
uint32_t bin_bge(uint32_t *values)
{
    return 0x7 + (((values[1] << 4) & 0xF0)) + (((values[0] << 8) & 0xF00)) + 0xa000;
}
uint32_t bin_bgeu(uint32_t *values)
{
    return 0x7 + (((values[1] << 4) & 0xF0)) + (((values[0] << 8) & 0xF00)) + 0xb000;
}
uint32_t jump_bge(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    uint32_t dif = destination_address - current_address - 4;
    return value + ((dif << 16) & 0xFF0000);
}

const operandeType *const op_bne = op_bge;
uint32_t bin_bne(uint32_t *values)
{
    return 0x7 + (((values[1] << 4) & 0xF0)) + (((values[0] << 8) & 0xF00)) + 0x9000;
}
uint32_t jump_bne(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    uint32_t dif = destination_address - current_address - 4;
    return value + ((dif << 16) & 0xFF0000);
}

const operandeType *const op_beq = op_bge;
uint32_t bin_beq(uint32_t *values)
{
    return 0x7 + (((values[1] << 4) & 0xF0)) + (((values[0] << 8) & 0xF00)) + 0x1000;
}
uint32_t jump_beq(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    uint32_t dif = destination_address - current_address - 4;
    return value + ((dif << 16) & 0xFF0000);
}
const operandeType op_j[1] = {operandeType::label};
uint32_t bin_j(uint32_t *values)
{
    return 0x6;
}
uint32_t jump_j(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    uint32_t dif = destination_address - current_address - 4;
    return value + ((dif << 6) & 0xFFFFC0);
}

const operandeType op_slli[3] = {operandeType::registers, operandeType::registers, operandeType::l1_31};
uint32_t bin_slli(uint32_t *values)
{
    return ((((32 - values[2]) << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) +
           (((values[0]) << 12) & 0x0F000) + 0x10000 + ((((32 - values[2]) << 16) & 0x100000));
}

// Shifts by a constant, the funnel shift, xor and the high half of a
// signed product -- used by ffloat arithmetic (visitnode.cpp). Encodings
// checked against xtensa-esp32-elf-as.
const operandeType op_srai[3] = {operandeType::registers, operandeType::registers, operandeType::l0_31};
uint32_t bin_srai(uint32_t *values) // srai ar, at, sa
{
    return 0x210000 + ((values[2] & 0x10) << 16) + ((values[0] << 12) & 0xF000) + ((values[2] << 8) & 0xF00) +
           ((values[1] << 4) & 0xF0);
}
const operandeType op_srli[3] = {operandeType::registers, operandeType::registers, operandeType::l0_15};
uint32_t bin_srli(uint32_t *values) // srli ar, at, sa
{
    return 0x410000 + ((values[0] << 12) & 0xF000) + ((values[2] << 8) & 0xF00) + ((values[1] << 4) & 0xF0);
}
const operandeType op_ssai[1] = {operandeType::l0_31};
uint32_t bin_ssai(uint32_t *values) // ssai sa
{
    return 0x404000 + ((values[0] << 8) & 0xF00) + ((values[0] & 0x10) << 0);
}
uint32_t bin_src(uint32_t *values) // src ar, as, at
{
    return 0x810000 + ((values[0] << 12) & 0xF000) + ((values[1] << 8) & 0xF00) + ((values[2] << 4) & 0xF0);
}
uint32_t bin_xor(uint32_t *values)
{
    return 0x300000 + ((values[0] << 12) & 0xF000) + ((values[1] << 8) & 0xF00) + ((values[2] << 4) & 0xF0);
}
// Min/max, count of leading zeros, clamp, sign extension and 16-bit
// multiplies (for __ASM__ functions; the compiler doesn't emit them). RRR
// format: op2 op1 r s t op0. Checked byte for byte against GNU as.
static uint32_t rrr(uint32_t op2, uint32_t op1, uint32_t r, uint32_t s, uint32_t t)
{
    return (op2 << 20) + (op1 << 16) + ((r & 0xF) << 12) + ((s & 0xF) << 8) + ((t & 0xF) << 4);
}
// ar, as, at
uint32_t bin_min(uint32_t *v) { return rrr(4, 3, v[0], v[1], v[2]); }
uint32_t bin_max(uint32_t *v) { return rrr(5, 3, v[0], v[1], v[2]); }
uint32_t bin_minu(uint32_t *v) { return rrr(6, 3, v[0], v[1], v[2]); }
uint32_t bin_maxu(uint32_t *v) { return rrr(7, 3, v[0], v[1], v[2]); }
uint32_t bin_mul16u(uint32_t *v) { return rrr(0xC, 1, v[0], v[1], v[2]); }
uint32_t bin_mul16s(uint32_t *v) { return rrr(0xD, 1, v[0], v[1], v[2]); }
// ar, as: the result goes in t, the operand in s
uint32_t bin_nsau(uint32_t *v) { return rrr(4, 0, 0xF, v[1], v[0]); }
uint32_t bin_nsa(uint32_t *v) { return rrr(4, 0, 0xE, v[1], v[0]); }
// ar, as, imm (7..22, encoded as imm - 7)
uint32_t bin_clamps(uint32_t *v) { return rrr(3, 3, v[0], v[1], v[2] - 7); }
uint32_t bin_sext(uint32_t *v) { return rrr(2, 3, v[0], v[1], v[2] - 7); }
// barriers, no operand: memw (memory writes done before what follows,
// e.g. GPIO writes), extw, isync (nop is further down)
uint32_t bin_memw(uint32_t *v) { return 0x0020c0; }
uint32_t bin_extw(uint32_t *v) { return 0x0020d0; }
uint32_t bin_isync(uint32_t *v) { return 0x002000; }
const operandeType op_rr_imm7_22[3] = {operandeType::registers, operandeType::registers, operandeType::l7_22};

uint32_t bin_mulsh(uint32_t *values)
{
    return 0xb20000 + ((values[0] << 12) & 0xF000) + ((values[1] << 8) & 0xF00) + ((values[2] << 4) & 0xF0);
}

const operandeType op_movi[2] = {operandeType::registers, operandeType::lm2048_2047};
uint32_t bin_movi(uint32_t *values)
{
    return 2 + (((values[0] << 4) & 0xF0)) + ((values[1]) & 0xF00) + (0xa << 12) + ((values[1] << 16) & 0xFF0000);
}
const operandeType op_movi_n[2] = {operandeType::registers, operandeType::lm32_95};
uint32_t bin_movi_n(uint32_t *values)
{
    return 0xc + (((values[0] << 8) & 0xF00)) + ((values[1] << 12) & 0xF000) + ((values[1]) & 0x70);
}

const operandeType *const op_and = op_add;
uint32_t bin_and(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + ((values[1] << 8) & 0xF00) + ((values[0] << 12) & 0x0F000) + 0x100000;
}

const operandeType *const op_remu = op_add;
uint32_t bin_remu(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + ((values[1] << 8) & 0xF00) + ((values[0] << 12) & 0x0F000) + 0xe20000;
}
// REMS: same RRR format, op2 = 0xF (QUOU 0xC, QUOS 0xD, REMU 0xE).
uint32_t bin_rems(uint32_t *values)
{
    return (((values[2] << 4) & 0xF0)) + ((values[1] << 8) & 0xF00) + ((values[0] << 12) & 0x0F000) + 0xf20000;
}

const operandeType op_entry[2] = {operandeType::registers, operandeType::l0_32760};
uint32_t bin_entry(uint32_t *values)
{
    return 0x36 + (((values[0] << 8) & 0xF00)) + (((values[1] / 8) << 12) & 0xFF000);
}
const operandeType op_word[1] = {operandeType::l0_FFFFFFFF};
uint32_t bin_word(uint32_t *values) { return values[0]; }

// extui ar, at, shift, width: the width field holds width - 1, so 1..16.
const operandeType op_extui[4] = {operandeType::registers, operandeType::registers, operandeType::l0_31, operandeType::l1_16};
uint32_t bin_extui(uint32_t *values)
{
    return (values[1] << 4) + (values[0] << 12) + (2 << 17) +
           ((values[3] - 1) << 20) + ((values[2] & 0xF) << 8) + ((values[2] & 0x10) << 12);
}
uint32_t bin_nop_n(uint32_t *values) { return 0xf03d; }
uint32_t bin_nop(uint32_t *values) { return 0x0020f0; }
const operandeType op_l32r[2] = {operandeType::registers, operandeType::label};
uint32_t bin_l32r(uint32_t *values) { return 1 + ((values[0] << 4) & 0xF0); }

/******float********/

uint32_t bin_lsi(uint32_t *values)
{
    return 0x3 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x0000 + ((((values[2] / 4) << 16) & 0xFF0000));
}

uint32_t bin_ssi(uint32_t *values)
{
    return 0x3 + (((values[0] << 4) & 0xF0)) + (((values[1] << 8) & 0xF00)) + 0x4000 + ((((values[2] / 4) << 16) & 0xFF0000));
}

uint32_t bin_rfr(uint32_t *values)
{
    return 0x0 + 0x40 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0xa0000 + 0xf00000;
}

uint32_t bin_wfr(uint32_t *values)
{
    return 0x0 + 0x50 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0xa0000 + 0xf00000;
}

uint32_t bin_adds(uint32_t *values)
{
    return 0x0 + 0xA0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}
uint32_t bin_subs(uint32_t *values)
{
    return 0x0 + 0x1A0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}
const operandeType op_floats[3] = {operandeType::floatregisters, operandeType::registers, operandeType::l0_15};
uint32_t bin_floats(uint32_t *values)
{
    return 0x0 + 0xCA0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}

const operandeType op_floors[3] = {operandeType::registers, operandeType::floatregisters, operandeType::l0_15};
uint32_t bin_floors(uint32_t *values)
{
    return 0x0 + 0xAA0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}
uint32_t bin_rounds(uint32_t *values)
{
    return 0x0 + 0x8A0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}
const operandeType *const op_truncs = op_floors;
uint32_t bin_truncs(uint32_t *values)
{
    return 0x0 + 0x9A0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}

uint32_t bin_muls(uint32_t *values)
{
    return 0x0 + 0x2A0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}
const operandeType op_div0s[2] = {operandeType::floatregisters, operandeType::floatregisters};
uint32_t bin_div0s(uint32_t *values)
{
    return (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0x70 + 0xfa0000;
}
const operandeType op_adds[3] = {operandeType::floatregisters, operandeType::floatregisters, operandeType::floatregisters};
const operandeType *const op_divns = op_adds;
uint32_t bin_divns(uint32_t *values)
{
    return 0x0 + 0x7A0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}

const operandeType *const op_maddns = op_adds;
uint32_t bin_maddns(uint32_t *values)
{
    return 0x0 + 0x6A0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + (((values[2] << 4) & 0xF0));
}

uint32_t bin_nexp01s(uint32_t *values)
{
    return (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0xB0 + 0xfa0000;
}
const operandeType op_nexp01s[2] = {operandeType::floatregisters, operandeType::floatregisters};

uint32_t bin_negs(uint32_t *values)
{
    return (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0x60 + 0xfa0000;
}
const operandeType *const op_negs = op_nexp01s;

const operandeType *const op_addexpms = op_nexp01s;
uint32_t bin_addexpms(uint32_t *values)
{
    return (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0xF0 + 0xfa0000;
}
const operandeType *const op_addexps = op_nexp01s;
uint32_t bin_addexps(uint32_t *values)
{
    return (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0xE0 + 0xfa0000;
}
const operandeType *const op_mkdadjs = op_nexp01s;
uint32_t bin_mkdadjs(uint32_t *values)
{
    return (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00)) + 0xD0 + 0xfa0000;
}
const operandeType op_consts[2] = {operandeType::floatregisters, operandeType::l0_15};
uint32_t bin_consts(uint32_t *values)
{
    return 0x30 + 0xFA0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00));
}

const operandeType *const op_movs = op_nexp01s;
uint32_t bin_movs(uint32_t *values)
{
    return 0x00 + 0xFA0000 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00));
}
uint32_t bin_abss(uint32_t *values)
{
    return 0xFA0010 + (((values[0] << 12) & 0xF000)) + (((values[1] << 8) & 0xF00));
}

const operandeType op_floatco[3] = {operandeType::boolregisters, operandeType::floatregisters, operandeType::floatregisters};
uint32_t bin_olts(uint32_t *values)
{
    return 0x00 + (((values[2] << 4) & 0x00F0)) + (((values[1] << 8) & 0x00F00)) + (((values[0] << 12) & 0x00F000)) + 0x4B0000;
}
uint32_t bin_oles(uint32_t *values)
{
    return 0x00 + (((values[2] << 4) & 0x00F0)) + (((values[1] << 8) & 0x00F00)) + (((values[0] << 12) & 0x00F000)) + 0x6B0000;
}
uint32_t bin_oeqs(uint32_t *values)
{
    return 0x00 + (((values[2] << 4) & 0x00F0)) + (((values[1] << 8) & 0x00F00)) + (((values[0] << 12) & 0x00F000)) + 0x2B0000;
}
const operandeType op_jumpfloat[2] = {operandeType::boolregisters, operandeType::label};
uint32_t bin_bt(uint32_t *values)
{
    return 0x1076 + (((values[0] << 8) & 0x00F00));
}
uint32_t bin_bf(uint32_t *values)
{
    return 0x0076 + (((values[0] << 8) & 0x00F00));
}

const operandeType op_call8[1] = {operandeType::label};
uint32_t bin_call8(uint32_t *values) { return 0x25; }
uint32_t bin_call12(uint32_t *values) { return 0x35; }
uint32_t jump_call8(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    if ((((destination_address) / 4) * 4) != destination_address)
    {
        printf("impossible de calculer le jump\n");
        return 0;
    }
    uint32_t dif = ((destination_address - (current_address & 0xFFFFFFFC)) - 4) & 0xFFFFFFC;
    return value + ((dif << 4) & 0xFFFFC0);
}

uint32_t jump_l32r(uint32_t value, uint32_t current_address, uint32_t destination_address)
{
    if ((((destination_address) / 4) * 4) != destination_address)
    {
        printf("impossible de calculer le jump\n");
        return 0;
    }
    uint32_t dif = ((destination_address - current_address) / 4) & 0xFFFFFFFF;
    uint32_t recalculate = (((current_address & 0xFFFFFFFF) + dif * 4) + 3) & 0xFFFFFFFc;
    if (recalculate != (destination_address & 0xFFFFFFFF))
    {
        recalculate = ((current_address & 0xFFFFFFFF) + 3 + 4) & 0xFFFFFFFc;
        if (recalculate == (destination_address & 0xFFFFFFFF))
            dif++;
        else
            printf("not it\n");
    }
    return value + ((dif << 8) & 0xFFFF00);
}

const operandeType op_callx8[1] = {operandeType::registers};
uint32_t bin_callx8(uint32_t *values)
{
    return 0xe0 + ((values[0] << 8) & 0xF00);
}

uint32_t bin_retw_n(uint32_t *values) { return 0xf01d; }

const operandeType op_global[1] = {operandeType::label};
operandeType op_callExt[2] = {operandeType::registers, operandeType::label};
operandeType op_movExt[2] = {operandeType::registers, operandeType::label};
uint32_t bin_movExt(uint32_t *values) { return values[0]; }

#endif
