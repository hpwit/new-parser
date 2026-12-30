#!/usr/bin/env python3
"""Writes src/asm_pie_riscv.h: how the RISC-V chips' vector instructions
(esp.*: ESP32-S31, ESP32-P4) that stand for the ESP32-S3's (ee.*) are encoded.

  ./gen_pie_riscv.py PATH/TO/riscv32-esp-elf-as > ../../src/asm_pie_riscv.h

Each operand bit's place is found by assembling the instruction with that
bit alone set; every encoding is then checked against the assembler with
random operands.
"""
import os, random, re, subprocess, sys, tempfile

AS = sys.argv[1]
OBJCOPY = AS[:-2] + "objcopy"
ARCH = "-march=rv32imafcb_zicsr_xespv"
# the S3's name, this one's, the operands: q a register, a an address, i<step>
OPS = """
ee.vld.128.ip esp.vld.128.ip q a i16
ee.vst.128.ip esp.vst.128.ip q a i16
ee.ld.128.usar.ip esp.ld.128.usar.ip q a i16
ee.vldbc.16.ip esp.vldbc.16.ip q a i2
ee.vldbc.8.ip esp.vldbc.8.ip q a i1
ee.vldbc.32.ip esp.vldbc.32.ip q a i4
ee.vst.l.64.ip esp.vst.l.64.ip q a i8
ee.vst.h.64.ip esp.vst.h.64.ip q a i8
ee.vld.l.64.ip esp.vld.l.64.ip q a i8
ee.vld.h.64.ip esp.vld.h.64.ip q a i8
ee.zero.q esp.zero.q q
ee.vadds.s8 esp.vadd.s8 q q q
ee.vadds.s16 esp.vadd.s16 q q q
ee.vadds.s32 esp.vadd.s32 q q q
ee.vsubs.s8 esp.vsub.s8 q q q
ee.vsubs.s16 esp.vsub.s16 q q q
ee.vsubs.s32 esp.vsub.s32 q q q
ee.vmul.s8 esp.vmul.s8 q q q
ee.vmul.s16 esp.vmul.s16 q q q
ee.vmul.u8 esp.vmul.u8 q q q
ee.vmul.u16 esp.vmul.u16 q q q
ee.vmax.s8 esp.vmax.s8 q q q
ee.vmax.s16 esp.vmax.s16 q q q
ee.vmax.s32 esp.vmax.s32 q q q
ee.vmin.s8 esp.vmin.s8 q q q
ee.vmin.s16 esp.vmin.s16 q q q
ee.vmin.s32 esp.vmin.s32 q q q
ee.vcmp.eq.s8 esp.vcmp.eq.s8 q q q
ee.vcmp.eq.s16 esp.vcmp.eq.s16 q q q
ee.vcmp.eq.s32 esp.vcmp.eq.s32 q q q
ee.vcmp.lt.s8 esp.vcmp.lt.s8 q q q
ee.vcmp.lt.s16 esp.vcmp.lt.s16 q q q
ee.vcmp.lt.s32 esp.vcmp.lt.s32 q q q
ee.vcmp.gt.s8 esp.vcmp.gt.s8 q q q
ee.vcmp.gt.s16 esp.vcmp.gt.s16 q q q
ee.vcmp.gt.s32 esp.vcmp.gt.s32 q q q
ee.andq esp.andq q q q
ee.orq esp.orq q q q
ee.xorq esp.xorq q q q
ee.notq esp.notq q q
ee.src.q esp.src.q q q q
ee.src.q.qup esp.src.q.qup q q q
ee.vzip.8 esp.vzip.8 q q
ee.vzip.16 esp.vzip.16 q q
ee.vzip.32 esp.vzip.32 q q
ee.vunzip.8 esp.vunzip.8 q q
ee.vunzip.16 esp.vunzip.16 q q
ee.vunzip.32 esp.vunzip.32 q q
ee.cmul.s16 esp.cmul.s16 q q q n2
"""
MOVE_SAR = "esp.movx.w.sar"
GOOD = [r for r in range(32) if r & 8]  # x8 to x15, x24 to x31


def assemble(lines):
    with tempfile.TemporaryDirectory() as d:
        s, o, b = (os.path.join(d, n) for n in ("t.s", "t.o", "t.bin"))
        open(s, "w").write(".option norvc\n" + "\n".join(lines) + "\n")
        r = subprocess.run([AS, ARCH, "-o", o, s], capture_output=True, text=True)
        if r.returncode:
            raise ValueError(r.stderr.splitlines()[-1])
        subprocess.run([OBJCOPY, "-O", "binary", "-j", ".text", o, b], check=True)
        data = open(b, "rb").read()
        assert len(data) == 4 * len(lines), (len(data), len(lines))
        return [int.from_bytes(data[k:k + 4], "little") for k in range(0, len(data), 4)]


# The products keep their low bits when they are too large, as the S3's do:
# without "trunc" this chip stops them at the largest value.
WRAPS = re.compile(r"esp\.(vmul|cmul)\.")


def text(name, kinds, values):
    out = []
    for k, v in zip(kinds, values):
        out.append("q%d" % v if k == "q" else "x%d" % v if k == "a" else "%d" % (v * int(k[1:]) if k[0] == "i" else v))
    return name + " " + ",".join(out) + (",trunc" if WRAPS.match(name) else "")


def immediate_bits(name, kinds, at):
    """how many bits a signed immediate has"""
    n = 0
    for bits in range(1, 13):
        v = [0 if k != "a" else 8 for k in kinds]
        v[at] = -(1 << (bits - 1))
        try:
            assemble([text(name, kinds, v)])
            n = bits
        except ValueError:
            break
    return n


rows, fields, checked = [], [], 0
random.seed(31)
for line in OPS.split("\n"):
    if not line:
        continue
    s3, name, *kinds = line.split()
    zero = [8 if k == "a" else 0 for k in kinds]
    base = assemble([text(name, kinds, zero)])[0]
    first, mine = len(fields), []
    for at, k in enumerate(kinds):
        if k == "q":
            steps, kind, bits = [1, 2, 4], "Q", 3
        elif k == "a":
            steps, kind, bits = [9 ^ 8, 10 ^ 8, 12 ^ 8, 24 ^ 8], "A", 4
        elif k[0] == "n":
            bits = int(k[1:])
            steps, kind = [1 << b for b in range(bits)], "N"
        else:
            bits = immediate_bits(name, kinds, at)
            steps, kind = [1 << b for b in range(bits)], "I"
        places = []
        for b, step in enumerate(steps):
            v = list(zero)
            v[at] = zero[at] ^ step
            if kind == "I" and b == bits - 1:
                v[at] = -step
            code = assemble([text(name, kinds, v)])[0] ^ base
            assert bin(code).count("1") == 1, (name, at, b, hex(code))
            places.append(code.bit_length() - 1)
        mine.append((kind, bits, int(k[1:]) if k[0] == "i" else 1, places))
    fields += mine
    rows.append((s3, base, len(kinds), first, name))
    # random operands, encoded this way and by the assembler
    lines, want = [], []
    for _ in range(40):
        v = []
        for (kind, bits, step, places) in mine:
            v.append(random.randrange(8) if kind == "Q" else random.choice(GOOD) if kind == "A"
                     else random.randrange(1 << bits) if kind == "N" else random.randrange(-(1 << (bits - 1)), 1 << (bits - 1)))
        code = base
        for (kind, bits, step, places), x in zip(mine, v):
            raw = (x & 7) | (x >> 4 & 1) << 3 if kind == "A" else x
            for b in range(bits):
                code |= (raw >> b & 1) << places[b]
        try:
            got = assemble([text(name, kinds, v)])[0]
        except ValueError:
            continue  # (the same register twice where it may not be)
        assert got == code, (text(name, kinds, v), hex(got), hex(code))
        checked += 1
sar = assemble([MOVE_SAR + " x28"])[0]

print("""// asm_pie_riscv.h: the vector instructions of the RISC-V chips (esp.*, ESP32-S31
// and ESP32-P4) that do what the ESP32-S3's (ee.*) do, by the S3's names, which
// the compiler writes. Written by tools/pie/gen_pie_riscv.py from Espressif's
// assembler (%d encodings compared); do not change by hand.
#pragma once
#include <stdint.h>

// an operand: 'Q' a vector register, 'A' an address (x8 to x15, x24 to x31),
// 'I' an immediate, signed, a multiple of step, 'N' a small number; where
// each of its bits goes in the instruction
struct RiscvPieField
{
    char kind;
    uint8_t bits, step, at[8];
};
struct RiscvPieOp
{
    const char *name;
    uint32_t base;
    uint8_t count, first; // its operands: riscvPieFields[first]...
};
// esp.movx.w.sar x28 (t3): the vector unit's own shift amount
#define RISCV_PIE_SAR_FROM_T3 0x%08xu
""" % (checked, sar))
print("static const RiscvPieField riscvPieFields[] = {")
for kind, bits, step, places in fields:
    assert bits <= 8
    print("    {'%s', %d, %d, {%s}}," % (kind, bits, step, ", ".join(map(str, places))))
print("};\nstatic const RiscvPieOp riscvPieOps[] = {")
for s3, base, count, first, name in rows:
    print('    {"%s", 0x%08xu, %d, %d}, // %s' % (s3, base, count, first, name))
print("};")
