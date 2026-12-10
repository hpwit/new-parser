// The mnemonics an IRBuffer keeps as numbers (ir_buffer.cpp): every one the
// compiler wrote for the scripts of the repository (test/corpus), with and
// without vector code, and its pseudo-instructions. Sorted as strcmp()
// orders them, for a binary search; a line with any other mnemonic stays
// text. Generated: keep sorted when adding one.
static const char *const irMnemonics[] = {
    "abs", "add", "add.s", "addexp.s", "addexpm.s", "addi", "addx2", "addx4",
    "addx8", "and", "beq", "beqi", "beqz", "bf", "bge", "bgei", "bgeu",
    "bgeui", "bgez", "blt", "blti", "bltu", "bltui", "bltz", "bne", "bnei",
    "bnez", "bt", "call8", "callExt", "clamps", "const.s", "div0.s", "divn.s",
    "ee.andq", "ee.ld.128.usar.ip", "ee.notq", "ee.orq", "ee.src.q",
    "ee.src.q.qup", "ee.vadds.s16", "ee.vcmp.eq.s16", "ee.vcmp.gt.s16",
    "ee.vcmp.lt.s16", "ee.vld.128.ip", "ee.vldbc.16.ip", "ee.vmax.s16",
    "ee.vmin.s16", "ee.vmul.s16", "ee.vst.128.ip", "ee.vst.l.64.ip",
    "ee.vsubs.s16", "ee.vunzip.8", "ee.vzip.8", "ee.xorq", "ee.zero.q",
    "entry", "extui", "fill", "float.s", "j", "l16si", "l16ui", "l32i",
    "l32r", "l8si", "l8ui", "loop", "loopnez", "lsi", "maddn.s", "max", "maxu", "min",
    "minu", "mkdadj.s", "mov", "mov.s", "movExt", "movi", "movr", "mul.s",
    "mul16s", "mul16u", "mull", "mulsh", "neg", "neg.s", "nexp01.s", "nop",
    "nop.n", "nsau", "oeq.s", "ole.s", "olt.s", "or", "pop", "push", "quos",
    "quou", "rems", "remu", "ret", "ret.n", "retw", "retw.n", "rfr", "s16i",
    "s32i", "s8i", "sext", "sll", "slli", "spill", "sra", "srai", "src",
    "srl", "srli", "ssai", "ssi", "ssl", "sub", "sub.s", "trunc.s", "wfr",
    "wsr", "xor",
};
#define IR_MNEMONICS ((int)(sizeof(irMnemonics) / sizeof(irMnemonics[0])))
