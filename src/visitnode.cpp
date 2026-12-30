#include "nodetoken.h"
#include "asm_riscv.h"
#include "vectorize.h"
#include "parser_define.h"
#include "binding.h"
#include "string_constants.h"
static const char *branchSuffix(asmInstruction op, const char *add);
static bool needsNarrowing(varTypeEnum type, NodeToken *value);
static char *narrowLine(varTypeEnum type, int dst, int src);
static bool loopStepFits(NodeToken *store, NodeToken *value);

Stack<int> register_numr = Stack<int>(15);
Stack<int> register_numl = Stack<int>(15);
Stack<varTypeEnum> globalType = Stack<varTypeEnum>(__int__);
int point_regnum = 4;
int for_if_num2 = 999;
int local_var_num = 0;
vect<int> _compare;
bool intest = false;
bool addfloatdivision = false;
// Set for the duration of a for-loop whose parse attached an onlyNode
// marker (parser.cpp) -- exactly one external array/pointer was stored
// into anywhere within it. While true, a7 already holds that array's
// resolved base address (loaded once, before the loop, by _visitforNode
// below), so _visitstoreExtGlocalVariableNode() can skip re-resolving it
// per store and just copy from a7 instead. Ported from v1's identical
// boolextern flag.
bool boolextern = false;

// Hand-assembled Xtensa FP division (there's no single hardware
// instruction for it) -- ported verbatim from upstream ESPLiveScript's
// functionlib.h ("_div"/"_div_size"). Emitted into `content` once, only
// when a script actually uses float division (see TokenSlash below and
// _visitprogramNode's use of addfloatdivision), so scripts that never
// divide floats don't pay for it.
static const char *_div[] = {
    "@___div(d|d):", "entry a1,16",
    "div0.s f3, f2", "nexp01.s f4, f2",
    "const.s f5, 1", "maddn.s f5, f4, f3",
    "mov.s f6, f3", "mov.s f7, f2",
    "nexp01.s f2, f1", "maddn.s f6, f5, f6",
    "const.s f5, 1", "const.s f0, 0",
    "neg.s f8, f2", "maddn.s f5, f4, f6",
    "maddn.s f0, f8, f3", "mkdadj.s f7, f1",
    "maddn.s f6, f5, f6", "maddn.s f8, f4, f0",
    "const.s f3, 1", "maddn.s f3, f4, f6",
    "maddn.s f0, f8, f6", "neg.s f2, f2",
    "maddn.s f6, f3, f6", "maddn.s f2, f4, f0",
    "addexpm.s f0, f7", "addexp.s f6, f7",
    "divn.s f0, f2, f6", "retw.n"};
static const int _div_size = 28;

// ---------------------------------------------------------------------
// safe_mode: bounds-checked writes to arrays of known size.
//
// `safe_mode` anywhere in a script turns the check on for every global or
// external array declared with explicit dimensions (pointers and unsized
// `a[]` declarations have no known bound and stay unchecked). Each such
// array gets two extra header entries
// (declareSafeArray()): its element count and its name. Every indexed
// store into it is then preceded by (emitSafeBoundsCheck()):
//
//     l32r  aS,@_size_<name>      ; element count
//     l32i  aS,aS,0
//     bltu  aI,aS,__test_safe_N   ; unsigned: a negative index fails too
//     l32r  a10,@_name_<name>     ; error path
//     mov   a11,aS
//     mov   a12,aI
//     l32r  a13,@__handle_
//     l32i  a13,a13,0
//     callExt a8,@_safeModeError(char*|num|num|num)
//     retw.n
//   __test_safe_N:
//
// safeModeError() (runtime_functions.cpp) records the error on the
// executable the handle designates and unwinds straight back to the host
// call that entered the script, so nothing after the faulty store runs.
// The `retw.n` only matters when there is nothing to unwind to (see
// that function): it at least keeps the store itself from happening.
//
// For a multi-dimensional array the index checked is the flattened one,
// against the total element count, the same as v1.
// ---------------------------------------------------------------------
static const char *const _safe_error_label = "@_safeModeError(char*|num|num|num)";

// Element count of an array declared with explicit dimensions, 0 for
// anything else (`type *p`, `type a[]`). The parser records the
// dimensions of `type a[d1, d2, ...]` as the declaration's target text,
// "@<n> d1 d2 ..." (see the TokenOpenBracket branch of
// Parser::parseVariableForCreation()); a pointer or an unsized array has
// none. Taken from there rather than from _total_size, which is a
// uint16_t byte count.
static uint32_t declaredElementCount(NodeToken *nd)
{
    if (nd->target == EOF_TEXTARRAY)
        return 0;
    const char *dims = nd->getTargetText();
    if (dims == NULL || dims[0] != '@')
        return 0;
    const char *p = strchr(dims, ' ');
    uint32_t count = 0;
    while (p != NULL)
    {
        while (*p == ' ')
            p++;
        if (*p < '0' || *p > '9')
            break;
        uint32_t d = (uint32_t)strtoul(p, NULL, 10);
        count = (count == 0) ? d : count * d;
        p = strchr(p, ' ');
    }
    return count;
}

extern NodeToken main_context; // parser.cpp: the global declarations

static void declareSafeArray(NodeToken *nd)
{
    uint32_t count = declaredElementCount(nd);
    if (count == 0)
        return;
    // Declared already, from a function using the array before the
    // global's own declaration was visited (see emitSafeBoundsCheck()).
    char *sizeLabel = string_format("@_size_%s:", nd->getText());
    bool done = header.findText(sizeLabel) > -1;
    free(sizeLabel);
    if (done)
        return;
    header.addAfter(string_format("@_size_%s:", nd->getText()));
    header.addAfter(_numToBytes(count));

    const char *name = nd->getText();
    int len = (int)strlen(name);
    char *bytesLine = string_format(".bytes %d", len + 1);
    for (int i = 0; i < len; i++)
        bytesLine = str_concat("%s %02x", bytesLine, (unsigned char)name[i]);
    bytesLine = str_concat("%s 00", bytesLine);
    header.addAfter(string_format("@_name_%s:", name));
    header.addAfter(bytesLine);
}

// `sizeReg` is a register free to use at this point (the one the caller
// is about to load the array's base address into); the index is in
// register_numl.get().
static void emitSafeBoundsCheck(NodeToken *nd, int sizeReg)
{
    // Only an array declared with explicit dimensions has a size entry
    // (declareSafeArray()). A plain pointer or an unsized `a[]` has no
    // known bound and is left unchecked.
    char *sizeLabel = string_format("@_size_%s:", nd->getText());
    bool declared = header.findText(sizeLabel) > -1;
    if (!declared)
    {
        // Functions are compiled as soon as they are parsed, before the
        // global declarations are visited (at the end of the program): a
        // global array used here may have no size entry yet. Its
        // declaration is in main_context, which still exists while the
        // function compiles.
        for (int i = 0; i < main_context.children_size() && !declared; i++)
        {
            NodeToken *decl = main_context.getChildPtr(i);
            if (strcmp(decl->getText(), nd->getText()) == 0 && declaredElementCount(decl) > 0)
            {
                declareSafeArray(decl);
                declared = true;
            }
        }
    }
    free(sizeLabel);
    if (!declared)
        return;

    char *slotLabel = string_format("%s:", _safe_error_label);
    if (header.findText(slotLabel) < 0)
    {
        header.addAfter(slotLabel);
        header.addAfter(".bytes 4");
    }
    else
        free(slotLabel);

    int indexReg = register_numl.get();
    bufferText->addAfter(string_format("l32r a%d,@_size_%s", sizeReg, nd->getText()));
    bufferText->addAfter(string_format(l32i, sizeReg, sizeReg, 0));
    bufferText->addAfter(string_format("bltu a%d,a%d,__test_safe_%d", indexReg, sizeReg, for_if_num2));
    bufferText->addAfter(string_format("l32r a10,@_name_%s", nd->getText()));
    bufferText->addAfter(string_format(mov, 11, sizeReg));
    bufferText->addAfter(string_format(mov, 12, indexReg));
    // _handle_ is declared for every script (with or without the
    // prelude), first in the data region; fillHandleWord() fills it.
    bufferText->addAfter("l32r a13,@__handle_");
    bufferText->addAfter(string_format(l32i, 13, 13, 0));
    bufferText->addAfter(string_format("callExt a8,%s", _safe_error_label));
    bufferText->addAfter("retw.n");
    bufferText->addAfter(string_format("__test_safe_%d:", for_if_num2));
    for_if_num2++;
}

Text content, header, footer, *bufferText;
// __ASM__ functions, kept out of the optimizer: its passes read the code's
// text and know neither the q registers of the S3's ee.* instructions nor
// that ee.vld.128.ip q0,a2,16 advances a2. Appended after the last pass
// (appendAsmFunctions()).
Text asmFunctions;
void _visittypeNode(NodeToken *nd) {}
// ---------------------------------------------------------------------
// ffloat: 32-bit fixed point with FFLOAT_FRAC_BITS (16) fraction bits,
// written like a float. An expression evaluated as ffloat (its context
// type, as for every type here: an ffloat variable assigned to, an ffloat
// argument or return value, a comparison or argument involving one) is
// computed with integer instructions:
//   - literals and constant subexpressions are converted at compile time
//     (`2.3/4 + 2` is one constant, 2.575 * 65536);
//   - + - % and comparisons are the integer instructions themselves;
//   - * is the 64-bit product shifted right by 16 (mulsh/mull, then a
//     funnel shift: ssai 16, src);
//   - / calls ___ffdiv below, which divides without a 64-bit dividend;
//     by an integer (literal, int variable...) it is a quos, with a check
//     for 0 unless the divisor is a nonzero literal;
//   - conversions (translateType): int <-> ffloat are shifts (to int
//     truncates toward zero, as from float), float <-> ffloat use
//     trunc.s/float.s with their scale.
// ---------------------------------------------------------------------
bool addffloatdivision = false;
// The powers x ^ n with n computed by the script: the routines below.
bool addintpower = false, addfloatpower = false, addffloatpower = false;

// a2 / a3 as Q16.16, truncated toward zero; division by zero gives the
// largest value of the result's sign. The integer part comes from quou;
// the 16 fraction bits from two more 8-bit quou rounds of the remainder
// when |a3| < 128.0, else from binary long division of it -- no 64-bit
// dividend needed either way.
static const char *_ffdiv[] = {
    "@___ffdiv(num|num):", "entry a1,32",
    "xor a4,a2,a3", "abs a2,a2", "abs a3,a3",
    "bnez a3,___ffdiv_nz",
    "movi a2,-1", "srli a2,a2,1",
    "bgez a4,___ffdiv_ret", "neg a2,a2", "j ___ffdiv_ret",
    "___ffdiv_nz:",
    "quou a5,a2,a3", "remu a6,a2,a3",
    // |b| < 2^23 (128.0): the remainder (< |b|) shifted by 8 still fits,
    // so the 16 fraction bits come from two 8-bit hardware divisions.
    "extui a7,a3,23,9", "bnez a7,___ffdiv_slow",
    "slli a6,a6,8", "quou a7,a6,a3", "remu a6,a6,a3", "slli a5,a5,8", "add a5,a5,a7",
    "slli a6,a6,8", "quou a7,a6,a3", "slli a5,a5,8", "add a5,a5,a7",
    "j ___ffdiv_done",
    "___ffdiv_slow:",
    "movi a7,16",
    "___ffdiv_loop:",
    "slli a5,a5,1",
    "bltz a6,___ffdiv_big",
    "slli a6,a6,1",
    "bltu a6,a3,___ffdiv_next",
    "___ffdiv_sub:",
    "sub a6,a6,a3", "addi a5,a5,1", "j ___ffdiv_next",
    "___ffdiv_big:",
    "slli a6,a6,1", "j ___ffdiv_sub",
    "___ffdiv_next:",
    "addi a7,a7,-1", "bnez a7,___ffdiv_loop",
    "___ffdiv_done:",
    "mov a2,a5",
    "bgez a4,___ffdiv_ret", "neg a2,a2",
    "___ffdiv_ret:",
    "retw.n"};
static const int _ffdiv_size = sizeof(_ffdiv) / sizeof(_ffdiv[0]);

// a2 ^ a3 by squarings, for ints (wrapping around as their
// multiplications do). A negative power is 1 / x ^ -n between ints: 0,
// except for 1 and -1.
static const char *_intpow[] = {
    "@___pow(num|num):", "entry a1,32",
    "mov a4,a2", "movi a2,1",
    "bgez a3,___pow_loop",
    "neg a3,a3", "abs a5,a4", "addi a5,a5,-1", "beqz a5,___pow_loop",
    "movi a2,0", "j ___pow_ret",
    "___pow_loop:",
    "beqz a3,___pow_ret",
    "extui a5,a3,0,1", "beqz a5,___pow_square",
    "mull a2,a2,a4",
    "___pow_square:",
    "mull a4,a4,a4", "srli a3,a3,1", "j ___pow_loop",
    "___pow_ret:",
    "retw.n", NULL};

// The same for a float: its bits in a2, the result's in a2.
static const char *_floatpow[] = {
    "@___powf(num|num):", "entry a1,32",
    "wfr f4,a2", "movi a5,1", "float.s f3,a5,0", "abs a4,a3",
    "___powf_loop:",
    "beqz a4,___powf_done",
    "extui a5,a4,0,1", "beqz a5,___powf_square",
    "mul.s f3,f3,f4",
    "___powf_square:",
    "mul.s f4,f4,f4", "srli a4,a4,1", "j ___powf_loop",
    "___powf_done:",
    "bgez a3,___powf_ret",
    "movi a5,1", "float.s f1,a5,0", "mov.s f2,f3", "call8 @___div(d|d)", "mov.s f3,f0",
    "___powf_ret:",
    "rfr a2,f3", "retw.n", NULL};

// The same for an ffloat.
static const char *_ffpow[] = {
    "@___ffpow(num|num):", "entry a1,32",
    "mov a4,a2", "movi a2,1", "slli a2,a2,16", "abs a5,a3",
    "___ffpow_loop:",
    "beqz a5,___ffpow_done",
    "extui a6,a5,0,1", "beqz a6,___ffpow_square",
    "mulsh a7,a2,a4", "mull a2,a2,a4", "ssai 16", "src a2,a7,a2",
    "___ffpow_square:",
    "mulsh a7,a4,a4", "mull a4,a4,a4", "ssai 16", "src a4,a7,a4",
    "srli a5,a5,1", "j ___ffpow_loop",
    "___ffpow_done:",
    "bgez a3,___ffpow_ret",
    "movi a10,1", "slli a10,a10,16", "mov a11,a2", "call8 @___ffdiv(num|num)", "mov a2,a10",
    "___ffpow_ret:",
    "retw.n", NULL};

static void appendRoutine(Text *text, bool *wanted, const char *const *lines)
{
    if (!*wanted)
        return;
    text->end();
    for (; *lines != NULL; lines++)
        text->addAfter(*lines);
    *wanted = false;
}

// The powers' routines, as appendFfloatDivision().
void appendPowers(Text *text)
{
    appendRoutine(text, &addintpower, _intpow);
    appendRoutine(text, &addfloatpower, _floatpow);
    appendRoutine(text, &addffloatpower, _ffpow);
}

// Appends ___ffdiv to `text` if the script divides ffloats. Called by
// Parser::parse() once the optimizer has run: the routine is hand-written,
// and Pass 4 copy propagation would otherwise rewrite its last lines
// across a branch (`mov a2,a5 / bgez / neg a2,a2` lost the mov).
void appendAsmFunctions(Text *text)
{
    text->end();
    for (int i = 0; i < asmFunctions.size(); i++)
    {
        const char *line = *asmFunctions.getChildAtPos(i);
        if (line != NULL && line[0] != 0)
            text->addAfter(line);
    }
    asmFunctions.clear();
}

void appendFfloatDivision(Text *text)
{
    if (!addffloatdivision)
        return;
    text->end();
    for (int i = 0; i < _ffdiv_size; i++)
        text->addAfter(_ffdiv[i]);
    addffloatdivision = false;
}

static int32_t ffloatOf(double v)
{
    double f = v * (double)(1 << FFLOAT_FRAC_BITS);
    f = f < 0 ? f - 0.5 : f + 0.5;
    if (f >= 2147483647.0)
        return 2147483647;
    if (f <= -2147483648.0)
        return (int32_t)0x80000000;
    return (int32_t)f;
}

char *_numToBytes(uint32_t __num);

// dst = src + value. addi reaches -128..127: the address of a local deep
// in a large frame (a1 + 184) or a member far into a structure used to be
// an addi the assembler refused.
static void emitAddImmediate(int dst, int src, int value)
{
    if (value >= -128 && value <= 127)
    {
        bufferText->addAfter(string_format(addi, dst, src, value));
        return;
    }
    if (dst != src && value >= -2048 && value <= 2047)
    {
        bufferText->addAfter(string_format(movi, dst, value));
        bufferText->addAfter(string_format("add a%d,a%d,a%d", dst, src, dst));
        return;
    }
    bufferText->addAfter(string_format(addi, dst, src, value > 0 ? 127 : -128));
    for (value -= value > 0 ? 127 : -128; value > 127 || value < -128; value -= value > 0 ? 127 : -128)
        bufferText->addAfter(string_format(addi, dst, dst, value > 0 ? 127 : -128));
    bufferText->addAfter(string_format(addi, dst, dst, value));
}

// Loads v into register_numl.get() the way _visitnumberNode() loads an
// integer literal (same side effects on register_numl and the sp stack).
static void emitIntConstant(int32_t v)
{
    int shift = 0;
    while (shift < 31 && v != 0 && ((v >> shift) & 1) == 0)
        shift++;
    if (v >= -2048 && v <= 2047)
    {
        bufferText->addAfter(string_format(movi, register_numl.get(), v));
    }
    else if ((v >> shift) >= -2048 && (v >> shift) <= 2047)
    {
        // m << s with m in movi's range (4.0, 0.5, -1.5...): two
        // instructions and no memory access, instead of l32r + l32i.
        bufferText->addAfter(string_format(movi, register_numl.get(), v >> shift));
        bufferText->addAfter(string_format("slli a%d,a%d,%d", register_numl.get(), register_numl.get(), shift));
    }
    else
    {
        header.addAfter(string_format("@_%s_%d:", "local_var", local_var_num));
        header.addAfter(_numToBytes((uint32_t)v));
        bufferText->addAfter(string_format("l32r a%d,@_%s_%d", 9, "local_var", local_var_num));
        bufferText->addAfter(string_format(l32i, register_numl.get(), 9, 0));
        local_var_num++;
    }
    bufferText->sp.push(bufferText->get());
    register_numl.decrease();
}

// The value of an expression made only of number literals, + - * / and
// unary minus -- folded at compile time in an ffloat context.
static bool constantValue(NodeToken *nd, double &v)
{
    switch (nd->_nodetype)
    {
    case numberNode:
    {
        if (nd->children_size() > 0)
            return false;
        const char *t = nd->getText();
        if (strchr(t, 'x') != NULL || strchr(t, 'X') != NULL)
            v = (double)strtoul(t, NULL, 16);
        else
            v = strtod(t, NULL);
        return true;
    }
    case binOpNode:
    {
        double a, b;
        if (nd->children_size() < 2 || !constantValue(nd->getChildPtr(0), a) || !constantValue(nd->getChildPtr(1), b))
            return false;
        switch (nd->type)
        {
        case TokenAddition:
            v = a + b;
            return true;
        case TokenSubstraction:
            v = a - b;
            return true;
        case TokenStar:
            v = a * b;
            return true;
        case TokenSlash:
            if (b == 0)
                return false;
            v = a / b;
            return true;
        default:
            return false;
        }
    }
    case unitaryOpNode:
    {
        double a;
        if (nd->children_size() != 1 || !constantValue(nd->getChildPtr(0), a))
            return false;
        if (nd->type == TokenSubstraction)
        {
            v = -a;
            return true;
        }
        if (nd->type == TokenAddition)
        {
            v = a;
            return true;
        }
        return false;
    }
    case changeTypeNode:
        if (strlen(nd->getText()) > 0 || nd->children_size() != 1) // a cast
            return false;
        return constantValue(nd->getChildPtr(0), v);
    default:
        return false;
    }
}

static bool isValueNode(NodeToken *nd)
{
    switch (nd->_nodetype)
    {
    case globalVariableNode:
    case localVariableNode:
    case localVariableNodeAsRegister:
    case extGlobalVariableNode:
    case callFunctionNode:
    case extCallFunctionNode:
        return true;
    default:
        return false;
    }
}

// A variable or call of type t somewhere in nd (literals don't count).
static bool containsValueOfType(NodeToken *nd, varTypeEnum t)
{
    // The resolved type: for a struct member, _vartype is the struct's.
    if (isValueNode(nd))
    {
        varType *vt = nd->getVarTypeObj();
        if (vt != NULL && vt->_varType == t)
            return true;
    }
    // Unsigned: not a value's indexes nor a call's arguments (`w[k] >> 2` is
    // not unsigned because k is); a cast has the type written, and a shift
    // its left operand's. (For the fixed point, an index keeps the
    // computation in ffloat, as it always has.)
    if (t == __uint32_t__)
    {
        if (isValueNode(nd))
            return false;
        if (nd->_nodetype == changeTypeNode && strlen(nd->getText()) > 0 && nd->type == TokenKeywordVarType)
            return nd->getVarType() == t;
    }
    // An ffloat under a cast is one no longer: `printfln("%f", (float)(x))`
    // and `printfln("%d", (int)(x))` turned the value cast back into an
    // ffloat, and printed its bits.
    if (t == __ffloat__ && nd->_nodetype == changeTypeNode && strlen(nd->getText()) > 0 &&
        nd->type == TokenKeywordVarType)
        return nd->getVarType() == t;
    bool shift = t == __uint32_t__ && nd->_nodetype == binOpNode && (nd->type == TokenShiftLeft || nd->type == TokenShiftRight);
    for (int i = 0; i < (shift ? 1 : nd->children_size()); i++)
        if (containsValueOfType(nd->getChildPtr(i), t))
            return true;
    return false;
}

// Whether the expression under nd holds an ffloat value and no float one
// (a float variable or call keeps it float, as before; a float literal
// does not).
static bool isFfloatExpression(NodeToken *nd)
{
    return containsValueOfType(nd, __ffloat__) && !containsValueOfType(nd, __float__);
}

// An operand of * or / in an ffloat expression that is a plain integer --
// an integer literal, an int variable/array element/call, or minus one of
// those -- is used as it is: a * n is just mull, and a / n just quos, both
// bit for bit what the fixed-point forms give (a * (n << 16) >> 16,
// (a << 16) / (n << 16)). Unless n is a nonzero literal, a / n checks for
// 0 first, where quos would trap: it saturates as ___ffdiv does.
static bool isIntegerLiteral(NodeToken *nd, bool nonzero)
{
    if ((nd->_nodetype == unitaryOpNode) && (nd->type == TokenSubstraction || nd->type == TokenNegation) &&
        nd->children_size() == 1)
        return isIntegerLiteral(nd->getChildPtr(0), nonzero);
    if (nd->_nodetype == changeTypeNode && strlen(nd->getText()) == 0 && nd->children_size() == 1)
        return isIntegerLiteral(nd->getChildPtr(0), nonzero);
    if (nd->_nodetype != numberNode || nd->children_size() > 0 || strchr(nd->getText(), '.') != NULL)
        return false;
    return !nonzero || strtol(nd->getText(), NULL, 0) != 0;
}

// The value of an integer literal accepted by isIntegerLiteral(), minus
// signs and empty casts included.
static long integerLiteralValue(NodeToken *nd)
{
    if (nd->_nodetype == unitaryOpNode && nd->children_size() == 1)
        return -integerLiteralValue(nd->getChildPtr(0));
    if (nd->_nodetype == changeTypeNode && nd->children_size() == 1)
        return integerLiteralValue(nd->getChildPtr(0));
    return strtol(nd->getText(), NULL, 0);
}

static bool isIntegerOperand(NodeToken *nd)
{
    if (isIntegerLiteral(nd, false))
        return true;
    if (nd->_nodetype == changeTypeNode && strlen(nd->getText()) == 0 && nd->children_size() == 1)
        return isIntegerOperand(nd->getChildPtr(0));
    if (!isValueNode(nd))
        return false;
    varType *vt = nd->getVarTypeObj();
    if (vt == NULL || (nd->isPointer && !nd->asPointer && nd->children_size() == 0))
        return false;
    switch (vt->_varType)
    {
    case __int__:
    case __uint8_t__:
    case __uint16_t__:
    case __s_int__:
    case __int8_t__:
    case __bool__:
        return true;
    default:
        return false;
    }
}

// Set by _visitbinOpNode() for the _visitoperatorNode() call it makes: an
// operand of an ffloat * or / evaluated as a plain integer (see above).
static bool ffIntLeft = false, ffIntRight = false, ffDivMaybeZero = false;

// a = a * b in Q16.16: the 64-bit product's bits 16..47.
static void emitFfloatMultiply(int a, int b)
{
    bufferText->addAfter(string_format("mulsh a9,a%d,a%d", a, b));
    bufferText->addAfter(string_format("mull a%d,a%d,a%d", a, a, b));
    bufferText->addAfter(string_format("ssai %d", FFLOAT_FRAC_BITS));
    bufferText->addAfter(string_format("src a%d,a9,a%d", a, a));
}

// to = a * b in Q16.16, `to` another register than a9 (it may be a or b).
static void emitFfloatMultiply3(int to, int a, int b)
{
    bufferText->addAfter(string_format("mulsh a9,a%d,a%d", a, b));
    bufferText->addAfter(string_format("mull a%d,a%d,a%d", to, a, b));
    bufferText->addAfter(string_format("ssai %d", FFLOAT_FRAC_BITS));
    bufferText->addAfter(string_format("src a%d,a9,a%d", to, to));
}

// translateFfloatOnce: a local variable read used to convert its value to
// the context type itself, and its consumer (operator, assignment, type
// node, argument, return) converts it again. Harmless for float -- the
// conversions are idempotent -- but not for ffloat (two shifts), so for
// ffloat only the consumer converts, as for every other kind of value.

// A comparison with an ffloat value on either side, and no float one, is
// done in ffloat: both sides get that type (a literal on the other side
// becomes a fixed-point constant). Called by every comparison path before
// its own float-or-not decision.
static void ffloatComparison(NodeToken *test)
{
    NodeToken *a = test->getChildPtr(0), *b = test->getChildPtr(1);
    if ((isFfloatExpression(a) || isFfloatExpression(b)) && !containsValueOfType(a, __float__) &&
        !containsValueOfType(b, __float__))
    {
        a->_vartype = __ffloat__;
        b->_vartype = __ffloat__;
    }
}

void _visitnumberNode(NodeToken *nd)
{
    if (globalType.get() == __ffloat__ && nd->children_size() == 0)
    {
        double v;
        constantValue(nd, v);
        emitIntConstant(ffloatOf(v));
        nd->_vartype = __ffloat__;
        return;
    }
    // //printf("in number\n");

    // register_numl.duplicate();
    if (nd->children_size() > 0)
    {
        // CRGB(r, g, b): each component leaves one position, its end, where
        // its store goes. An array read in a component (`bTab[h]`) leaves
        // one more of its own: only the component's last is kept, or the
        // stores went to the array read's (`leds[k] = CRGB(rg & 255,
        // (rg >> 8) & 255, bTab[h]);` stored h as the red)
        for (int i = 0; i < nd->children_size(); i++)
        {
            int before = bufferText->sp._stack.size();
            register_numl.duplicate();
            nd->getChildPtr(i)->visitNode();
            // register_numl.pop();
            // bufferText->sp.push(bufferText->get());
            register_numl.pop();
            int after = bufferText->sp._stack.size();
            if (nd->children_size() > 1 && after > before + 1)
            {
                int end = bufferText->sp._stack[after - 1];
                while ((int)bufferText->sp._stack.size() > before)
                    bufferText->sp.pop();
                bufferText->sp.push(end);
            }
        }
    }
    else
    {
        if (nd->getVarTypeObj()->_varType == __float__)
        {
            float __f = 0;
            sscanf(nd->getText(), "%f", &__f);
            header.addAfter(string_format("@_%s_%d:", "local_var", local_var_num));
            // local_var_num++;
            // string val = ".bytes 4";
            // char *val=string_format(bytes,4);
            uint32_t __num = (uint32_t)(*((uint32_t *)&__f));
            /*
            // Serial.//printf(" on a float  %4x\r\n",__num);
            uint8_t c = __num & 0xff;
            val = val + " " + string_format("%02x", c);


            // val=val+'A';
            __num = __num / 256;
            c = __num & 0xff;
            val = val + " " + string_format("%02x", c);
            // val=val+'A';
            __num = __num / 256;
            c = __num & 0xff;
            val = val + " " + string_format("%02x", c);
            // val=val+'A';
            __num = __num / 256;
            c = __num & 0xff;
            val = val + " " + string_format("%02x", c);
            */
            // val=val+'A';
            header.addAfter(_numToBytes(__num));
            // point_regnum++;
            bufferText->addAfter(string_format("l32r a%d,@_%s_%d", 9, "local_var", local_var_num)); // YBA 25-02-2025
            bufferText->addAfter(string_format(lsi, register_numl.get(), 9, 0));                    // YBA 25-02-2025
            bufferText->sp.push(bufferText->get());
            // point_regnum--;
            local_var_num++;
            register_numl.decrease();
        }
        else if (strstr(nd->getText(), "x") != NULL)
        {
            unsigned int __num = 0;

            sscanf(nd->getText(), "%x", &__num);

            if (__num >= 2048)
            {
                header.addAfter(string_format("@_%s_%d:", "local_var", local_var_num));
                /*
                string val = ".bytes 4";
                uint8_t c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                __num = __num / 256;
                c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                __num = __num / 256;
                c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                __num = __num / 256;
                c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                header.addAfter(val); */
                // point_regnum++;
                header.addAfter(_numToBytes(__num));
                bufferText->addAfter(string_format("l32r a%d,@_%s_%d", 9, "local_var", local_var_num)); // YBA 25-02-2025
                bufferText->addAfter(string_format(l32i, register_numl.get(), 9, 0));                   // YBA 25-02-2025
                bufferText->sp.push(bufferText->get());
                // point_regnum--;
                local_var_num++;
                register_numl.decrease();
            }
            else
            {
                bufferText->addAfter(string_format(movi, register_numl.get(), __num)); // nd->_token->text.c_str()));
                bufferText->sp.push(bufferText->get());
                register_numl.decrease();
            }
        }
        else
        {
            // not sscanf("%d") nor strtol(), which stop at 2147483647 on the
            // chip, where a long has 32 bits: 4000000000 is a uint32_t
            int __num = (int)strtoll(nd->getText(), NULL, 10);

            if (__num >= 2048 or __num <= -2047)
            {
                header.addAfter(string_format("@_%s_%d:", "local_var", local_var_num));
                /*
                string val = ".bytes 4";
                uint8_t c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                __num = __num / 256;
                c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                __num = __num / 256;
                c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                __num = __num / 256;
                c = __num & 0xff;
                val = val + " " + string_format("%02x", c);
                // val=val+'A';
                header.addAfter(val);
                */
                header.addAfter(_numToBytes(__num));
                // point_regnum++;
                bufferText->addAfter(string_format("l32r a%d,@_%s_%d", 9, "local_var", local_var_num)); // YBA 25-02-1975
                bufferText->addAfter(string_format(l32i, register_numl.get(), 9, 0));                   // YBA 25-02-1975
                bufferText->sp.push(bufferText->get());
                // point_regnum--;
                local_var_num++;
                register_numl.decrease();
            }
            else
            {
                // printf("Pour %s\n",bufferText->current().c_str());
                bufferText->addAfter(string_format(movi, register_numl.get(), __num)); // nd->_token->text.c_str()));
                                                                                       // printf("on a %s\n",bufferText->current().c_str());
                bufferText->sp.push(bufferText->get());
                register_numl.decrease();
            }
        }
    }
}

// A truth value, computed as the int 0 or 1 whatever is compared: a
// comparison, or comparisons joined by && || & |.
static bool isTruth(NodeToken *nd)
{
    if (nd->_nodetype == testNode)
        return true;
    if ((nd->_nodetype == comparatorNode || (nd->_nodetype == changeTypeNode && strlen(nd->getText()) == 0)) &&
        nd->children_size() == 1)
        return isTruth(nd->getChildPtr(0));
    return nd->_nodetype == binOpNode && nd->children_size() == 2 &&
           (nd->type == TokenKeywordAnd || nd->type == TokenKeywordOr) &&
           isTruth(nd->getChildPtr(0)) && isTruth(nd->getChildPtr(1));
}

static bool isIntegerExpr(NodeToken *nd);

// The two sides of a comparison: a truth value is an int (`(x > 1.0) == 1`,
// where the parser saw the float inside), and stays one unless what it is
// compared with is a float.
static void truthSides(NodeToken *test)
{
    for (int i = 0; i < 2; i++)
    {
        NodeToken *side = test->getChildPtr(i), *other = test->getChildPtr(1 - i);
        if (side->_vartype != __float__ || !isTruth(side) || other->children_size() != 1)
            continue;
        if (!isTruth(other) && !isIntegerExpr(other->getChildPtr(0)))
            continue;
        side->_vartype = __int__;
        other->_vartype = __int__;
    }
}

// An expression of integers only: integer literals and variables (of any
// integer type), and + - * / % & | << >> or a minus sign over them.
static bool isIntegerExpr(NodeToken *nd)
{
    if (isIntegerOperand(nd) || isTruth(nd))
        return true;
    if (isValueNode(nd))
    {
        varType *vt = nd->getVarTypeObj();
        return vt != NULL && vt->_varType == __uint32_t__ && !(nd->isPointer && !nd->asPointer && nd->children_size() == 0);
    }
    if (nd->_nodetype == changeTypeNode && nd->type == TokenKeywordVarType && strlen(nd->getText()) > 0) // a cast
        return !nd->isPointer && (nd->getVarType() == __uint32_t__ || nd->getVarType() == __int__ ||
                                  nd->getVarType() == __uint8_t__ || nd->getVarType() == __uint16_t__ ||
                                  nd->getVarType() == __s_int__ || nd->getVarType() == __int8_t__);
    if (nd->_nodetype == unitaryOpNode && nd->children_size() == 1 &&
        (nd->type == TokenSubstraction || nd->type == TokenNegation))
        return isIntegerExpr(nd->getChildPtr(0));
    if (nd->_nodetype != binOpNode || nd->children_size() != 2)
        return false;
    switch (nd->type)
    {
    case TokenAddition:
    case TokenSubstraction:
    case TokenStar:
    case TokenSlash:
    case TokenModulo:
    case TokenPower:
    case TokenKeywordAnd:
    case TokenKeywordOr:
    case TokenShiftLeft:
    case TokenShiftRight:
        return isIntegerExpr(nd->getChildPtr(0)) && isIntegerExpr(nd->getChildPtr(1));
    default:
        return false;
    }
}

#include "compiler_error.h"
extern error_message_struct Error; // parser.cpp

// Temporaries are taken from a15 downward, one per level of an expression
// nested on the right (`a - (b * (c + ...))`). Under registerFloor they
// would overwrite a register in use: a1 (the stack) and a0 (the return
// address) in any statement -- 15 levels crashed the script, 17 gave
// "Unknown register a-1" -- and a6, the address of an indexed store
// (`t[k] = ...`, computed before the value), from 10 levels: the store went
// elsewhere. The same for a local or a parameter kept in a register (from
// a2, up to a4 for loop counters; a2 holds `this` in a method): x0 in a2,
// read after `int r = <14 levels>;`, was the operand loaded over it. The
// compile stops with an error at the statement's line instead
// (statementLine: _visitstatementNode()).
static int functionFloor = 2; // above the function's register locals
static int registerFloor = 2;
static int statementLine = 0;

// The highest register a local or parameter of the function under nd lives in.
static void highestRegisterLocal(NodeToken *nd, int *top)
{
    if ((nd->_nodetype == localVariableNodeAsRegister || nd->_nodetype == storeLocalVariableNodeAsRegister ||
         nd->_nodetype == defLocalVariableNodeAsRegister) &&
        nd->target < 16 && (int)nd->target > *top)
        *top = nd->target;
    for (int i = 0; i < nd->children_size(); i++)
        highestRegisterLocal(nd->getChildPtr(i), top);
}
// The script's tokens are gone by now (read and dropped by the parser): the
// error carries a token of its own, with the line but not its text.
static Token lineToken;

static void statementError(int error)
{
    if (Error.error != 0)
        return;
    Error.error = error;
    lineToken = Token();
    lineToken.line = statementLine;
    lineToken.lineref = NULL;
    lineToken.pos = 0;
    Error.token = statementLine != 0 ? &lineToken : NULL;
}

static void registersTooFew()
{
    statementError(expressionTooDeep);
}

// The right side of `x ^ n` when it is a number written in the script: its
// value in n (`x ^ 2.0` is x ^ 2).
static bool writtenPower(NodeToken *nd, int &n)
{
    if (nd->_nodetype == changeTypeNode && strlen(nd->getText()) == 0 && nd->children_size() == 1)
        return writtenPower(nd->getChildPtr(0), n);
    if (nd->_nodetype != numberNode || nd->children_size() > 0)
        return false;
    double v = strtod(nd->getText(), NULL);
    n = (int)v;
    return v == (double)n;
}

// Whether that side, computed by the script, is a whole number.
static bool isWholePower(NodeToken *nd)
{
    int n;
    if (isTruth(nd) || writtenPower(nd, n))
        return true;
    bool cast = nd->_nodetype == changeTypeNode && strlen(nd->getText()) > 0 && nd->type == TokenKeywordVarType;
    if (cast || isValueNode(nd))
    {
        varType *vt = nd->getVarTypeObj();
        return vt == NULL || (vt->_varType != __float__ && vt->_varType != __ffloat__);
    }
    if (nd->_nodetype == numberNode)
        return false;
    for (int i = 0; i < nd->children_size(); i++)
        if (!isWholePower(nd->getChildPtr(i)))
            return false;
    return true;
}

void _visitbinOpNode(NodeToken *nd)
{
    // `%` between integers in an expression computed as a float: there is
    // no float remainder, so it is done between the integers, then turned
    // into a float (`float f = 57 % 13;` is 5; it gave 57). `/` stays as it
    // is: in a float expression it divides as floats, as scripts expect.
    // The same for the shifts, & and |, which work on integer registers: they
    // were done on the registers of the integers already converted
    // (`float f = a >> 1;` gave a).
    if (globalType.get() == __float__ && nd->children_size() == 2 &&
        (nd->type == TokenModulo || nd->type == TokenShiftLeft || nd->type == TokenShiftRight ||
         nd->type == TokenKeywordAnd || nd->type == TokenKeywordOr) &&
        isIntegerExpr(nd->getChildPtr(0)) && isIntegerExpr(nd->getChildPtr(1)))
    {
        int result = register_numl.get();
        globalType.push(__int__);
        _visitbinOpNode(nd);
        globalType.pop();
        translateType(__float__, __int__, result);
        nd->_vartype = __float__;
        return;
    }
    if (globalType.get() == __ffloat__)
    {
        double v;
        if (constantValue(nd, v))
        {
            emitIntConstant(ffloatOf(v));
            nd->_vartype = __ffloat__;
            return;
        }
    }
    // A shift amount is a plain count, whatever the expression's type; so
    // is an integer operand of an ffloat * or / (see isIntegerOperand()).
    bool ffContext = globalType.get() == __ffloat__;
    bool intRight = ffContext && nd->children_size() >= 2 &&
                    ((nd->type == TokenStar && isIntegerOperand(nd->getChildPtr(1))) ||
                     (nd->type == TokenSlash && isIntegerOperand(nd->getChildPtr(1))));
    bool divMaybeZero = intRight && nd->type == TokenSlash && !isIntegerLiteral(nd->getChildPtr(1), true);
    bool intLeft = ffContext && nd->type == TokenStar && !intRight && isIntegerOperand(nd->getChildPtr(0));
    bool intRightOperand = intRight || (ffContext && (nd->type == TokenShiftLeft || nd->type == TokenShiftRight));

    // printf("bin operator\n");
    // register_numl.displaystack();
    int result = register_numl.get(); // the register this node's value goes in
    if (result - 1 < registerFloor) // the right operand's register
        registersTooFew();
    register_numl.duplicate();
    // register_numr.duplicate();
    // if (nd->getChildPtr(0)->visitNode != NULL)
    if (intLeft)
        globalType.push(__int__);
    nd->getChildPtr(0)->visitNode();
    if (intLeft)
        globalType.pop();
    // printf("ddd %s\n",bufferText->back().c_str());
    //  register_numl.displaystack();
    register_numl.duplicate();
    // register_numr.duplicate();
    int written;
    bool computedPower = nd->type == TokenPower && !writtenPower(nd->getChildPtr(1), written);
    if (computedPower && !isWholePower(nd->getChildPtr(1)))
        statementError(powerNotWhole);
    if (nd->type != TokenPower || computedPower)
    {
        // if (nd->getChildPtr(2)->visitNode != NULL)
        intRightOperand = intRightOperand || computedPower;
        if (intRightOperand)
            globalType.push(__int__);
        nd->getChildPtr(1)->visitNode();
        if (intRightOperand)
            globalType.pop();
    }
    else
    {
        bufferText->addAfter(_space_);
        bufferText->sp.push(bufferText->get());
    }
    // register_numr.pop();
    register_numl.swap();
    register_numr.push(register_numl.pop());
    register_numl.swap();
    // register_numl.displaystack();
    // if (nd->getChildPtr(1)->visitNode != NULL)
    // nd->getChildPtr(1)->visitNode();
    ffIntLeft = intLeft;
    ffIntRight = intRight;
    ffDivMaybeZero = divMaybeZero;
    _visitoperatorNode(nd);
    ffIntLeft = ffIntRight = ffDivMaybeZero = false;
    register_numl.pop();
    // The value is in `result` and every register under it is free again,
    // whatever the operator: the next value goes right under it. Only
    // + - * / used to give the right operand's register back; each & | <<
    // >> % kept one, and a statement with a few of them walked down from
    // a15 to a6, where an array store keeps its address:
    // `t[1] = (((a >> 16) & 255) | ((b >> 16) & 255)) - (((a >> 16) & 255)
    // & ((b >> 16) & 255));` computed its last term in a6 and stored
    // through it.
    register_numl.pop();
    register_numl.push(result - 1);
    bufferText->sp.pop();
    bufferText->sp.pop();
    bufferText->sp.push(bufferText->get());
    // register_numl.pop();
    register_numr.pop();
}

void _visitunitaryOpNode(NodeToken *nd)
{
    // register_numl.displaystack();
    register_numl.duplicate();
    // register_numr.duplicate();
    if (nd->type == TokenUppersand)
    {
        // //printf("node UNitary operator2\n");
        // nd->getChildPtr(0)->asPointer = true;
        // addTokenSup(nd);
        // nd->_token->_varType = __none__;
        nd->_vartype = (int)__none__;
        nd->isPointer = true;
        nd->getChildPtr(0)->visitNode();
        register_numl.pop();
        // bufferText->sp.pop();
        bufferText->sp.push(bufferText->get());
        return;
    }
    if (nd->type == TokenNot)
    {

        nd->getChildPtr(0)->visitNode();
        register_numl.pop();
        bufferText->addAfter(string_format(movi, 7, 0)); //"movi a7,0");
        bufferText->addAfter(string_format("bnez a%d,label_not_%d", register_numl.get(), for_if_num2));
        bufferText->addAfter(string_format(movi, 7, 1)); //"movi a7,1");
        bufferText->addAfter(string_format("label_not_%d:", for_if_num2));
        // Every other for_if_num2 label site (__test_safe_%d array-bounds
        // checks, loop_label_%d) increments the shared counter right
        // after emitting its label so the next use gets a fresh number;
        // this site never did, so every `!expr` anywhere in a script
        // reused the exact same "label_not_999" -- fine for a script with
        // only one `!`, but "label label_not_999 is already declared" for
        // any script using it twice (e.g. tetris.sc's `!checkCollision(...)`
        // in left()/right()/main()). Missing increment, not a naming
        // scheme problem -- fixed by adding it here too.
        for_if_num2++;
        bufferText->addAfter(string_format("mov a%d,a7", register_numl.get()));
        bufferText->sp.push(bufferText->get());
        register_numl.decrease();
        return;
    }
    else if (nd->type == TokenSubstraction)
    {
        nd->type = TokenNegation;

        nd->getChildPtr(0)->visitNode();
        // register_numl.displaystack();
        register_numl.pop();
        // bufferText->sp.push(bufferText->get());

        // nd->getChildPtr(1)->visitNode();
        _visitoperatorNode(nd);
        // register_numl.pop();
        register_numl.decrease();
    }
    else
    {
        // if (nd->getChildPtr(0)->visitNode != NULL)
        nd->getChildPtr(0)->visitNode();
        // register_numl.displaystack();
        register_numl.pop();
        _visitoperatorNode(nd);
        //  nd->getChildPtr(1)->visitNode();
        register_numl.decrease();
        bufferText->sp.push(bufferText->get());
    }
}

// Whether ++/-- on this operand steps a pointer (by the element size)
// rather than adding 1. A struct member read through `this` inside a
// method is marked isPointer too, with asPointer set: `hits++` on an int
// member used to add 4.
static bool steppedAsPointer(NodeToken *operand)
{
    return operand->isPointer && !operand->asPointer && operand->children_size() == 0;
}

// The element size when `n` is a pointer in + or - (`p`, an array's
// name, `p + 1`), 0 when it is a number.
static int pointerArithStep(NodeToken *n)
{
    if (n->_nodetype == binOpNode && (n->type == TokenAddition || n->type == TokenSubstraction) &&
        n->children_size() == 2)
    {
        int l = pointerArithStep(n->getChildPtr(0)), r = pointerArithStep(n->getChildPtr(1));
        if (r == 0)
            return l;
        return n->type == TokenAddition && l == 0 ? r : 0; // n + p; p - q is a number
    }
    if (n->_nodetype == binOpNode || !steppedAsPointer(n) || n->getVarTypeObj() == NULL)
        return 0;
    return n->getVarTypeObj()->total_size;
}

static void emitScaleByConstant(int dst, int src, int k, int scratch);

// reg *= k, folded into the movi that just loaded a constant
static void scalePointerOffset(int reg, int k, int scratch)
{
    char *last = bufferText->current();
    char *tocmp = string_format("movi a%d,", reg);
    int a, b;
    if (strncmp(last, tocmp, strlen(tocmp)) == 0 && sscanf(last, "movi a%d,%d", &a, &b) == 2)
    {
        bufferText->blankCurrent();
        bufferText->addAfter(string_format(movi, reg, b * k));
    }
    else
        emitScaleByConstant(reg, reg, k, scratch);
    free(tocmp);
}

// p + n, n + p, p - n move by n elements, as in C; p - q counts the
// elements between them. They added or subtracted bytes. Returns true
// when it emitted p - q itself.
static bool pointerArithmetic(NodeToken *nd)
{
    if ((nd->type != TokenAddition && nd->type != TokenSubstraction) || nd->children_size() != 2 ||
        globalType.get() == __float__ || globalType.get() == __ffloat__)
        return false;
    int ls = pointerArithStep(nd->getChildPtr(0));
    int rs = pointerArithStep(nd->getChildPtr(1));
    int l = register_numl.get(), r = register_numr.get();
    int scratch = l != 9 && r != 9 ? 9 : (l != 8 && r != 8 ? 8 : 10);
    if (ls > 1 && rs == 0)
        scalePointerOffset(r, ls, scratch);
    else if (rs > 1 && ls == 0 && nd->type == TokenAddition)
        scalePointerOffset(l, rs, scratch);
    else if (rs > 1 && nd->type == TokenSubstraction) // p - q (f() - q: a pointer on the right is enough)
    {
        bufferText->addAfter(string_format(sub, l, l, r));
        if ((rs & (rs - 1)) == 0)
        {
            int shift = 0;
            while ((1 << shift) < rs)
                shift++;
            bufferText->addAfter(string_format("srai a%d,a%d,%d", l, l, shift));
        }
        else
        {
            bufferText->addAfter(string_format(movi, r, rs));
            bufferText->addAfter(string_format(quos, l, l, r));
        }
        return true;
    }
    return false;
}

void _visitoperatorNode(NodeToken *nd)
{
    // printf("operator %s\n",tokenNames[nd->type].c_str());
    //  register_numl.pop();
    // register_numl.displaystack();
    varTypeEnum l = __none__;
    varTypeEnum r = __none__;
    // //printf("kk\n");

    if (nd->getChildPtr(0)->getVarTypeObj() != NULL)
    {
        l = nd->getChildPtr(0)->getVarTypeObj()->_varType;
    }

    // //printf("kk2 :%d\n",nd->parent->children_size());
    if (nd->children_size() >= 2)
    {
        if (nd->getChildPtr(1) == NULL)
        {
            // printf("WFT %d %s\n",nd->parent->children_size(),nodeTypeNames[nd->parent->_nodetype].c_str());
        }

        if (nd->getChildPtr(1)->getVarTypeObj() != NULL)
        {
            // //printf("kk32 %s\n",nodeTypeNames[nd->parent->_nodetype].c_str());
            r = nd->getChildPtr(1)->getVarTypeObj()->_varType;
        }
    }
    // //printf("kk3\n");
    bool ff = false;
    if (nd->getVarTypeObj() == NULL)
    {
        // addTokenSup(nd->parent);
        if (globalType.get() == __float__)
        {
            // nd->parent->_token->_varType = __float__;
            nd->_vartype = (int)__float__;
        }
        else
        {
            // nd->parent->_token->_varType = __none__;
            nd->_vartype = __none__;
        }
    }

    // //printf("kk4\n");
    if (globalType.get() == __float__)
    {
        ff = true;
        nd->_vartype = __float__;
    }
    if (globalType.get() == __ffloat__)
        nd->_vartype = __ffloat__;
    // //printf("kk5\n");
    asmInstruction asmInstr;
    bool intLeft = ffIntLeft, intRight = ffIntRight, divMaybeZero = ffDivMaybeZero;
    ffIntLeft = ffIntRight = ffDivMaybeZero = false; // only for this operator, not nested ones
    // a pointer operand of + or - is an address, never converted
    bool addSub = (nd->type == TokenAddition || nd->type == TokenSubstraction) && nd->children_size() >= 2;
    bool ptrLeft = addSub && pointerArithStep(nd->getChildPtr(0)) > 0;
    bool ptrRight = addSub && pointerArithStep(nd->getChildPtr(1)) > 0;
    // (a power's right operand is a number read at compile time, or an int
    // whatever x is: there is nothing to convert. Its conversion was written all
    // the same, on the register of x itself, and the power's code then
    // blanked "the line before": that one when x was a float already, but
    // the conversion of x when x was a whole number in a float expression,
    // which then multiplied a register never loaded: `float f = n ^ 2;`.)
    if (nd->children_size() >= 2 && !intRight && !ptrRight && nd->type != TokenPower &&
        !(globalType.get() == __ffloat__ && (nd->type == TokenShiftLeft || nd->type == TokenShiftRight)))
        translateType(globalType.get(), r, register_numr.get());
    if (!intLeft && !ptrLeft)
        translateType(globalType.get(), l, register_numl.get());
    if (globalType.get() == __ffloat__ && nd->type == TokenStar)
    {
        if (intLeft || intRight)
            bufferText->addAfter(string_format(mull, register_numl.get(), register_numl.get(), register_numr.get()));
        else
            emitFfloatMultiply(register_numl.get(), register_numr.get());
        return;
    }
    if (globalType.get() == __ffloat__ && nd->type == TokenSlash && intRight &&
        divMaybeZero && (register_numl.get() == 9 || register_numr.get() == 9))
    {
        // The check below needs a9: back to ffloat and ___ffdiv.
        bufferText->addAfter(string_format("slli a%d,a%d,%d", register_numr.get(), register_numr.get(), FFLOAT_FRAC_BITS));
        intRight = false;
    }
    if (globalType.get() == __ffloat__ && nd->type == TokenSlash && intRight)
    {
        int a = register_numl.get(), b = register_numr.get();
        if (!divMaybeZero)
        {
            // By +-2^k: a shift, truncated toward zero like quos -- add
            // 2^k - 1 first when a is negative (the sign mask's low k bits).
            long n = integerLiteralValue(nd->getChildPtr(1));
            long m = n < 0 ? -n : n;
            if (m > 0 && (m & (m - 1)) == 0 && a != 9)
            {
                int k = 0;
                while ((1L << k) < m)
                    k++;
                if (k > 0)
                {
                    bufferText->addAfter(string_format("srai a9,a%d,31", a));
                    if (k <= 16)
                        bufferText->addAfter(string_format("extui a9,a9,0,%d", k));
                    else
                        bufferText->addAfter(string_format("srli a9,a9,%d", 32 - k));
                    bufferText->addAfter(string_format("add a%d,a%d,a9", a, a));
                    bufferText->addAfter(string_format("srai a%d,a%d,%d", a, a, k));
                }
                if (n < 0)
                    bufferText->addAfter(string_format("neg a%d,a%d", a, a));
                return;
            }
            bufferText->addAfter(string_format(quos, a, a, b));
            return;
        }
        // b == 0: the largest value of a's sign, 0x7fffffff ^ s - s with
        // s = a >> 31, built in b (dead after the division).
        bufferText->addAfter(string_format("bnez a%d,__ffdiv_nz_%d", b, for_if_num2));
        bufferText->addAfter(string_format("movi a%d,-1", b));
        bufferText->addAfter(string_format("srli a%d,a%d,1", b, b));
        bufferText->addAfter(string_format("srai a9,a%d,31", a));
        bufferText->addAfter(string_format("xor a%d,a%d,a9", a, b));
        bufferText->addAfter(string_format("sub a%d,a%d,a9", a, a));
        bufferText->addAfter(string_format("j __ffdiv_end_%d", for_if_num2));
        bufferText->addAfter(string_format("__ffdiv_nz_%d:", for_if_num2));
        bufferText->addAfter(string_format(quos, a, a, b));
        bufferText->addAfter(string_format("__ffdiv_end_%d:", for_if_num2));
        for_if_num2++;
        return;
    }
    if (globalType.get() == __ffloat__ && nd->type == TokenSlash)
    {
        // a9 first: the operands may be in a10/a11 themselves.
        bufferText->addAfter(string_format(mov, 9, register_numr.get()));
        bufferText->addAfter(string_format(mov, 10, register_numl.get()));
        bufferText->addAfter(string_format(mov, 11, 9));
        bufferText->addAfter("call8 @___ffdiv(num|num)");
        bufferText->addAfter(string_format(mov, register_numl.get(), 10));
        addffloatdivision = true;
        return;
    }
    if (pointerArithmetic(nd))
        return;
    switch (nd->type)
    {
    case TokenAddition:
    {
        if (ff)
        {
            asmInstr = adds;
        }
        else
        {
            asmInstr = add;
        }
        char *new_line = string_format(asmInstr, register_numl.get(), register_numl.get(), register_numr.get());

        char *_last = bufferText->current();
        ; // bufferText->back();
        char *tocmp = string_format("movi a%d,", register_numr.get());
        // printf("to found %s\r\n",_last,tocmp);
        // if (_last.compare(0, tocmp.size(), tocmp) == 0)
        if (strncmp(_last, tocmp, strlen(tocmp)) == 0)
        {
            //   printf("to found %s\r\n",_last,tocmp);
            int a, b;
            sscanf(_last, "movi a%d,%d", &a, &b);
            if (b >= -128 and b <= 127)
            {
                // bufferText->pop();
                bufferText->blankCurrent();
                bufferText->addAfter(string_format(addi, register_numl.get(), register_numl.get(), b));
                free(new_line);
            }
            else
            {
                bufferText->addAfter(new_line);
            }
        }
        else
        {
            bufferText->addAfter(new_line);
        }
        free(tocmp);
        // return;
    }
    break;
    case TokenShiftLeft:
    case TokenShiftRight:
    {
        bool right = nd->type == TokenShiftRight;
        // Signed unless the value shifted is uint32_t, as in C: `-54 >> 1`
        // is -27. It was always unsigned (srl), which gave 2147483621. A
        // uint32_t anywhere in the left operand makes it unsigned, as C's
        // conversions do for (u + 1) >> 8; uint8_t and uint16_t values are
        // never negative, so only int changes.
        bool logical = right && (l == __uint32_t__ || containsValueOfType(nd->getChildPtr(0), __uint32_t__));
        // A constant amount (`w >> 7`, `i << 5`): its movi just before is
        // replaced by the shift's immediate form -- one instruction instead
        // of movi, wsr/ssl and the shift (these are the inner loops of
        // anything drawn pixel by pixel). srli only takes 0..15.
        char *_last = bufferText->current();
        char *tocmp = string_format("movi a%d,", register_numr.get());
        int k = -1;
        if (strncmp(_last, tocmp, strlen(tocmp)) == 0)
        {
            int a;
            if (sscanf(_last, "movi a%d,%d", &a, &k) != 2 || k < 0 || k > 31 || (logical && k > 15))
                k = -1;
        }
        free(tocmp);
        if (k >= 0)
        {
            bufferText->blankCurrent();
            if (k > 0)
                bufferText->addAfter(string_format("%s a%d,a%d,%d", right ? (logical ? "srli" : "srai") : "slli",
                                                   register_numl.get(), register_numl.get(), k));
        }
        else if (right)
        {
            bufferText->addAfter(string_format(wsr, register_numr.get(), 3));
            bufferText->addAfter(string_format(logical ? srl : sra, register_numl.get(), register_numl.get()));
        }
        else
        {
            bufferText->addAfter(string_format(ssl, register_numr.get()));
            bufferText->addAfter(string_format(sll, register_numl.get(), register_numl.get()));
        }
    }
    break;
    case TokenSubstraction:
    {
        if (ff)
        {
            asmInstr = subs;
        }
        else
        {
            asmInstr = sub;
        }
        char *new_line = string_format(asmInstr, register_numl.get(), register_numl.get(), register_numr.get());

        char *_last = bufferText->current();
        char *tocmp = string_format("movi a%d,", register_numr.get());
        //  printf("to found %s %s\r\n", bufferText->current().c_str(), tocmp.c_str());
        // if (_last.compare(0, tocmp.size(), tocmp) == 0)
        if (strncmp(_last, tocmp, strlen(tocmp)) == 0)
        {
            //   printf("to found %s\r\n",_last,tocmp);
            int a, b;
            sscanf(_last, "movi a%d,%d", &a, &b);
            if (b >= -128 and b <= 127)
            {
                // bufferText->pop();
                bufferText->blankCurrent();
                bufferText->addAfter(string_format(addi, register_numl.get(), register_numl.get(), 0 - b));
                free(new_line);
            }
            else
            {
                bufferText->addAfter(new_line);
            }
        }
        else
        {
            bufferText->addAfter(new_line);
        }
        // bufferText->addAfter(string_format("sub a%d,a%d,a%d", register_numl.get(), register_numl.get(), register_numr.get()));
        // return;
       
        free(tocmp);
    }
    break;
    case TokenSlash:
        // bufferText->addAfter(string_format("quou a%d,a%d,a%d", register_numl.get(), register_numl.get(), register_numr.get()));
        if (ff)
        {
            bufferText->addAfter(string_format(movs, 1, register_numl.get()));
            bufferText->addAfter(string_format(movs, 2, register_numr.get()));
            bufferText->addAfter("call8  @___div(d|d)");
            bufferText->addAfter(string_format(movs, register_numl.get(), 0));
            addfloatdivision = true;
        }
        else
        {
            if (l == __uint32_t__ || r == __uint32_t__)
                asmInstr = quou;
            else
                asmInstr = quos;
            // A division by a constant power of two needs no divider (the
            // ESP32's quou/quos take tens of cycles): the same "peek at
            // the movi that just loaded the right operand" trick as
            // TokenStar's below. Unsigned is one srli. Signed must round
            // toward zero as quos does (a bare srai rounds toward minus
            // infinity), so the divisor minus one is added first when the
            // dividend is negative: srai takes its sign (all ones or
            // zeros), srli keeps its low bits -- four single-cycle
            // instructions, through the divisor's register, free once its
            // movi is blanked.
            {
                char *_last = bufferText->current();
                char *tocmp = string_format("movi a%d,", register_numr.get());
                if (strncmp(_last, tocmp, strlen(tocmp)) == 0)
                {
                    int a, b;
                    if (sscanf(_last, "movi a%d,%d", &a, &b) == 2 && b > 0 && (b & (b - 1)) == 0)
                    {
                        int shift = 0;
                        while ((1 << shift) < b)
                            shift++;
                        // srli's field is 4 bits: a shift of 16..31 goes
                        // through extui (the top 32-shift bits)
                        if (asmInstr != quou && shift > 16)
                        {
                            // the correction mask would need a 17+-bit
                            // extract: the divider keeps those rare ones
                            free(tocmp);
                            bufferText->addAfter(string_format(asmInstr, register_numl.get(), register_numl.get(),
                                                               register_numr.get()));
                            break;
                        }
                        int rl = register_numl.get();
                        int rr = register_numr.get();
                        bufferText->blankCurrent();
                        if (shift > 0 && asmInstr == quou)
                        {
                            if (shift < 16)
                                bufferText->addAfter(string_format("srli a%d,a%d,%d", rl, rl, shift));
                            else
                                bufferText->addAfter(string_format("extui a%d,a%d,%d,%d", rl, rl, shift, 32 - shift));
                        }
                        else if (shift > 0)
                        {
                            bufferText->addAfter(string_format("srai a%d,a%d,31", rr, rl));
                            bufferText->addAfter(string_format("extui a%d,a%d,%d,%d", rr, rr, 32 - shift, shift));
                            bufferText->addAfter(string_format(add, rl, rl, rr));
                            bufferText->addAfter(string_format("srai a%d,a%d,%d", rl, rl, shift));
                        }
                        free(tocmp);
                        break;
                    }
                }
                free(tocmp);
            }
            bufferText->addAfter(string_format(asmInstr, register_numl.get(), register_numl.get(), register_numr.get()));
        }
        // return;
        break;
    case TokenStar:
        if (ff)
        {
            asmInstr = muls;
        }
        else
        {
            asmInstr = mull;
        }
        // Same "peek at the movi that just loaded the right operand"
        // trick TokenAddition/TokenSubstraction above already use to fold
        // into addi -- here folding a multiply-by-{2,3,5,9} into a single
        // add/addx2/addx4/addx8 (ar=ar+ar, ar=(ar<<1)+ar, ar=(ar<<2)+ar,
        // ar=(ar<<3)+ar) instead of movi+mull. Found by diffing this
        // compiler's output for a real LED-matrix script's `angle*4`-
        // style expressions against real xtensa-esp32-elf-gcc's -O1
        // output, which uses exactly this self-referencing addx idiom
        // (confirmed against real hardware encoding -- see asm_encoders.h).
        // Other powers of two become slli; anything else stays mull.
        if (!ff)
        {
            char *_last = bufferText->current();
            char *tocmp = string_format("movi a%d,", register_numr.get());
            if (strncmp(_last, tocmp, strlen(tocmp)) == 0)
            {
                int a, b;
                sscanf(_last, "movi a%d,%d", &a, &b);
                asmInstruction strengthReduced;
                bool found = true;
                switch (b)
                {
                case 2: strengthReduced = add; break;
                case 3: strengthReduced = addx2; break;
                case 5: strengthReduced = addx4; break;
                case 9: strengthReduced = addx8; break;
                default: found = false; break;
                }
                // Any other positive power of two is a left shift.
                if (!found && b > 2 && (b & (b - 1)) == 0)
                {
                    int shift = 0;
                    while ((1 << shift) < b)
                        shift++;
                    bufferText->blankCurrent();
                    bufferText->addAfter(string_format("slli a%d,a%d,%d", register_numl.get(), register_numl.get(), shift));
                    free(tocmp);
                    break;
                }
                if (found)
                {
                    bufferText->blankCurrent();
                    bufferText->addAfter(string_format(strengthReduced, register_numl.get(), register_numl.get(), register_numl.get()));
                    free(tocmp);
                    break;
                }
            }
            free(tocmp);
        }
        bufferText->addAfter(string_format(asmInstr, register_numl.get(), register_numl.get(), register_numr.get()));
        break;
    case TokenPlusPlus:
    case TokenMinusMinus:
        if (globalType.get() == __ffloat__ && !steppedAsPointer(nd->getChildPtr(0)))
        {
            // +-1.0: 65536, beyond addi's range
            bufferText->addAfter(string_format(movi, 9, 1));
            bufferText->addAfter(string_format("slli a9,a9,%d", FFLOAT_FRAC_BITS));
            bufferText->addAfter(string_format(nd->type == TokenPlusPlus ? add : sub, register_numl.get(), register_numl.get(), 9));
            break;
        }
        if (nd->type == TokenMinusMinus)
        {
            if (steppedAsPointer(nd->getChildPtr(0)))
                bufferText->addAfter(string_format(addi, register_numl.get(), register_numl.get(), 0 - nd->getChildPtr(0)->getVarTypeObj()->total_size));
            else
                bufferText->addAfter(string_format(addi, register_numl.get(), register_numl.get(), -1));
            break;
        }
        if (steppedAsPointer(nd->getChildPtr(0)))
        {
            bufferText->addAfter(string_format(addi, register_numl.get(), register_numl.get(), nd->getChildPtr(0)->getVarTypeObj()->total_size));
        }
        else
        {
            bufferText->addAfter(string_format(addi, register_numl.get(), register_numl.get(), 1));
        }
        // return;
        break;
    case TokenModulo:
        // Signed unless an operand is uint32_t, as in C and as for `/`
        // above: `-7 % 3` is -1. It was always unsigned (remu), which
        // gave 0 for that (0xFFFFFFF9 % 3).
        // An unsigned remainder by a constant power of two is a mask:
        // extui keeps the low bits in one cycle (width up to 16 bits).
        if (l == __uint32_t__ || r == __uint32_t__)
        {
            char *_last = bufferText->current();
            char *tocmp = string_format("movi a%d,", register_numr.get());
            bool done = false;
            if (strncmp(_last, tocmp, strlen(tocmp)) == 0)
            {
                int a, b;
                if (sscanf(_last, "movi a%d,%d", &a, &b) == 2 && b > 0 && (b & (b - 1)) == 0 && b <= 65536)
                {
                    int shift = 0;
                    while ((1 << shift) < b)
                        shift++;
                    bufferText->blankCurrent();
                    if (shift == 0)
                        bufferText->addAfter(string_format(movi, register_numl.get(), 0));
                    else
                        bufferText->addAfter(string_format("extui a%d,a%d,0,%d", register_numl.get(),
                                                           register_numl.get(), shift));
                    done = true;
                }
            }
            free(tocmp);
            if (done)
                break;
        }
        bufferText->addAfter(string_format((l == __uint32_t__ || r == __uint32_t__) ? remu : rems,
                                           register_numl.get(), register_numl.get(), register_numr.get()));
        //  return;
        break;
    case TokenPower:
    {
        // x ^ n, n a whole number written in the script: n - 1
        // multiplications. The partial products go in the register under
        // x's: it is free (a right operand would be computed there) and
        // _visitbinOpNode() checked that it is above the registers' floor.
        // x itself is never copied. The copy this used to make (`mov
        // a10,x`, then n - 1 times x = x * a10) had two faults: a10 can hold
        // a variable or a value still waited for, and the optimizer takes a
        // value copied out of its register for one that has left it, so the
        // multiplications got an x that had lost its value (3^3 gave 81,
        // 2^10 gave 41472, the same in ffloat).
        int __num = 0;
        if (!writtenPower(nd->getChildPtr(1), __num))
        {
            // n is in the right operand's register, an int: a routine
            // (appendPowers()) computes it. x used to be left as it was.
            const int x = register_numl.get(), n = register_numr.get();
            bool fixed = globalType.get() == __ffloat__;
            // (n may be in a10, and x in a9 when n is not)
            if (x != 9)
                bufferText->addAfter(string_format(mov, 9, n));
            bufferText->addAfter(string_format(ff ? "rfr a%d,f%d" : "mov a%d,a%d", 10, x));
            bufferText->addAfter(string_format(mov, 11, x != 9 ? 9 : n));
            bufferText->addAfter(fixed ? "call8 @___ffpow(num|num)" : ff ? "call8 @___powf(num|num)"
                                                                         : "call8 @___pow(num|num)");
            bufferText->addAfter(string_format(ff ? "wfr f%d,a%d" : "mov a%d,a%d", x, 10));
            if (fixed)
                addffloatpower = addffloatdivision = true;
            else if (ff)
                addfloatpower = addfloatdivision = true;
            else
                addintpower = true;
        }
        else
        {
            const int x = register_numl.get();
            int under = x - 1;
            if (globalType.get() == __ffloat__)
            {
                if (under == 9) // (a9 is the ffloat multiplication's own work register)
                    under = 8;
                if (__num > 2 && under < registerFloor)
                    registersTooFew();
                else if (__num > 2)
                {
                    emitFfloatMultiply3(under, x, x);
                    for (int k = 3; k < __num; k++)
                        emitFfloatMultiply3(under, under, x);
                    emitFfloatMultiply3(x, under, x);
                }
                else if (__num == 2)
                    emitFfloatMultiply(x, x);
                else if (__num == 0)
                {
                    bufferText->addAfter(string_format(movi, x, 1));
                    bufferText->addAfter(string_format("slli a%d,a%d,%d", x, x, FFLOAT_FRAC_BITS));
                }
            }
            else
            {
                asmInstr = ff ? muls : mull;
                if (__num > 2)
                {
                    bufferText->addAfter(string_format(asmInstr, under, x, x));
                    for (int k = 3; k < __num; k++)
                        bufferText->addAfter(string_format(asmInstr, under, under, x));
                    bufferText->addAfter(string_format(asmInstr, x, under, x));
                }
                else if (__num == 2)
                    bufferText->addAfter(string_format(asmInstr, x, x, x));
                else if (__num == 0 && ff)
                {
                    // (1.0: the integer register under x's is free as its float one is)
                    bufferText->addAfter(string_format(movi, under, 1));
                    bufferText->addAfter(string_format("float.s f%d,a%d,0", x, under));
                }
                else if (__num == 0)
                    bufferText->addAfter(string_format(movi, x, 1));
                // (x ^ 1 is x: nothing to do)
            }
        }
    }
    break;
    case TokenKeywordAnd:
        bufferText->addAfter(string_format(_and, register_numl.get(), register_numl.get(), register_numr.get()));
        break;
    case TokenKeywordOr:
        bufferText->addAfter(string_format(_or, register_numl.get(), register_numl.get(), register_numr.get()));
        break;
    case TokenKeywordFabs:

        bufferText->addAfter(string_format(abss, register_numl.get(), register_numl.get()));
        break;
    case TokenKeywordAbs:
        if (ff)
        {
            bufferText->addAfter(string_format(abss, register_numl.get(), register_numl.get()));
        }
        else
        {
            bufferText->addAfter(string_format(_abs, register_numl.get(), register_numl.get()));
        }
        break;
    case TokenNegation:
        if (ff)
        {
            asmInstr = negs;
        }
        else
        {
            asmInstr = neg;
        }
        bufferText->addAfter(string_format(asmInstr, register_numl.get(), register_numl.get()));
        bufferText->sp.pop();
        bufferText->sp.push(bufferText->get());
        // return;
    default:
        // return;
        break;
    }
}


// Flattened element index of `nd[c0, c1, ..., cn-1]`, for an array whose
// declared dimensions are tile[1..n] (the "@n d0 d1 ..." target text the
// parser records), left in register_numl.get():
//     c0 * d1*...*dn-1  +  c1 * d2*...*dn-1  +  ...  +  cn-1
// The running sum stays in register_numl.get() itself and each index is
// evaluated in the register below it, with the one below that as scratch
// for the dimension constants. This used to be done in a10/a11 whatever
// the surrounding expression was using: a10 is where a call passes its
// first argument and returns its result, so `N[ext1(1), 1]` lost the
// partial sum to the call, and a 2D read inside a 2D index (`M[N[i, j],
// k]`) overwrote the outer one's sum with its own.
// dst = src * k for a compile-time constant k >= 1: a shift for a power
// of two, a single add/addx for 2/3/5/9, movi+mull into `scratch`
// otherwise.
static void emitScaleByConstant(int dst, int src, int k, int scratch)
{
    if (k == 1)
    {
        if (dst != src)
            bufferText->addAfter(string_format(mov, dst, src));
        return;
    }
    if ((k & (k - 1)) == 0)
    {
        int shift = 0;
        while ((1 << shift) < k)
            shift++;
        bufferText->addAfter(string_format("slli a%d,a%d,%d", dst, src, shift));
        return;
    }
    switch (k)
    {
    case 3: bufferText->addAfter(string_format(addx2, dst, src, src)); return;
    case 5: bufferText->addAfter(string_format(addx4, dst, src, src)); return;
    case 9: bufferText->addAfter(string_format(addx8, dst, src, src)); return;
    default: break;
    }
    bufferText->addAfter(string_format(movi, scratch, k));
    bufferText->addAfter(string_format(mull, dst, src, scratch));
}

static void emitFlatIndex(NodeToken *nd, vect<char *> &tile, bool pushIntType)
{
    int n = nd->children_size();
    int sum = register_numl.get();
    register_numl.decrease();
    for (int i = 0; i < n; i++)
    {
        if (pushIntType)
            globalType.push(__int__);
        register_numl.duplicate();
        nd->getChildPtr(i)->visitNode();
        register_numl.pop();
        int value = register_numl.get();
        if (nd->getChildPtr(i)->getVarTypeObj() != NULL)
            translateType(__int__, nd->getChildPtr(i)->getVarTypeObj()->_varType, value);
        // c_i times the product of the dimensions after it, folded into
        // one constant; the first index goes straight into the sum.
        int stride = 1;
        for (int h = 1; h < n - i; h++)
            stride *= stringToInt((char *)tile[i + 1 + h]);
        if (i == 0)
            emitScaleByConstant(sum, value, stride, value - 1);
        else
        {
            emitScaleByConstant(value, value, stride, value - 1);
            bufferText->addAfter(string_format(add, sum, sum, value));
        }
        if (pushIntType)
            globalType.pop();
    }
    register_numl.increase();
}

// The single-index case of the same thing: `nd[c0]`.
static void emitSingleIndex(NodeToken *nd, bool pushIntType)
{
    if (pushIntType)
        globalType.push(__int__);
    register_numl.duplicate();
    nd->getChildPtr(0)->visitNode();
    register_numl.pop();
    if (nd->getChildPtr(0)->getVarTypeObj() != NULL)
        translateType(__int__, nd->getChildPtr(0)->getVarTypeObj()->_varType, register_numl.get());
    if (pushIntType)
        globalType.pop();
}

// A variable declared `T *p`, as opposed to an array `T p[N]` (whose
// target text carries its dimensions, "@n ..."): indexing it reads the
// address the pointer holds first. Struct member accesses are left out.
static bool isBarePointer(NodeToken *nd)
{
    if (!nd->isPointer || nd->type == TokenUserDefinedVariableMember ||
        nd->type == TokenUserDefinedVariableMemberFunction)
        return false;
    const char *t = nd->getTargetText();
    if (t == NULL || t[0] != '@')
        return true;
    // an array behind a pointer (see parser.cpp's markPointerToArray())
    size_t n = strlen(t);
    return n >= 2 && t[n - 1] == '*' && t[n - 2] == ' ';
}

// After the variable's own address went into `reg`: for an element of a
// bare pointer (`led16[i]` with `external uint16_t *led16;`, or a global
// `uint16_t *buf;`), load the pointer itself. `p[i]` used to index from
// the pointer's own storage, writing over whatever followed it.
static void emitPointerLoad(NodeToken *nd, int reg)
{
    if (nd->children_size() > 0 && isBarePointer(nd))
        bufferText->addAfter(string_format("l32i a%d,a%d,0", reg, reg));
}

// arr[i].field: the index steps over whole structs (_total_size, the
// struct's size), not over the field's type as v->total_size would.
static bool isIndexedMember(NodeToken *nd)
{
    return nd->isPointer && nd->children_size() > 0 &&
           (nd->type == TokenUserDefinedVariableMember || nd->type == TokenUserDefinedVariableMemberFunction);
}

// The bytes one index step moves over.
static int indexStride(NodeToken *nd, varType *v)
{
    return isIndexedMember(nd) ? (int)nd->_total_size : v->total_size;
}

// arr[3], p[2], arr[1].x: a constant index becomes part of the load or
// store instruction's own offset (l32i a2,a6,12) instead of being
// scaled and added at run time. Only a single, non-negative decimal
// index, outside safe_mode (whose check needs the index in a register),
// and only while every component's offset fits its instruction's
// immediate (0..255 bytes, 0..510, 0..1020). *offset gets the byte
// offset from the element's base address.
static bool constantIndexOffset(NodeToken *nd, varType *v, int start, int *offset)
{
    if (safeMode || v == NULL || !nd->isPointer || nd->children_size() != 1 ||
        nd->type == TokenUserDefinedVariableMemberFunction) // its `this` is the base register itself
        return false;
    const char *t = nd->getTargetText();
    if (t != NULL && t[0] == '@' && atoi(t + 1) > 1)
        return false;
    NodeToken *c = nd->getChildPtr(0);
    if (c->_nodetype == changeTypeNode && c->children_size() == 1)
        c = c->getChildPtr(0);
    if (c->_nodetype != numberNode || c->children_size() != 0)
        return false;
    const char *digits = c->getText();
    if (digits == NULL || *digits == 0)
        return false;
    for (const char *d = digits; *d; d++)
        if (*d < '0' || *d > '9')
            return false;
    long k = atol(digits);
    long off = start + k * indexStride(nd, v);
    long o = off;
    for (int i = 0; i < v->size; i++)
    {
        int sz = v->sizes[i];
        long limit = sz == 1 ? 255 : sz == 2 ? 510 : 1020;
        if (o < 0 || o > limit || (sz > 1 && o % sz != 0))
            return false;
        o += sz;
    }
    *offset = (int)off;
    return true;
}

void _visitglobalVariableNode(NodeToken *nd)
{

    // printf("comopiline glmobalvar  %s\n",nd->getTokenText());
    // int r_size = 0;
    // isInFunction = false;
    register_numl.duplicate();
    int foldedStart = 0;
    bool folded = constantIndexOffset(nd, nd->getVarTypeObj(), nd->stack_pos, &foldedStart);
    if (nd->children_size() > 0 && !folded)
    {
        // int r_size = 0;
        vect<char *> tile;
        int nb = 0;
        // string sd = string(nd->getTargetText());
        // if (sd.compare(0, 1, "@") == 0)
        if (strncmp(nd->getTargetText(), (char *)"@", 1) == 0)
        {

            // tile = split(sd, " ");
            str_split(&tile, nd->getTargetText(), (char *)" ");
            sscanf(tile[0], "@%d", &nb);
            // r_size = stringToInt((char *)tile[1].c_str());
        }
        // An index is an int whatever the expression around it (ffloat
        // or float would scale or convert it).
        if (nb > 1)
            emitFlatIndex(nd, tile, true);
        else
            emitSingleIndex(nd, true);
        tile.empty();
        tile.clear();
    }
    varType *v = nd->getVarTypeObj();
    int start = nd->stack_pos;

    if (nd->isPointer)
    {
        // start = nd->stack_pos;
        //  regnum = point_regnum;
    }

    if (folded)
    {
        bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
        start = foldedStart;
    }
    else if (nd->isPointer && nd->children_size() > 0) // leds[g];
    {
        // f=f+number.f;
        if (nd->type == TokenUserDefinedVariableMember or nd->type == TokenUserDefinedVariableMemberFunction)
        {
            bufferText->addAfter(string_format(movi, point_regnum, nd->_total_size));
            bufferText->addAfter(string_format(mull, register_numl.get(), register_numl.get(), point_regnum));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            // addi's third operand is a genuine immediate ("addi a%d,a%d,%d",
            // parser_enum.cpp) -- passing register_numl.get() here (a
            // register *number*, e.g. 15) rendered as a literal "...,15"
            // instead of adding that register's actual runtime value (the
            // index-scaled offset the movi/mull pair above just computed
            // into it). Every arr[i].field read / arr[i].method() call
            // this branch handles resolved to the same fixed address
            // regardless of i as a result. The sibling `v->total_size > 4`
            // branch just below already does this correctly with `add`
            // ("add a%d,a%d,a%d", all three registers) -- matching that.
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else if (v->total_size == 2 || v->total_size == 3 || v->total_size == 5 || v->total_size == 7 || v->total_size == 9)
        {
            // Scale the index in place with a single self-referencing
            // add/addx2/addx4/subx8 (ar=ar+ar / ar=(ar<<1)+ar /
            // ar=(ar<<2)+ar / ar=(ar<<3)-ar -- 2x/3x/5x/7x respectively)
            // instead of movi+mull, then combine with the loaded base
            // exactly like the >4 case below -- one fewer instruction.
            // 4 and 8 have no equally-cheap self-referencing form (see
            // the size==4 case below and asm_encoders.h's addx2/addx4/
            // addx8 comment), so they're deliberately not listed here.
            asmInstruction scaleInstr;
            switch (v->total_size)
            {
            case 2: scaleInstr = add; break;
            case 3: scaleInstr = addx2; break;
            case 5: scaleInstr = addx4; break;
            case 7: scaleInstr = subx8; break;
            default: scaleInstr = addx8; break; // 9
            }
            bufferText->addAfter(string_format(scaleInstr, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else if (v->total_size == 4)
        {
            // ar*4 via two self-doublings -- same instruction count as
            // the movi+mull path just below (4 total either way: two
            // adds + l32r + add vs movi+mull+l32r+add), but avoids the
            // full multiply. Kept as its own case for consistency with
            // the sizes above rather than falling into the general path.
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else if (v->total_size > 4)
        {
            // string tmp=content.l->back();
            // content.l->pop_back();
            bufferText->addAfter(string_format(movi, point_regnum, v->total_size));
            bufferText->addAfter(string_format(mull, register_numl.get(), register_numl.get(), point_regnum));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else
        {
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            for (int i = 0; i < v->total_size; i++)
            {
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
        }
    }
    else
    {
        bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
    }
    bufferText->sp.push(bufferText->get());
    if (nd->asPointer) //(&d)
    {
        // &g.field: the field's offset on top of the struct's address
        if (start == 0)
            bufferText->addAfter(string_format(mov, register_numl.get(), point_regnum));
        else if (start >= -128 && start <= 127)
            bufferText->addAfter(string_format(addi, register_numl.get(), point_regnum, start));
        else
        {
            bufferText->addAfter(string_format(movi, register_numl.get(), start));
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), point_regnum));
        }
        bufferText->sp.push(bufferText->get());
    }
    else if ((nd->children_size() > 0 or !nd->isPointer) && nd->type != TokenUserDefinedVariableMemberFunction) // leds[h] or h h being global)
    {
        // if (nd->target == EOF_TEXTARRAY)
        //  {
        for (int i = 0; i < v->size; i++)
        {
            // bufferText->addAfter(string_format("%s %s%d,%s%d,%d", v->load[i].c_str(), v->reg_name.c_str(), register_numl.get(), v->reg_name.c_str(), point_regnum, start));
            asmInstruction asmInstr = v->load[i];
            // bufferText->addAfter(string_format("%s %s%d,%s%d,%d", asmInstructionsName[asmInstr], getRegType(asmInstr, 0).c_str(), register_numl.get(), getRegType(asmInstr, 1).c_str(), point_regnum, start));
            bufferText->addAfter(string_format(asmInstr, register_numl.get(), point_regnum, start));
            // register_numl--;
            start += v->sizes[i];
            bufferText->sp.push(bufferText->get());
        }
    }
    else if (isBarePointer(nd) && strncmp(nd->getText(), "local_string_", 13) != 0) // `uint16_t *gp;` read as a value: the address it holds (a string literal is its characters)
    {
        bufferText->addAfter(string_format(l32i, register_numl.get(), point_regnum, 0));
        bufferText->sp.push(bufferText->get());
    }
    else // s(leds)
    {
        bufferText->addAfter(string_format(mov, register_numl.get(), point_regnum));
        bufferText->sp.push(bufferText->get());
    }
    // res.f = f;
    // res.header = number.header + h;
    // point_regnum++;
    register_numl.pop();
    //    res.register_numl=register_numl;
    // res.register_numr=register_numr;
    register_numl.decrease();
    /*  YBA 25-02-2025
   if (nd->asPointer or (nd->isPointer)) // && nd->children_size() == 0))
       point_regnum--;
       */
    return;
}
void _visitlocalVariableNode(NodeToken *nd)
{
    // printf("in lcoall\n");

    if (nd->asPointer)
    {
        register_numl.duplicate();
        varType *v = nd->getVarTypeObj();
        int start = nd->stack_pos;
        // //printf("kzlekmze\n");
        // bufferText->addAfter(string_format("l32r a%d,stack", point_regnum));

        // if( if (nd->isPointer && nd->children_size() > 0))

        if (nd->type == TokenUserDefinedVariableMember or nd->type == TokenUserDefinedVariableMemberFunction)
        {
            if (!nd->isPointer)
            {
                bufferText->addAfter(string_format(addi, register_numl.get(), 1, start - (int)(start / 1000) * 1000));
                bufferText->addAfter(string_format(l32i, register_numl.get(), register_numl.get(), (start / 1000)));
            }
            else
            {
                // bufferText->addAfter(string_format("l32i a%d,a1,%d", register_numl.get(),start-(int)(start/1000)*1000));
                asmInstruction asmInstr = v->load[0];
                // bufferText->addAfter(string_format("%s %s%d,%s%d,%d", asmInstructionsName[asmInstr].c_str(), getRegType(asmInstr, 0).c_str(), register_numl.get(), getRegType(asmInstr, 1).c_str(), register_numl.get(), start/1000));
                bufferText->addAfter(string_format(asmInstr, register_numl.get(), 2, start / 1000));
                if (globalType.get() != __ffloat__ && v->_varType != __ffloat__) // see translateFfloatOnce
                    translateType(globalType.get(), v->_varType, register_numl.get());
                // bufferText->addAfter(string_format("l16si a%d,a%d,%d", register_numl.get(),register_numl.get(),start/1000));
            }
        }
        else if (nd->isPointer && nd->children_size() > 0 && isBarePointer(nd))
        {
            // &p[i] with `T *p`: from the address p holds
            bufferText->addAfter(string_format(l32i, register_numl.get(), 1, start));
        }
        else
        {
            bufferText->addAfter(string_format(addi, register_numl.get(), 1, start));
        }
        register_numl.decrease();
        if (nd->isPointer && nd->children_size() > 0)
        {
            register_numl.duplicate();
            nd->getChildPtr(0)->visitNode();
            register_numl.pop();
            // the element size, a struct's included, in one step rather
            // than that many adds; the register below is free here
            emitScaleByConstant(register_numl.get(), register_numl.get(), v->total_size, register_numl.get() - 1);
            bufferText->addAfter(string_format(add, register_numl.get() + 1, register_numl.get() + 1, register_numl.get()));
            register_numl.increase();
        }
        bufferText->sp.push(bufferText->get());
        register_numl.pop();
        register_numl.decrease();
        // //printf("kzlekmze2\n");
        return;
    }
    register_numl.duplicate();
    // if (nd->children_size() > 0)
    //{
    //  number = nd->getChildPtr(0)->visitNode(nd->getChildPtr(0), register_numl, register_numr);
    // }

    // a constant index: in the load's offset (see constantIndexOffset())
    int foldedStart = 0;
    bool folded = constantIndexOffset(nd, nd->getVarTypeObj(), 0, &foldedStart);
    if (nd->children_size() > 0 && !folded)
    {
        globalType.push(__int__);
        register_numl.duplicate();
        nd->getChildPtr(0)->visitNode();
        register_numl.pop();
        globalType.pop();
    }
    varType *v = nd->getVarTypeObj();
    int start = nd->stack_pos;
    uint8_t regnum = 1;
    if (nd->asPointer or (nd->isPointer && nd->children_size() == 0))
        point_regnum++;
    // uint8_t save_reg;
    //  point_regnum++;
    if (nd->isPointer)
    {
        // start = nd->stack_pos;
        regnum = point_regnum;
    }
    if (nd->isPointer)
    {
        int start = nd->stack_pos;

        // bufferText->addAfter(string_format("addi a%d,a1,%d", point_regnum, start));

        if (nd->children_size() == 0)
        {
            if (nd->type == TokenUserDefinedVariableMemberFunction)
                bufferText->addAfter(string_format(addi, register_numl.get(), 1, start));
            else
                bufferText->addAfter(string_format(l32i, register_numl.get(), 1, start));
            // bufferText->addAfter(string_format("mov a%d,a%d", register_numl.get(), point_regnum));
            bufferText->sp.push(bufferText->get());
        }
        else
        {
            bufferText->addAfter(string_format(l32i, point_regnum, 1, start));
            start = folded ? foldedStart : 0;
            if (!folded)
            {
            // Same strength reduction as _visitglobalVariableNode()'s
            // identical case: scale the index in place with a single
            // self-referencing add/addx2/addx4/subx8 instead of
            // v->total_size repeated adds. 4 uses two self-doublings;
            // any other size (1, 6, 8, 10+) keeps the plain repeated-add
            // loop -- no movi+mull path exists in this function to fall
            // back to for a large size.
            if (v->total_size == 2 || v->total_size == 3 || v->total_size == 5 || v->total_size == 7 || v->total_size == 9)
            {
                asmInstruction scaleInstr;
                switch (v->total_size)
                {
                case 2: scaleInstr = add; break;
                case 3: scaleInstr = addx2; break;
                case 5: scaleInstr = addx4; break;
                case 7: scaleInstr = subx8; break;
                default: scaleInstr = addx8; break; // 9
                }
                bufferText->addAfter(string_format(scaleInstr, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
            else if (v->total_size == 4)
            {
                bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
            else
            {
                for (int i = 0; i < v->total_size; i++)
                {
                    bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
                }
            }
            }
            bufferText->sp.push(bufferText->get());
            for (int i = 0; i < v->size; i++)
            {
                // bufferText->addAfter(string_format("%s %s%d,%s%d,%d", v->load[i].c_str(), v->reg_name.c_str(), register_numl.get(), v->reg_name.c_str(), regnum, start));
                asmInstruction asmInstr = v->load[i];
                bufferText->addAfter(string_format(asmInstr, register_numl.get(), point_regnum, start));
                if (globalType.get() != __ffloat__ && v->_varType != __ffloat__) // see translateFfloatOnce
                    translateType(globalType.get(), v->_varType, register_numl.get());
                // register_numl--;
                start += v->sizes[i];
                bufferText->sp.push(bufferText->get());
            }
        }
        if (nd->asPointer or (nd->isPointer && nd->children_size() == 0))
            point_regnum--;
        register_numl.pop();
        register_numl.decrease();
    }
    else
    {
        // printf("jj\n");
        for (int i = 0; i < v->size; i++)
        {
            // bufferText->addAfter(string_format("%s %s%d,%s%d,%d", v->load[i].c_str(), v->reg_name.c_str(), register_numl.get(), v->reg_name.c_str(), regnum, start));
            asmInstruction asmInstr = v->load[i];
            bufferText->addAfter(string_format(asmInstr, register_numl.get(), regnum, start));
            // printf("jj2 :%s\n",string_format("%s %s%d,%s%d,%d", asmInstructionsName[asmInstr].c_str(), getRegType(asmInstr, 0).c_str(), register_numl.get(), getRegType(asmInstr, 1).c_str(), regnum, start).c_str());
            if (globalType.get() != __ffloat__ && v->_varType != __ffloat__) // see translateFfloatOnce
                translateType(globalType.get(), v->_varType, register_numl.get());
            // printf("jj3\n");
            // register_numl--;
            start += v->sizes[i];
            bufferText->sp.push(bufferText->get());
            // printf("jj4\n");
        }
        register_numl.pop();
        // printf("jj5\n");
        register_numl.decrease();
        // printf("jj6\n");

        return;
    }
}

void _visitlocalVariableNodeAsRegister(NodeToken *nd)
{
    if (nd->getVarTypeObj()->_varType == __float__)
        bufferText->addAfter(string_format(wfr, register_numl.get(), nd->target));
    else
        bufferText->addAfter(string_format(movr, register_numl.get(), nd->target));
    bufferText->sp.push(bufferText->get());
    register_numl.decrease();
}
void _visitblockStatementNode(NodeToken *nd)
{
    register_numr.clear();
    register_numl.clear();
    register_numl.push(15);
    register_numr.push(15);

    register_numl.push(15);
    register_numr.push(15);
    for (int i = 0; i < nd->children_size(); i++)
    {

        nd->getChildPtr(i)->visitNode();
        // f = f + g.f;
    }
    // nd->clear();
}
// void _visitdefFunctionNode(NodeToken *nd){}
void _visitdefFunctionNode(NodeToken *nd)
{
    // printf("compiling %s\n", nd->getText());
    bufferText = &content;
    isStructFunction = false;
    if (nd->type == TokenUserDefinedVariableMemberFunction)
        isStructFunction = true;
    {
        int top = isStructFunction ? 2 : 1; // a method's `this`: a2
        highestRegisterLocal(nd, &top);
        functionFloor = top + 1;
        registerFloor = functionFloor;
    }
    header.addAfter(string_format(".global @_%s", nd->getText()));
   //remove this becuase not needed anymore
    // if (!isStructFunction)
   //     header.addAfter(string_format(".global @__%s", nd->getText()));
    // string variables = "";

    // Pure metadata, not part of the disabled wrapper mechanism below --
    // createBinaryHeader()'s function_declaration encoder (asm_parser.cpp)
    // unconditionally reads the header line right after this function's
    // own ".global @_NAME" as its args_num/variables descriptor. Without
    // this ".var" line, that encoder silently reads whatever unrelated
    // header line happens to come next instead (the next function's own
    // ".global", an external's own reservation label, ...), corrupting
    // both fields: args_num always decodes to 0 (sscanf() finds no
    // leading digit in that text and silently leaves it at its
    // zero-initialized default) and variables holds a stray copy of that
    // neighboring line's own name text. Re-enabled on its own, still
    // disabled below, since it doesn't emit any of the wrapper's actual
    // marshaling code, entry/call8/retw.n included. Restoring this made
    // every record's own `variables` field digit-led again (its real "N
    // size..." descriptor), which is exactly what asm_execute.cpp's
    // isWrapperRecord() used to read as "this is a wrapper record" --
    // see its own comment for why it's now hardcoded to always return
    // false instead, alongside this change.
    if (!isStructFunction)
    {
        char *variables = NULL;
        for (int i = 0; i < nd->getChildPtr(1)->children_size(); i++)
        {

           variables = str_concat("%s %d", variables, nd->getChildPtr(1)->getChildPtr(i)->getVarTypeObj()->total_size);
        }
        if (variables == NULL)
            header.addAfter(string_format(".var %d", nd->getChildPtr(1)->children_size()));
        else
            header.addAfter(string_format(".var %d%s", nd->getChildPtr(1)->children_size(), variables));
    if(variables!=NULL)
    free(variables);

    }

    /*
    if (nd->getChildPtr(1)->children_size() > -1)
    {
        header.addAfter(string_format("@_stack__%s:", nd->getText()));
        header.addAfter(string_format(bytes, (nd->getChildPtr(1)->children_size() + 1) * 4));
    }
    if (!isStructFunction)
    {
        bufferText->addAfter(string_format("@__%s:", nd->getText()));

        NodeToken *variaToken = nd->getChildPtr(1);
        if (variaToken->children_size() > 0)
        {
            bufferText->addAfter(string_format(entry, ((nd->stack_pos) / 8 + 1) * 8 + 16 + _STACK_SIZE)); // ((nd->stack_pos) / 8 + 1) * 8+20)
            bufferText->addAfter(string_format("l32r a9,@_stack__%s", nd->getText()));
        }
        for (int k = 0; k < variaToken->children_size(); k++)
        {
            // int start = variaToken->getChildPtr(k)->stack_pos;

            // printf("ee p\r\n");
            int start = variaToken->getChildPtr(k)->stack_pos;
            if (start < _STACK_SIZE)
                start = _STACK_SIZE;
            for (int j = 0; j < variaToken->getChildPtr(k)->getVarTypeObj()->size; j++)
            {
                asmInstruction asmInstr = variaToken->getChildPtr(k)->getVarTypeObj()->load[0];
                bufferText->addAfter(string_format(asmInstr, k + 10, 9, start - _STACK_SIZE)); // point_regnum
                                                                                               // asmInstruction asmInstr = variaToken->getChildPtr(k)->getVarTypeObj()->store[0];
                //                   bufferText->addAfter(string_format("%s %s%d,%s9,%d", asmInstructionsName[asmInstr].c_str(), getRegType(asmInstr, 0).c_str(), k+10,getRegType(asmInstr, 1).c_str(), start));
                start += variaToken->getChildPtr(k)->getVarTypeObj()->sizes[j];
            }
            //}
        }
        if (variaToken->children_size() > 0)
        {
            bufferText->addAfter(string_format(call8, nd->getText()));
            bufferText->addAfter(asmInstructionsName[retw]);
        }
    }
    */

    bufferText->addAfter(string_format(arrobase_label, nd->getText()));
    // bufferText->addAfter(string_format(entry, ((nd->stack_pos) / 8 + 1) * 8 + 16 + _STACK_SIZE)); // ((nd->stack_pos) / 8 + 1) * 8+20)
    // 32 bytes above the locals, not 16: the windowed ABI's overflow
    // handler stores the caller's a0..a3 in the frame's top 16 bytes and,
    // since every call made from here is a call8, this frame's own a4..a7
    // in the 16 below those. With only 16 reserved, the last locals
    // shared that second area and were overwritten as soon as a call
    // chain got deeper than the register window -- a recursive function
    // keeping a value in a stack local across its own recursive call
    // returned garbage past a depth of about six. Keep _FRAME_RESERVED in
    // sync with _visitdefInputArgumentsNode()'s `stek` and with
    // optimize.cpp's preserveAcrossCalls().
    bufferText->addAfter(string_format(entry, ((nd->stack_pos) / 8 + 1) * 8 + _FRAME_RESERVED));
#if _TRIGGER == 0
    int sav = 9;
    bufferText->addAfterNoDouble(string_format("l32r a%d,@_stack_%s", sav, nd->getText()));
#endif
    if (saveReg)
    {

        bufferText->addAfter(string_format(ssi, 15, 1, 16));
        bufferText->addAfter(string_format(ssi, 15, 1, 20));
        bufferText->addAfter(string_format(ssi, 13, 1, 24));
    }
    if (saveRegAbs)
    {
        bufferText->addAfter(string_format(s32i, 15, 1, 16));
        bufferText->addAfter(string_format(s32i, 14, 1, 20));
        bufferText->addAfter(string_format(s32i, 13, 1, 24));
    }
    for (int i = 1; i < nd->children_size(); i++)
    {

        nd->getChildPtr(i)->visitNode();
        // f = f + g.f;
        // h = h + g.header;
    }

    if (saveReg)
    {
        bufferText->addAfter(string_format(lsi, 15, 1, 16));
        bufferText->addAfter(string_format(lsi, 15, 1, 20));
        bufferText->addAfter(string_format(lsi, 13, 1, 24));
    }
    if (saveRegAbs)
    {

        bufferText->addAfter(string_format(l32i, 15, 1, 16));
        bufferText->addAfter(string_format(l32i, 14, 1, 20));
        bufferText->addAfter(string_format(l32i, 13, 1, 24));
        // bufferText->addAfter("l32i a13,a1,24");
    }
    bufferText->addAfter(asmInstructionsName[retw]);

    isStructFunction = false;
    bufferText = &footer;
}
void _visitstatementNode(NodeToken *nd)
{
    point_regnum = 5;
    registerFloor = functionFloor;
    if (nd->children_size() == 0 && nd->stack_pos != 0)
        statementLine = nd->stack_pos; // see parseStatement()
    // printf("visit statement\n");
    register_numr.clear();
    register_numl.clear();
    register_numl.push(15);
    register_numr.push(15);

    register_numl.push(15);
    register_numr.push(15);
    for (int i = 0; i < nd->children_size(); i++)
    {

        register_numl.duplicate();
        nd->getChildPtr(i)->visitNode();
        register_numl.pop();
    }
    // nd->clear();
    // printf("end statement\n");
    //_node_token_stack.clear();
}
void _visitprogramNode(NodeToken *nd)
{
    //
    // printf("visit program\n");
    point_regnum = 5;
    functionFloor = registerFloor = 2; // a new compile
    statementLine = 0;

    // content.clear();
    // header.clear();
    content.begin();
    header.begin();
    footer.begin();

    header.addBefore(string_format(arrobase_label, _handle_));
    header.addBefore(string_format(bytes, 4));
    // Globals go right after _handle_. addBefore() leaves the cursor on
    // the header's old first line, which with per-function compile is the
    // first function's ".global" -- inserting after it would separate it
    // from its ".var" line, which createBinaryHeader() reads as i + 1.
    header.putIteratorAtPos(1);

    register_numr.clear();
    register_numl.clear();
    register_numl.push(15);
    register_numr.push(15);
    bufferText = &footer;
    for (int i = 0; i < nd->children_size(); i++)
    {

#ifndef __MEM_PARSER
        if (nd->getChildPtr(i)->_nodetype != defFunctionNode && nd->getChildPtr(i)->_nodetype != defAsmFunctionNode)
        {
#endif
            nd->getChildPtr(i)->visitNode();
#ifndef __MEM_PARSER
        } // NEW
#endif
    }

    // footer.addAfter("retw.n");

    if (footer.size() > 1)
    {
        header.addAfter(".global @__footer");
        footer.addAfter(asmInstructionsName[retw]);
        footer.begin();

        footer.addBefore(string_format(entry, 144));
        footer.begin();
        footer.addBefore(string_format(arrobase_label, "_footer"));
    }
    if (addffloatdivision)
        header.addAfter(" .global @___ffdiv(num|num)"); // its code: appendFfloatDivision()
    if (addintpower) // (their code: appendPowers())
        header.addAfter(" .global @___pow(num|num)");
    if (addfloatpower)
        header.addAfter(" .global @___powf(num|num)");
    if (addffloatpower)
        header.addAfter(" .global @___ffpow(num|num)");
    if (addfloatdivision)
    {
        header.addAfter(" .global @___div(d|d)");
       // header.addAfter("@_stack___div(d|d):");
       // header.addAfter(".bytes 12");
        content.end();
        for (int i = 0; i < _div_size; i++)
        {
            // Use the const char* overload -- it mallocs its own copy
            // before storing it, unlike addAfter(char*), which takes
            // ownership of (and may later free()) whatever pointer it's
            // given. _div[i] points into static, non-heap storage.
            content.addAfter(_div[i]);
        }
        // (this script's: the next one gets it only if it divides too. It
        // stayed set, and every script compiled after one that divided
        // floats carried the 117 bytes of ___div, used or not.)
        addfloatdivision = false;
    }
}

void _visitassignementNode(NodeToken *nd)
{
    // printf("entre assignemen\n") ;
    point_regnum = 5; // YBA 25-02-2025
    bufferText->sp.clear();
    bufferText->sp.push(bufferText->get());
    register_numl.duplicate();

    // `float *f = fl + 2;`: the value is f's address, an int, not a float
    bool pointerValue = nd->children_size() > 1 && steppedAsPointer(nd->getChildPtr(0)) &&
                        nd->getChildPtr(0)->type != TokenUserDefinedVariableMemberFunction;
    if (nd->children_size() > 1)
        globalType.push(pointerValue ? __int__ : nd->getChildPtr(0)->getVarTypeObj()->_varType);

    if (nd->children_size() > 1)
    {
        // an indexed destination's address is in a6 while the value is
        // computed (see below): the value's temporaries stay above it
        if (nd->getChildPtr(0)->children_size() > 0 && registerFloor < 7)
            registerFloor = 7;
        register_numl.duplicate();
        nd->getChildPtr(1)->visitNode();
        register_numl.pop();
        registerFloor = functionFloor;

        if (nd->getChildPtr(1)->getVarTypeObj() != NULL && !pointerValue)
        {

            translateType(globalType.get(), nd->getChildPtr(1)->getVarTypeObj()->_varType, register_numl.get());
            // printf("retour on push\n") ;
            // }
        }

        bufferText->sp.pop();
        bufferText->sp.push(bufferText->get());

        // An indexed destination (`arr[i] = ...`) gets its address
        // computed into a6/a7 by code the store visitor inserts at the
        // position found underneath the value's own position(s) -- one
        // per stored component (3 for a CRGB). For a plain right-hand
        // side that is the statement's start, saved first thing above.
        // But every array read in the right-hand side leaves a position
        // of its own in between (just before its load instruction), and
        // the address code then lands there, in the middle of the
        // expression, using a15 downward as scratch like any other
        // statement would: in `q[i] = (9 + wave[k] / 40) * 127;` it
        // overwrote the 9 waiting in a15. Drop whatever sits between the
        // statement's start and the value's positions so the address is
        // always computed first, before any temporary is live.
        NodeToken *dest = nd->getChildPtr(0);
        if (dest->children_size() > 0 && dest->getVarTypeObj() != NULL)
        {
            int components = dest->getVarTypeObj()->size;
            if (components < 1)
                components = 1;
            int depth = bufferText->sp._stack.size();
            if (depth > components + 1)
            {
                int statementStart = bufferText->sp.front();
                vect<int> keep;
                for (int k = depth - components; k < depth; k++)
                    keep.push_back(bufferText->sp._stack[k]);
                bufferText->sp.clear();
                bufferText->sp.push(statementStart);
                for (int k = 0; k < keep.size(); k++)
                    bufferText->sp.push(keep[k]);
            }
        }

        point_regnum++;
    }
    register_numl.duplicate();
    nd->getChildPtr(0)->visitNode();
    register_numl.pop();

    register_numl.pop();
    bufferText->sp.pop();
    globalType.pop();
    // clearNodeToken(nd); // new
    // nd->clear();
    register_numl.clear();
    register_numl.push(15);
    register_numl.push(15);

    register_numr.clear();
    register_numr.push(15);
    register_numr.push(15);
}

// Ported from upstream ESPLiveScript (v1, NodeToken.h's isBranchImmediate()/
// valBranchImmediate()): Xtensa's BccI branch-immediate instructions
// (BLTI/BEQI/BGEI/BNEI) don't take an arbitrary immediate -- only 16
// specific values, the "B4CONST" table {-1,1,2,3,4,5,6,7,8,10,12,16,32,
// 64,128,256}, each identified by its table index (0-15), which is what
// actually gets encoded (see asm_encoders.h's bin_blti/bin_bgei and
// op_blti's l0_15 operand). _visitcomparatorNode() below uses these to
// fold `if (x < 5)`-style comparisons against one of these 16 values
// straight into a single branch instruction instead of a movi
// (loading the constant into a register) followed by a register-register
// branch.
//
// `inverse` supports `>`/`<=`, which Xtensa has no direct immediate form
// for -- `x > 9` becomes `x >= 10` (BGEI) and `x <= 9` becomes `x < 10`
// (BLTI) by incrementing the constant first, so eligibility has to be
// checked against `val + 1` being in the table instead of `val` itself;
// the 14 values here are exactly the regular table's values minus 1.
// (Table index 0, value -1, is never reachable through either path --
// nothing here ever calls this with val <= 0.)
static bool isBranchImmediate(int val, bool inverse)
{
    if (!inverse)
    {
        switch (val)
        {
        case 1:
        case 2:
        case 3:
        case 4:
        case 5:
        case 6:
        case 7:
        case 8:
        case 10:
        case 12:
        case 16:
        case 32:
        case 64:
        case 128:
        case 256:
            return true;
        default:
            return false;
        }
    }
    else
    {
        switch (val)
        {
        case 1:
        case 2:
        case 3:
        case 4:
        case 5:
        case 6:
        case 7:
        case 9:
        case 11:
        case 15:
        case 31:
        case 63:
        case 127:
        case 255:
            return true;
        default:
            return false;
        }
    }
}

// Maps a value already confirmed eligible via isBranchImmediate(val, false)
// to its B4CONST table index (what the instruction text/encoder actually
// need -- see the comment above). Caller must have already incremented
// `val` if this follows an isBranchImmediate(..., true) (inverse) check.
//
// v1's own version of this table has a real bug worth noting, not
// repeating here: its case 256 returns 14 -- the same index as 128,
// so encoding a comparison against the literal 256 would have silently
// compared against 128 instead. 256 correctly maps to index 15 below.
static int valBranchImmediate(int val)
{
    switch (val)
    {
    case 1:
        return 1;
    case 2:
        return 2;
    case 3:
        return 3;
    case 4:
        return 4;
    case 5:
        return 5;
    case 6:
        return 6;
    case 7:
        return 7;
    case 8:
        return 8;
    case 10:
        return 9;
    case 12:
        return 10;
    case 16:
        return 11;
    case 32:
        return 12;
    case 64:
        return 13;
    case 128:
        return 14;
    case 256:
        return 15;
    default:
        // Unreachable if isBranchImmediate() was checked first, as every
        // call site below does.
        return 0;
    }
}

// A branch on register reg against the constant f. Unsigned (add is "u"),
// the table is the same from 2 up: bltui/bgeui. It has no 1, but u < 1 and
// u >= 1 are u == 0 and u != 0. Without this `uint32_t a; a > 5` was a
// signed comparison, false from 2^31 up.
static char *immediateBranch(asmInstruction op, const char *add, int reg, int f, const char *label, const char *suffix)
{
    if (add[0] == 'u' && (op == blti || op == bgei))
    {
        if (f == 1)
            return string_format(op == blti ? "beqz a%d,%s%s" : "bnez a%d,%s%s", reg, label, suffix);
        op = op == blti ? bltui : bgeui;
    }
    return string_format(op, reg, valBranchImmediate(f), label, suffix);
}

// True if `nd` (a comparatorNode's RHS operand -- always a changeTypeNode
// wrapper, see parser.cpp's parseExprConditionnal()) is nothing more than
// a bare integer literal, e.g. `5` in `x < 5` -- not `x < y` or
// `x < (y+1)`. Only that shape can become a branch-immediate: the actual
// value has to be known at compile time, and the wrapper must have
// exactly the one child parseExprConditionnal() gives a bare literal
// (parseExpr()'s own operator loop never ran, so nothing else got added).
static bool isLiteralIntOperand(NodeToken *changeTypeWrapper)
{
    // In an ffloat comparison the literal is a fixed-point constant, not
    // the raw value an immediate branch would compare against.
    if (changeTypeWrapper->_vartype == __ffloat__)
        return false;
    return changeTypeWrapper->children_size() == 1 &&
           changeTypeWrapper->getChildPtr(0)->_nodetype == numberNode &&
           changeTypeWrapper->getChildPtr(0)->_vartype != __float__;
}

// Emits the branch for one comparison `nd` (a testNode): to
// `target`_end when it is false -- or, for a long body (totalSize), into
// `target`_if when it is true and `j target_end` otherwise.
static void emitTestBranch(NodeToken *nd, int totalSize, const char *target)
{
    int numl = register_numl.get();
    nd->_total_size = totalSize;
    nd->addTargetText(target);
    ffloatComparison(nd);
    truthSides(nd);
    if (nd->getChildPtr(0)->_vartype == __float__)
        nd->getChildPtr(1)->_vartype = __float__;
    if (nd->getChildPtr(1)->_vartype == __float__)
        nd->getChildPtr(0)->_vartype = __float__;
    // register_numl.duplicate();
    char *_add = NULL;
    if (nd->getChildPtr(0)->_vartype == __uint32_t__ || nd->getChildPtr(1)->_vartype == __uint32_t__)
        _add = str_concat("%s%s", _add, "u");
    else
        _add = str_concat("%s%s", _add, "");
    nd->getChildPtr(0)->visitNode();
    // register_numl.pop();

    int leftl = register_numl.get();

    // register_numl.duplicate();
    // Real _texts index of whatever nd->getChildPtr(1)->visitNode() is
    // about to emit (its movi, for the literal-int case the immediate-
    // branch path below cares about) -- captured *before* the visit,
    // via currentPos()+1 (the position the *next* addAfter() will land
    // on). This survives _visitifNode/_visitforNode later rewinding
    // bufferText's iterator to splice the condition in before an
    // already-generated body: unlike bufferText->get() (an insert
    // counter that keeps climbing across such a rewind without tracking
    // _it's real position), currentPos() always matches _it's actual
    // location (see its comment in stackfunctions.h).
    int rhsPos = bufferText->currentPos() + 1;
    nd->getChildPtr(1)->visitNode();
    // register_numl.pop();

    //////printf("compare %s %s\n",tokenNames[nd->_token->type ].c_str(),nd->_token->text.c_str());
    asmInstruction compop;
    asmInstruction compo2;
    // to compose
    int h;

    if (nd->getChildPtr(1)->_vartype == __float__)
    {

        if (nd->_total_size > 116)
        {
            switch (nd->type)
            {
            case TokenLessThan:
                compop = olts; //"olt.s"; // greater or equal
                //                                h = numl;
                // numl = leftl;
                //  leftl = h;
                //  bufferText->addAfter( string_format("%s_end:\n",nd->target.c_str()));
                compo2 = bt; //"bt";
                break;
            case TokenDoubleEqual:
                compop = oeqs; //"oeq.s"; // not equal
                compo2 = bt;   //"bt";
                break;
            case TokenNotEqual:
                compop = oeqs; // "oeq.s"; // equal
                compo2 = bf;   //"bf";
                break;
            case TokenMoreOrEqualThan:
                compop = oles; //"ole.s"; // less then
                h = numl;
                numl = leftl;
                leftl = h;
                compo2 = bt; // "bt";

                break;
            case TokenMoreThan:
                compop = olts; //"olt.s"; // not equal
                h = numl;
                numl = leftl;
                leftl = h;
                compo2 = bt; // "bt";
                break;
            case TokenLessOrEqualThan:
                compop = oles; //"ole.s"; // not equal
                compo2 = bt;   //"bt";
                break;
            default:
                compop = oles; //"ole.s"; // not equal
                compo2 = bt;   //"bt";
                break;
            }
            bufferText->addAfter(string_format(compop, numl, leftl));
            bufferText->addAfter(string_format(compo2, nd->getTargetText(), "_if"));
            bufferText->addAfter(string_format("j %s_end", nd->getTargetText()));
            bufferText->addAfter(string_format("%s_if:", nd->getTargetText()));
            register_numl.increase();
        }
        else
        {
            switch (nd->type)
            {
            case TokenLessThan:
                compop = olts; //"olt.s"; // greater or equal
                //  bufferText->addAfter( string_format("%s_end:\n",nd->target.c_str()));
                compo2 = bf; //"bf";
                break;
            case TokenDoubleEqual:
                compop = oeqs; //"oeq.s"; // not equal
                compo2 = bf;   //"bf";
                break;
            case TokenNotEqual:
                compop = oeqs; //"oeq.s"; // equal
                compo2 = bt;   //"bt";
                break;
            case TokenMoreOrEqualThan:
                compop = oles; //"ole.s"; // less then
                h = numl;
                numl = leftl;
                leftl = h;
                compo2 = bf; //"bf";
                break;
            case TokenMoreThan:
                compop = olts; //"olt.s"; // not equal
                h = numl;
                numl = leftl;
                leftl = h;
                compo2 = bf; //"bf";
                break;
            case TokenLessOrEqualThan:
                compop = oles; //"ole.s"; // not equal
                compo2 = bf;   //"bf";

                // compo2="bt";
                break;
            default:
                compop = oles; //"ole.s"; // not equal
                compo2 = bf;   //"bf";-
                break;
            }
            bufferText->addAfter(string_format(compop, numl, leftl));
            bufferText->addAfter(string_format(compo2, nd->getTargetText(), "_end"));
            // bufferText->addAfter(string_format("%s a%d,a%d,%s_end", compop.c_str(), numl, leftl, nd->getTargetText()));

            // bufferText->addAfter(_compare.back()+1,string_format("j %s_end", nd->target.c_str()));
            // bufferText->addAfter(_compare.back()+2,string_format("%s_if:", nd->target.c_str()));
            register_numl.increase();
        }
    }
    else
    {
        // Ported from upstream ESPLiveScript's isBranchImmediate()-guarded
        // codegen (see the comment on isBranchImmediate() above): if the
        // RHS is a bare literal in Xtensa's B4CONST table, fold the
        // comparison straight into a single blti/beqi/bgei/bnei instead
        // of the movi-then-register-branch pair below. `>`/`<=` go
        // through the "inverse" (val+1) eligibility check and increment
        // `f` to their `>=`/`<` equivalent first, since Xtensa has no
        // direct immediate form for strict-greater/less-or-equal.
        //
        // Each case that qualifies sets `leftl` to whichever of
        // numl/leftl the *first* (LHS) operand's register actually ended
        // up in -- necessary since which of the two held it (and
        // whether the regular, non-immediate form below needs a swap or
        // not) differs per case/block; the immediate form always reads
        // its one register operand from `leftl`.
        bool immediate = false;
        int f = 0;
        if (isLiteralIntOperand(nd->getChildPtr(1)))
        {
            f = stringToInt(nd->getChildPtr(1)->getChildPtr(0)->getText());
        }

        if (nd->_total_size > 127)
        {
            // Long form: branch *into* the body when the condition holds,
            // then `j _end` over it -- so the branch tests the condition
            // itself, unlike the short form below, which branches past the
            // body when it fails. `==` and `!=` had the short form's
            // inverted mnemonics here, so `if (a != 1)` with a long body
            // ran the body exactly when a == 1.
            if (isLiteralIntOperand(nd->getChildPtr(1)))
            {
                switch (nd->type)
                {
                case TokenLessThan:
                    if (isBranchImmediate(f, false))
                    {
                        compop = blti;
                        leftl = numl;
                        immediate = true;
                    }
                    break;
                case TokenDoubleEqual:
                    if (isBranchImmediate(f, false))
                    {
                        compop = beqi;
                        leftl = numl;
                        immediate = true;
                    }
                    break;
                case TokenNotEqual:
                    if (isBranchImmediate(f, false))
                    {
                        compop = bnei;
                        leftl = numl;
                        immediate = true;
                    }
                    break;
                case TokenMoreOrEqualThan:
                    if (isBranchImmediate(f, false))
                    {
                        compop = bgei;
                        leftl = numl;
                        immediate = true;
                    }
                    break;
                case TokenMoreThan:
                    if (isBranchImmediate(f, true))
                    {
                        compop = bgei;
                        leftl = numl;
                        f++;
                        immediate = true;
                    }
                    break;
                case TokenLessOrEqualThan:
                    if (isBranchImmediate(f, true))
                    {
                        compop = blti;
                        leftl = numl;
                        f++;
                        immediate = true;
                    }
                    break;
                default:
                    break;
                }
            }
            if (!immediate)
            {
                switch (nd->type)
                {
                case TokenLessThan:
                    compop = blt; //"blt"; // greater or equal
                    //  bufferText->addAfter( string_format("%s_end:\n",nd->target.c_str()));
                    break;
                case TokenDoubleEqual:
                    compop = beq; //"beq"; // not equal
                    break;
                case TokenNotEqual:
                    compop = bne; //"bne"; // equal
                    break;
                case TokenMoreOrEqualThan:
                    compop = bge; //"bge"; // less then
                    break;
                case TokenMoreThan:
                    compop = blt; //"blt"; // not equal
                    h = numl;
                    numl = leftl;
                    leftl = h;
                    break;
                case TokenLessOrEqualThan:
                    compop = bge; //"bge"; // not equal
                    h = numl;
                    numl = leftl;
                    leftl = h;
                    break;
                default:
                    compop = bge;
                    break;
                }
                bufferText->addAfter(string_format(compop, branchSuffix(compop, _add), numl, leftl, nd->getTargetText(), "_if"));
            }
            else
            {
                // The RHS's own codegen (nd->getChildPtr(1)->visitNode()
                // above) already emitted the movi that loaded it into a
                // register the immediate form doesn't need -- blank it
                // by its captured real position (rhsPos), not
                // blankCurrent()'s hardcoded "last element of _texts":
                // _visitifNode/_visitforNode may have already rewound
                // bufferText's iterator to splice this condition in
                // before an already-generated body, in which case the
                // true last element is somewhere inside that body, not
                // the RHS's own movi.
                bufferText->replaceText(rhsPos, " ");
                bufferText->addAfter(immediateBranch(compop, _add, leftl, f, nd->getTargetText(), "_if"));
            }
            bufferText->addAfter(string_format("j %s_end", nd->getTargetText()));
            bufferText->addAfter(string_format("%s_if:", nd->getTargetText()));

            register_numl.increase();
        }
        else
        {
            if (isLiteralIntOperand(nd->getChildPtr(1)))
            {
                switch (nd->type)
                {
                case TokenLessThan:
                    if (isBranchImmediate(f, false))
                    {
                        compop = bgei;
                        h = numl;
                        numl = leftl;
                        leftl = h;
                        immediate = true;
                    }
                    break;
                case TokenDoubleEqual:
                    if (isBranchImmediate(f, false))
                    {
                        compop = bnei;
                        leftl = numl;
                        immediate = true;
                    }
                    break;
                case TokenNotEqual:
                    if (isBranchImmediate(f, false))
                    {
                        compop = beqi;
                        leftl = numl;
                        immediate = true;
                    }
                    break;
                case TokenMoreOrEqualThan:
                    if (isBranchImmediate(f, false))
                    {
                        compop = blti;
                        h = numl;
                        numl = leftl;
                        leftl = h;
                        immediate = true;
                    }
                    break;
                case TokenMoreThan:
                    if (isBranchImmediate(f, true))
                    {
                        compop = blti;
                        h = numl;
                        numl = leftl;
                        leftl = h;
                        f++;
                        immediate = true;
                    }
                    break;
                case TokenLessOrEqualThan:
                    if (isBranchImmediate(f, true))
                    {
                        compop = bgei;
                        h = numl;
                        numl = leftl;
                        leftl = h;
                        f++;
                        immediate = true;
                    }
                    break;
                default:
                    break;
                }
            }
            if (!immediate)
            {
                switch (nd->type)
                {
                case TokenLessThan:
                    compop = bge; //"bge"; // greater or equal blt
                    //  bufferText->addAfter( string_format("%s_end:\n",nd->target.c_str()));
                    break;
                case TokenDoubleEqual:
                    compop = bne; //"bne"; // not equal beq
                    break;
                case TokenNotEqual:
                    compop = beq; //"beq"; // equal
                    break;
                case TokenMoreOrEqualThan:
                    compop = blt; //"blt"; // less then
                    break;
                case TokenMoreThan:
                    compop = bge; //"bge"; // not equal
                    h = numl;
                    numl = leftl;
                    leftl = h;
                    break;
                case TokenLessOrEqualThan:
                    compop = blt; //"blt"; // not equal
                    h = numl;
                    numl = leftl;
                    leftl = h;
                    break;
                default:
                    compop = bge;
                    break;
                }
                bufferText->addAfter(string_format(compop, branchSuffix(compop, _add), numl, leftl, nd->getTargetText(), "_end"));
                // bufferText->addAfter(_compare.back()+1,string_format("j %s_end", nd->target.c_str()));
                // bufferText->addAfter(_compare.back()+2,string_format("%s_if:", nd->target.c_str()));
               // free(_add);
            }
            else
            {
                // See the "_if" block's identical comment above -- rhsPos
                // (not blankCurrent()) is what correctly survives a prior
                // iterator rewind.
                bufferText->replaceText(rhsPos, " ");
                bufferText->addAfter(immediateBranch(compop, _add, leftl, f, nd->getTargetText(), "_end"));
            }
            register_numl.increase();
        }
    }
    // printf("out comparator\n");
    if(_add!=NULL)
    free(_add);
}

// The "u" of an unsigned comparison: blt/bge have bltu/bgeu, but beq/bne
// compare bits, signed or not, and Xtensa has no bequ/bneu ("Opcode bneu not
// found" for `if (rand(4) == 0)`, rand returning a uint32_t).
static const char *branchSuffix(asmInstruction op, const char *add)
{
    if (op == beq || op == bne)
        return "";
    return add;
}

// A comparison, or comparisons joined by && (TokenKeywordAnd): each
// side then is 0 or 1, so evaluating them as branches one by one gives
// the same result as and-ing their values.
static bool isTestChain(NodeToken *nd)
{
    if (nd == NULL)
        return false;
    if (nd->_nodetype == testNode)
        return true;
    return nd->_nodetype == binOpNode && nd->type == TokenKeywordAnd && nd->children_size() == 2 &&
           isTestChain(nd->getChildPtr(0)) && isTestChain(nd->getChildPtr(1));
}

// Branches to `target`_end as soon as one comparison of the chain fails.
static void emitTestChain(NodeToken *nd, const char *target)
{
    if (nd->_nodetype != testNode)
    {
        emitTestChain(nd->getChildPtr(0), target);
        emitTestChain(nd->getChildPtr(1), target);
        return;
    }
    register_numl.duplicate();
    emitTestBranch(nd, 0, target);
    register_numl.pop();
}

void _visitcomparatorNode(NodeToken *nd)
{
    // printf("in comparator\n");
    int numl = register_numl.get();

    if (isTestChain(nd->getChildPtr(0)) && nd->getChildPtr(0)->_nodetype != testNode)
    {
        // `a < b && c <= d && ...`: one branch to _end per comparison,
        // the later ones skipped once one fails -- C's short-circuit
        // evaluation, instead of computing every comparison as 0/1 and
        // and-ing the results (seen in Mandelbrot's
        // `while (iter < maxIterations && x2 + y2 <= 4)`). The assembler
        // relaxes any branch that cannot reach.
        emitTestChain(nd->getChildPtr(0), nd->getTargetText());
        register_numl.increase();
        return;
    }
    if (nd->getChildPtr(0)->_nodetype != testNode)
    {
        // on va tester si on est >0;
        nd->getChildPtr(0)->visitNode();
        if (nd->_total_size > 116)
        {
            bufferText->addAfter(string_format("bnez a%d,%s_if", numl, nd->parent->getTargetText()));
            bufferText->addAfter(string_format("j %s_end", nd->parent->getTargetText()));
            bufferText->addAfter(string_format("%s_if:", nd->parent->getTargetText()));
            register_numl.increase();
        }
        else
        {
            bufferText->addAfter(string_format("beqz a%d,%s_end", numl, nd->parent->getTargetText()));
            // bufferText->addAfter(_compare.back()+1,string_format("j %s_end", nd->target.c_str()));
            // bufferText->addAfter(_compare.back()+2,string_format("%s_if:", nd->target.c_str()));
            register_numl.increase();
        }

        return;
    }
    emitTestBranch(nd->getChildPtr(0), nd->_total_size, nd->getTargetText());
}

// Set by _visitCallFunctionTemplate() when it spilled a10 -- an outer
// expression's temporary, once they have counted down that far -- which
// can only be filled back once the caller has read the result out of it
// (see emitPendingResultFill()).
static bool resultFillPending = false;

static void emitPendingResultFill()
{
    if (!resultFillPending)
        return;
    resultFillPending = false;
    bufferText->addAfter("fill a10");
    bufferText->sp.pop();
    bufferText->sp.push(bufferText->get());
}

void _visitcallFunctionNode(NodeToken *nd)
{
    // printf("compiling  call function %s\n", nd->getTokenText());
    // NodeToken *t = nd; // cntx.findFunction(nd->_token);
    NodeToken *func = nd;
    if (func->getChildPtr(1)->children_size() >= _TRIGGER)
    {
        /*
        //  printf("token type %d\r\n",nd->_link->getChildAtPos(0)->_token->_vartype->_varType);
        // printf("we ar ehere\n");
        if (t == NULL)
        {
            return;
        }

        // if(t->getChildAtPos(1)->children_size()<1)
        // return;point_regnum
        int save = 9; // point_regnum;
                      // bufferText->addAfterNoDouble(string_format("l32r a%d,@_stack_%s", save,nd->getTokenText())); // point_regnum
        if (func->getChildAtPos(1)->children_size() == 0 and t->type == TokenUserDefinedVariableMemberFunction)
        {
            bufferText->addAfter(bufferText->sp.pop(), string_format("mov a10,a2"));
        }
        for (int i = 0; i < func->getChildAtPos(1)->children_size(); i++)
        {
            // printf("calll \r\n");
            // isPointer = false;
            if (func->getChildAtPos(1)->getChildAtPos(i)->isPointer)
            {
                //  printf("calll p\r\n");
                // isPointer = true;
                register_numl.duplicate();
                nd->getChildAtPos(0)->getChildAtPos(i)->visitNode();
                register_numl.pop();
                int start = func->getChildAtPos(1)->getChildAtPos(i)->stack_pos - _STACK_SIZE;

                if (t->type == TokenUserDefinedVariableMemberFunction and i == 0)
                {
                    // printf("*******onr en ocoi******\r\n");
                    if (!isStructFunction)
                    {
                        bufferText->addAfter(bufferText->sp.pop(), string_format("mov a10,a%d", register_numl.get()));
                    }
                    else
                    {
                        // bufferText->pop();
                        bufferText->addAfter(bufferText->sp.pop(), string_format("mov a10,a2"));
                    }
                }
                else
                {
                    bufferText->addAfter(bufferText->sp.pop(), string_format("s32i a%d,a%d,%d", register_numl.get(), save, start)); // point_regnum
                    bufferText->addBefore(string_format("l32r a%d,@_stack_%s", save, nd->getTokenText()));                          // point_regnum
                } // isPointer=false;
            }
            else
            {

                globalType.push(func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->_varType);
                register_numl.duplicate();
                // printf("in callf:");
                nd->getChildAtPos(0)->getChildAtPos(i)->visitNode();
                // printf("\n");
                register_numl.pop();
                int start = func->getChildAtPos(1)->getChildAtPos(i)->stack_pos - _STACK_SIZE + func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->total_size;
                int tot = func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->size - 1;
                for (int j = 0; j < func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->size; j++)
                {

                    if (nd->getChildAtPos(0)->getChildAtPos(i)->getVarType() != NULL)
                    {
                        translateType(globalType.get(), nd->getChildAtPos(0)->getChildAtPos(i)->getVarType()->_varType, register_numl.get());
                        bufferText->sp.pop();
                        bufferText->sp.push(bufferText->get());
                    }
                    else
                    {
                        //   translateType(globalType.get(), nd->getChildAtPos(0)->getChildAtPos(i)->_token->_varType, register_numl.get());
                    }

                    start -= func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->sizes[tot - j];
                    asmInstruction asmInstr = func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->store[tot - j];
                    // bufferText->addAfter(bufferText->sp.pop(), string_format("%s %s%d,%s%d,%d", asmInstructionsName[asmInstr].c_str(), getRegType(asmInstr, 0).c_str(), register_numl.get(), getRegType(asmInstr, 1).c_str(), point_regnum, start));
                    int sav;
                    // if (j == t->getChildAtPos(1)->getChildAtPos(i)->getVarType()->size - 1)
                    if (!intest)
                    {
                        sav = bufferText->get();
                        bufferText->addAfter(bufferText->sp.pop(), string_format("%s %s%d,%s%d,%d", asmInstructionsName[asmInstr].c_str(), getRegType(asmInstr, 0).c_str(), register_numl.get(), getRegType(asmInstr, 1).c_str(), save, start));
                        if (j == func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->size - 1)
                        {
                            // bufferText->sp.push(bufferText->get());

                            bufferText->addAfter(sav, string_format("l32r a%d,@_stack_%s", save, nd->getTokenText())); // point_regnum
                                                                                                                       // bufferText->addAfter(sav, string_format("l32r a%d,@_stack",save));
                        }
                    }
                    else
                    {
                        // sav = bufferText->get();
                        bufferText->addAfter(string_format("%s %s%d,%s%d,%d", asmInstructionsName[asmInstr].c_str(), getRegType(asmInstr, 0).c_str(), register_numl.get(), getRegType(asmInstr, 1).c_str(), save, start));
                        if (j == func->getChildAtPos(1)->getChildAtPos(i)->getVarType()->size - 1)
                        {
                            // bufferText->sp.push(bufferText->get());

                            bufferText->addBefore(string_format("l32r a%d,@_stack_%s", save, nd->getTokenText())); // point_regnum
                                                                                                                   // bufferText->putIteratorAtPos(bufferText->get()+1);                                                                                          // bufferText->addAfter(sav, string_format("l32r a%d,@_stack",save));
                        }
                    }
                    // start+=t->getChildAtPos(1)->getChildAtPos(i)->_token->_vartype->sizes[j];
                }
                globalType.pop();
            }
            // bufferText->addAfter(string_format("addi a%d,a1,%d",11+i,t->getChildAtPos(1)->getChildAtPos(i)->stack_pos));
        }
        // bufferText->addAfter(string_format("mov a10,a2")); // neded to find the external variables !!!!!!
        bufferText->addAfter(string_format("call8 @_%s", nd->getTokenText()));
        */
    }
    else
    {
        _visitCallFunctionTemplate(nd, 10, false);
    }
    int start = nd->stack_pos;
    // printf("ini\r\n");
    varType *v = func->getChildPtr(0)->getVarTypeObj();
    // printf("ini\r\n");
    if (v == NULL)
    {
        printf("nodeToken %d\r\n", func->getChildPtr(0)->type);
        printf("NULL\r\n");
    }

    if (v->size > 1)
    {
        //   printf("ini size\r\n");
        bufferText->addAfter(string_format("l32r a%d,@_stackr", 8)); // point_regnum
        for (int i = 0; i < v->size; i++)
        {
            // bufferText->addAfter(string_format("mov a15,a10"));
            // bufferText->addAfter(string_format("%s %s%d,%s%d,%d", v->load[i].c_str(), v->reg_name.c_str(), register_numl.get(), v->reg_name.c_str(), point_regnum, start));
            asmInstruction asmInstr = v->load[i];
            // printf("tryin to get %d %d\r\n",i,asmInstr);
            bufferText->addAfter(string_format(asmInstr, register_numl.get(), 8, start)); // point_regnum
            // register_numl--;
            start += v->sizes[i];
            // bufferText->sp.push(bufferText->get());
        }
        register_numl.decrease();
    }
    else if (v->size > 0)
    {
        if (v->_varType == __float__)
        {
            bufferText->addAfter(string_format(movs, register_numl.get(), 2));
        }
        else
        {
            bufferText->addAfter(string_format(mov, register_numl.get(), 10));
        }
        // bufferText->sp.push(bufferText->get());
        // Replaces the template's own position, same as
        // _visitextCallFunctionNode().
        bufferText->sp.pop();
        bufferText->sp.push(bufferText->get());
        register_numl.decrease();
    }
    emitPendingResultFill();
}

// Emits a bottom-tested for-loop's own condition check: branches
// *directly back to the loop body* when the condition still holds --
// one instruction per iteration in the common case -- instead of
// _visitcomparatorNode()'s top-tested "skip the body if false" shape
// (kept unchanged, and still used as-is by _visitifNode/_visitwhileNode
// and by _visitforNode()'s own fallback for anything this doesn't
// handle). Mirrors _visitcomparatorNode()'s testNode branch
// register-capture order and mnemonic-selection tables exactly (see the
// two switches below), just with the near/far roles swapped: there, the
// body is what's near (immediately following) and the loop end is
// potentially far; here, the loop end is what's immediately adjacent
// (the caller emits "%s_end:" right after this returns) and the body
// -- now the branch-back target -- is what's potentially far away.
// `test` is the testNode itself (a comparatorNode's child0, already
// confirmed non-float and one of the 6 relational token types by
// _visitforNode() *before* calling this, using only parse-time-resolved
// fields -- this function's own child visits below have real,
// one-shot side effects, same as _visitcomparatorNode()'s). `distance`
// is the already-measured byte gap from the loop body's own start back
// to here, analogous to _visitcomparatorNode()'s nd->_total_size but
// measured in the opposite direction, since this condition sits *after*
// the body in program order instead of before it.
void _visitforConditionRotated(NodeToken *test, char *bodyLabel, int distance)
{
    int numl = register_numl.get();

    ffloatComparison(test);
    if (test->getChildPtr(0)->_vartype == __float__)
        test->getChildPtr(1)->_vartype = __float__;
    if (test->getChildPtr(1)->_vartype == __float__)
        test->getChildPtr(0)->_vartype = __float__;
    char *_add = NULL;
    if (test->getChildPtr(0)->_vartype == __uint32_t__ || test->getChildPtr(1)->_vartype == __uint32_t__)
        _add = str_concat("%s%s", _add, "u");
    else
        _add = str_concat("%s%s", _add, "");

    test->getChildPtr(0)->visitNode();
    int leftl = register_numl.get();
    int rhsPos = bufferText->currentPos() + 1;
    test->getChildPtr(1)->visitNode();

    asmInstruction compop;
    int h;
    bool immediate = false;
    int f = 0;
    if (isLiteralIntOperand(test->getChildPtr(1)))
        f = stringToInt(test->getChildPtr(1)->getChildPtr(0)->getText());

    if (distance <= 127)
    {
        // Body is within short-branch range: natural sense (matches
        // _visitcomparatorNode()'s own >127/"_if" block's mnemonic
        // choices exactly), straight back to it, one instruction. Both
        // had `==` and `!=` swapped (bnei/beqi) for an immediate operand,
        // so `for (...; i != 3; ...)` looped while i == 3.
        if (isLiteralIntOperand(test->getChildPtr(1)))
        {
            switch (test->type)
            {
            case TokenLessThan:
                if (isBranchImmediate(f, false)) { compop = blti; leftl = numl; immediate = true; }
                break;
            case TokenDoubleEqual:
                if (isBranchImmediate(f, false)) { compop = beqi; leftl = numl; immediate = true; }
                break;
            case TokenNotEqual:
                if (isBranchImmediate(f, false)) { compop = bnei; leftl = numl; immediate = true; }
                break;
            case TokenMoreOrEqualThan:
                if (isBranchImmediate(f, false)) { compop = bgei; leftl = numl; immediate = true; }
                break;
            case TokenMoreThan:
                if (isBranchImmediate(f, true)) { compop = bgei; leftl = numl; f++; immediate = true; }
                break;
            case TokenLessOrEqualThan:
                if (isBranchImmediate(f, true)) { compop = blti; leftl = numl; f++; immediate = true; }
                break;
            default:
                break;
            }
        }
        if (!immediate)
        {
            switch (test->type)
            {
            case TokenLessThan:
                compop = blt;
                break;
            case TokenDoubleEqual:
                compop = beq;
                break;
            case TokenNotEqual:
                compop = bne;
                break;
            case TokenMoreOrEqualThan:
                compop = bge;
                break;
            case TokenMoreThan:
                compop = blt;
                h = numl; numl = leftl; leftl = h;
                break;
            case TokenLessOrEqualThan:
                compop = bge;
                h = numl; numl = leftl; leftl = h;
                break;
            default:
                compop = bge;
                break;
            }
            bufferText->addAfter(string_format(compop, branchSuffix(compop, _add), numl, leftl, bodyLabel, ""));
        }
        else
        {
            bufferText->replaceText(rhsPos, " ");
            bufferText->addAfter(immediateBranch(compop, _add, leftl, f, bodyLabel, ""));
        }
    }
    else
    {
        // Body is too far for a direct short branch: inverted sense
        // (matches _visitcomparatorNode()'s own <=127/"_end" block's
        // mnemonic choices exactly) short-branches to a label right
        // here -- always in range -- when the condition is false,
        // falling through to a long-range unconditional jump back to
        // the body when it's still true.
        if (isLiteralIntOperand(test->getChildPtr(1)))
        {
            switch (test->type)
            {
            case TokenLessThan:
                if (isBranchImmediate(f, false)) { compop = bgei; h = numl; numl = leftl; leftl = h; immediate = true; }
                break;
            case TokenDoubleEqual:
                if (isBranchImmediate(f, false)) { compop = bnei; leftl = numl; immediate = true; }
                break;
            case TokenNotEqual:
                if (isBranchImmediate(f, false)) { compop = beqi; leftl = numl; immediate = true; }
                break;
            case TokenMoreOrEqualThan:
                if (isBranchImmediate(f, false)) { compop = blti; h = numl; numl = leftl; leftl = h; immediate = true; }
                break;
            case TokenMoreThan:
                if (isBranchImmediate(f, true)) { compop = blti; h = numl; numl = leftl; leftl = h; f++; immediate = true; }
                break;
            case TokenLessOrEqualThan:
                if (isBranchImmediate(f, true)) { compop = bgei; h = numl; numl = leftl; leftl = h; f++; immediate = true; }
                break;
            default:
                break;
            }
        }
        if (!immediate)
        {
            switch (test->type)
            {
            case TokenLessThan:
                compop = bge;
                break;
            case TokenDoubleEqual:
                compop = bne;
                break;
            case TokenNotEqual:
                compop = beq;
                break;
            case TokenMoreOrEqualThan:
                compop = blt;
                break;
            case TokenMoreThan:
                compop = bge;
                h = numl; numl = leftl; leftl = h;
                break;
            case TokenLessOrEqualThan:
                compop = blt;
                h = numl; numl = leftl; leftl = h;
                break;
            default:
                compop = bge;
                break;
            }
            bufferText->addAfter(string_format(compop, branchSuffix(compop, _add), numl, leftl, bodyLabel, "_skip"));
        }
        else
        {
            bufferText->replaceText(rhsPos, " ");
            bufferText->addAfter(immediateBranch(compop, _add, leftl, f, bodyLabel, "_skip"));
        }
        bufferText->addAfter(string_format("j %s", bodyLabel));
        bufferText->addAfter(string_format("%s_skip:", bodyLabel));
    }

    if (_add != NULL)
        free(_add);
}

void _visitforNode(NodeToken *nd)
{
    // a loop over byte arrays: ESP32-S3 vector code (see vectorize.cpp)
    if (vectorizeLoop(nd))
        return;
    // printf("ente for\n") ;
    point_regnum = 5;

    // Ported from v1 (NodeToken.h's _visitforNode): if parser.cpp's
    // for-loop parsing attached an onlyNode marker to this node (exactly
    // one distinct external array/pointer got stored into anywhere
    // within this -- possibly nested -- for-loop), resolve that array's
    // base address once, here, before the loop, instead of letting
    // _visitstoreExtGlocalVariableNode() re-resolve it on every single
    // store. onlyNode is always the *last* child when present (appended
    // after every real child parser.cpp gives a for-node), so checking
    // its type there -- not children_size() alone -- is what
    // distinguishes it from a real, already-existing 5th child (a
    // for-loop with more than one comma-separated increment expression,
    // e.g. `for(...;...;i++,j++)`) rather than colliding with that
    // unrelated, pre-existing use of a variable child count.
    int realChildren = nd->children_size();
    bool hasOnlyExternal = realChildren > 0 &&
                            nd->getChildPtr(realChildren - 1)->_nodetype == (int)onlyNode;
    if (hasOnlyExternal)
        realChildren--;

    register_numl.duplicate();
    nd->getChildPtr(0)->visitNode();
    register_numl.pop();

    if (hasOnlyExternal)
    {
        // v2's movExt (unlike v1's) already resolves straight to the
        // external variable's final value -- no separate dereference
        // needed, see _visitstoreExtGlocalVariableNode()'s own existing,
        // un-hoisted movExt emission for the same thing.
        bufferText->addAfter(string_format("movExt a7,@_ext_%s", nd->getChildPtr(realChildren)->getTargetText()));
        boolextern = true;
    }

    // Bottom-tested (loop-rotated) fast path, ported from v1: one branch
    // per iteration instead of a compare-and-fall-through plus a
    // separate unconditional jump back. Only takes it for a plain,
    // non-float, testNode-wrapped relational condition (i<96-style) --
    // by far the common shape for a for-loop -- checked here using only
    // already parse-time-resolved fields (node type, vartype), *before*
    // emitting anything, since _visitforConditionRotated()'s own child
    // visits have real, one-shot side effects there's no clean way to
    // undo if eligibility were checked mid-emission instead. Anything
    // else (float bound, or a non-relational/generic-boolean condition)
    // falls through to the original top-tested shape below, unchanged.
    bool rotated = false;
    NodeToken *test = NULL;
    if (nd->getChildPtr(1)->getChildPtr(0)->_nodetype == (int)testNode)
    {
        test = nd->getChildPtr(1)->getChildPtr(0);
        if (test->getChildPtr(0)->_vartype != __float__ && test->getChildPtr(1)->_vartype != __float__)
        {
            switch (test->type)
            {
            case TokenLessThan:
            case TokenMoreOrEqualThan:
            case TokenDoubleEqual:
            case TokenNotEqual:
            case TokenMoreThan:
            case TokenLessOrEqualThan:
                rotated = true;
                break;
            default:
                break;
            }
        }
    }

    if (rotated)
    {
        bufferText->addAfter(string_format("j test_%s", nd->getTargetText()));
        bufferText->addAfter(string_format("%s:", nd->getTargetText()));
        int bodyStart = bufferText->get();

        register_numl.duplicate();
        if (realChildren > 4)
        {
            nd->getChildPtr(3)->visitNode();
            nd->getChildPtr(4)->visitNode();
        }
        else
        {
            nd->getChildPtr(3)->visitNode();
        }
        register_numl.pop();

        bufferText->addAfter(string_format("%s_continue:", nd->getTargetText()));

        register_numl.duplicate();
        nd->getChildPtr(2)->visitNode();
        register_numl.pop();

        bufferText->addAfter(string_format("test_%s:", nd->getTargetText()));

        int distance = (bufferText->get() - bodyStart) * 3;
        register_numl.duplicate();
        _visitforConditionRotated(test, nd->getTargetText(), distance);
        register_numl.pop();

        bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));
    }
    else
    {
        bufferText->addAfter(string_format("%s:", nd->getTargetText()));
        _compare.push_back(bufferText->get());

        register_numl.duplicate();
        if (realChildren > 4)
        {
            nd->getChildPtr(3)->visitNode();
            nd->getChildPtr(4)->visitNode();
        }
        else
        {
            nd->getChildPtr(3)->visitNode();
        }
        register_numl.pop();

        bufferText->addAfter(string_format("%s_continue:", nd->getTargetText()));

        register_numl.duplicate();
        nd->getChildPtr(2)->visitNode();
        register_numl.pop();

        int jumpsize = (bufferText->get() - _compare.back()) * 3;
        nd->getChildPtr(1)->_total_size = jumpsize;
        bufferText->putIteratorAtPos(_compare.back());

        register_numl.duplicate();
        nd->getChildPtr(1)->visitNode();
        register_numl.pop();

        _compare.pop_back();
        bufferText->putIteratorAtPos(bufferText->get());
        bufferText->addAfter(string_format("j %s", nd->getTargetText()));
        bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));
    }

    if (hasOnlyExternal)
        boolextern = false;
    // clearNodeToken(nd);
    return;
}

void _visitargumentNode(NodeToken *nd) {}
void _visitextGlobalVariableNode(NodeToken *nd)
{
    register_numl.duplicate();
    // a constant index: in the load's offset (see constantIndexOffset())
    int foldedStart = 0;
    bool folded = constantIndexOffset(nd, nd->getVarTypeObj(), nd->stack_pos, &foldedStart);
    // A single index is evaluated up front; several are combined by
    // emitFlatIndex() further down, which evaluates them itself.
    if (nd->children_size() == 1 && !folded)
    {
        register_numl.duplicate();
        nd->getChildPtr(0)->visitNode();
        register_numl.pop();
    }
    varType *v = nd->getVarTypeObj();
    int start = nd->stack_pos;
    // uint8_t regnum = 1;
    if (nd->isPointer)
    {
        // start = nd->stack_pos;
        //  regnum = point_regnum;
    }
    // string body = "";
    // register_numl++;

    if (!nd->isPointer)
    {
        bufferText->addAfter(string_format("movExt a%d,@_ext_%s", point_regnum, nd->getText()));
    }
    else if (folded)
    {
        bufferText->addAfter(string_format("movExt a%d,@_ext_%s", point_regnum, nd->getText()));
        emitPointerLoad(nd, point_regnum);
        start = foldedStart;
    }
    else
    {
        if (nd->children_size() > 0)
        {

            if (nd->children_size() > 1)
            {

                vect<char *> tile;
                int nb = 0;
                // string sd = string(nd->getTargetText());
                // if (sd.compare(0, 1, "@") == 0)
                if (strncmp(nd->getTargetText(), (char *)"@", 1) == 0)
                {

                    // tile = split(sd, " ");
                    str_split(&tile, nd->getTargetText(), (char *)" ");
                    sscanf(tile[0], "@%d", &nb);
                    // r_size = stringToInt((char *)tile[1].c_str());
                }
                if (nb > 1)
                    emitFlatIndex(nd, tile, true);
                else if (nd->getChildPtr(0)->getVarTypeObj() != NULL)
                    translateType(__int__, nd->getChildPtr(0)->getVarTypeObj()->_varType, register_numl.get());
                tile.empty();
                tile.clear();
            }
            else
            {
                translateType(__int__, nd->getChildPtr(0)->getVarTypeObj()->_varType, register_numl.get());
            }

            if (isIndexedMember(nd))
            {
                // scaled before the base is loaded: point_regnum is free
                // to hold a constant until then
                emitScaleByConstant(register_numl.get(), register_numl.get(), nd->_total_size, point_regnum);
                bufferText->addAfter(string_format("movExt a%d,@_ext_%s", point_regnum, nd->getText()));
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
            else
            {
            bufferText->addAfter(string_format("movExt a%d,@_ext_%s", point_regnum, nd->getText()));
            emitPointerLoad(nd, point_regnum);
            // f=f+number.f;
            // Same strength reduction as _visitglobalVariableNode()'s
            // identical case: scale the index in place with a single
            // self-referencing add/addx2/addx4/subx8 instead of
            // v->total_size repeated adds. 4 uses two self-doublings;
            // any other size (1, 6, 8, 10+) keeps the plain repeated-add
            // loop -- there's no movi+mull path in this function to fall
            // back to for a large size, unlike the global-variable case.
            if (v->total_size == 2 || v->total_size == 3 || v->total_size == 5 || v->total_size == 7 || v->total_size == 9)
            {
                asmInstruction scaleInstr;
                switch (v->total_size)
                {
                case 2: scaleInstr = add; break;
                case 3: scaleInstr = addx2; break;
                case 5: scaleInstr = addx4; break;
                case 7: scaleInstr = subx8; break;
                default: scaleInstr = addx8; break; // 9
                }
                bufferText->addAfter(string_format(scaleInstr, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
            else if (v->total_size == 4)
            {
                bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
            else
            {
                for (int i = 0; i < v->total_size; i++)
                {
                    bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
                }
            }
            }
        }
        else
        {
            bufferText->addAfter(string_format("movExt a%d,@_ext_%s", register_numl.get(), nd->getText()));
            // `external uint16_t *led16;` read as a value: the address it holds
            if (isBarePointer(nd) && !nd->asPointer)
                bufferText->addAfter(string_format(l32i, register_numl.get(), register_numl.get(), 0));
            bufferText->sp.push(bufferText->get());
            bufferText->sp.push(bufferText->get());
            register_numl.pop();
            register_numl.decrease();
            return;
        }
    }
    bufferText->sp.push(bufferText->get());
    if (nd->asPointer)
    {
        // &key, &probes[i], &key.field: the address, not the value
        if (start == 0)
            bufferText->addAfter(string_format(mov, register_numl.get(), point_regnum));
        else if (start >= -128 && start <= 127)
            bufferText->addAfter(string_format(addi, register_numl.get(), point_regnum, start));
        else
        {
            bufferText->addAfter(string_format(movi, register_numl.get(), start));
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), point_regnum));
        }
        bufferText->sp.push(bufferText->get());
        register_numl.pop();
        register_numl.decrease();
        return;
    }
    for (int i = 0; i < v->size; i++)
    {
        // bufferText->addAfter(string_format("%s %s%d,%s%d,%d", v->load[i].c_str(), v->reg_name.c_str(), register_numl.get(), v->reg_name.c_str(), point_regnum, start));
        asmInstruction asmInstr = v->load[i];
        bufferText->addAfter(string_format(asmInstr, register_numl.get(), point_regnum, start));
        // register_numl--;
        start += v->sizes[i];
        bufferText->sp.push(bufferText->get());
    }
    // res.f = f;
    // res.header = number.header + h;
    // point_regnum++;
    register_numl.pop();
    register_numl.decrease();
    //    res.register_numl=register_numl;
    // res.register_numr=register_numr;
    return;
}

// void _visitextDefFunctionNode(NodeToken *nd){}

void _visitextCallFunctionNode(NodeToken *nd)
{

    // NodeToken *t = nd;
    _visitCallFunctionTemplate(nd, 10, true);
    // Every branch below pushes the position(s) of the instruction(s)
    // that read the result out of a10; those replace the template's own
    // "after the call" position rather than stacking on top of it.
    bufferText->sp.pop();
    int start = nd->stack_pos;
    varType *v = nd->getChildPtr(0)->getVarTypeObj();
    if (v->_varType == __float__)
    {
        bufferText->addAfter(string_format(wfr, register_numl.get(), 10));

        bufferText->sp.push(bufferText->get());
        // globalType.push(__float__);
    }
    else
    {
        if (v->size > 1)
        {
            for (int i = 0; i < v->size; i++)
            {
                // bufferText->addAfter(string_format("mov a15,a10"));
                bufferText->addAfter(string_format(extui, register_numl.get(), 10, start * 8, v->sizes[i] * 8));
                // register_numl--;
                start += v->sizes[i];
                bufferText->sp.push(bufferText->get());
            }
        }
        else
        {
            if (v->_varType != __void__)
            {
                bufferText->addAfter(string_format(mov, register_numl.get(), 10));
            }
            bufferText->sp.push(bufferText->get());
        }
    }
    emitPendingResultFill();
    register_numl.decrease();
}

void _visitreturnArgumentNode(NodeToken *nd) {}
void _visitvariableDeclarationNode(NodeToken *nd) {}
void _visitdefExtFunctionNode(NodeToken *nd)
{
    header.addAfter(string_format("@_%s:", nd->getText()));
    header.addAfter(".bytes 4");
}

void _visitinputArgumentsNode(NodeToken *nd) {}

void _visitdefInputArgumentsNode(NodeToken *nd)
{

    if (nd->children_size() < 1)
        return;
    int sav = 9;
    if (nd->children_size() >= _TRIGGER)
    { // point_regnum;
      // 17/01 // bufferText->addAfterNoDouble(string_format("l32r a%d,@_stack_%s", sav, nd->parent->getTokenText())); // point_regnum
      // bufferText->addAfterNoDouble(string_format("l32r a%d,@_stack", sav));
        for (int i = 0; i < nd->children_size(); i++)
        {
            // printf("ee\r\n");
            int start = nd->getChildPtr(i)->stack_pos;
            if (nd->getChildPtr(i)->isPointer)
            {
                // printf("ee p\r\n");
                int start = nd->getChildPtr(i)->stack_pos;
                bufferText->addAfter(string_format(l32i, 15, sav, start - _STACK_SIZE)); // point reg_bnum
                bufferText->addAfter(string_format(s32i, 15, 1, start));
            }
            else
            {
                // printf("ee j\r\n");
                for (int j = 0; j < nd->getChildPtr(i)->getVarTypeObj()->size; j++)
                {
                    asmInstruction asmInstr = nd->getChildPtr(i)->getVarTypeObj()->load[0];
                    bufferText->addAfter(string_format(asmInstr, 15, sav, start - _STACK_SIZE)); // point_regnum
                    asmInstr = nd->getChildPtr(i)->getVarTypeObj()->store[0];
                    bufferText->addAfter(string_format(asmInstr, 15, 1, start));
                    start += nd->getChildPtr(i)->getVarTypeObj()->sizes[j];
                }
            }
        }
    }
    else
    {
        int reg_num = 2;
       // int stek = ((nd->parent->stack_pos) / 8 + 1) * 8 + 16 + _STACK_SIZE;
int stek = ((nd->parent->stack_pos) / 8 + 1) * 8 + _FRAME_RESERVED;
        for (int i = 0; i < nd->children_size(); i++)
        {
            int start = nd->getChildPtr(i)->stack_pos;
            if (start >= _STACK_SIZE)
            {
                // printf("ee\r\n");
                if (reg_num <= 7)
                {

                    // if (nd->getChildPtr(i)->isPointer)
                    //{
                    // printf("ee p\r\n");
                    //  int start = nd->getChildPtr(i)->stack_pos;
                    // bufferText->addAfter(string_format("l32i a15,a%d,%d", sav, start - _STACK_SIZE)); // point reg_bnum
                    //
                    if (nd->getChildPtr(i)->isPointer)
                    {
                        bufferText->addAfter(string_format("s32i a%d,a1,%d", reg_num, start));
                    }
                    else if (nd->getChildPtr(i)->type == TokenUserDefinedVariable)
                    {
                        // a struct by value arrives as its address: the
                        // function's own copy is made here, as in C
                        varType *st = nd->getChildPtr(i)->getVarTypeObj();
                        int off = 0;
                        for (int j = 0; j < st->size; j++)
                        {
                            if (!((st->fillers >> j) & 1)) // padding holds nothing
                            {
                                bufferText->addAfter(string_format(st->load[j], 15, reg_num, off));
                                bufferText->addAfter(string_format(st->store[j], 15, 1, start + off));
                            }
                            off += st->sizes[j];
                        }
                    }
                    else if (nd->getChildPtr(i)->getVarTypeObj()->_varType == __float__)
                    {
                        bufferText->addAfter(string_format("s32i a%d,a1,%d", reg_num, start));
                        // bufferText->addAfter(string_format("%s %s15,%s1,%d", asmInstructionsName[asmInstr].c_str(), getRegType(asmInstr, 0).c_str(), getRegType(asmInstr, 1).c_str(), start));
                    }
                    else
                    {
                        asmInstruction asmInstr = nd->getChildPtr(i)->getVarTypeObj()->store[0];
                        bufferText->addAfter(string_format(asmInstr, reg_num, 1, start));
                    }
                    // reg_num++;
                }
                else if (nd->getChildPtr(i)->isPointer)
                {
                    // An address is a whole word, whatever it points to: read
                    // with the load of its type, an `s_int *` or a `uint8_t *`
                    // after the sixth argument lost its upper bytes.
                    bufferText->addAfter(string_format(l32i, 15, 1, stek + (i - 6) * 4));
                    bufferText->addAfter(string_format(s32i, 15, 1, start));
                }
                else
                {
                    asmInstruction asmInstr = nd->getChildPtr(i)->getVarTypeObj()->load[0];
                    bufferText->addAfter(string_format(asmInstr, 15, 1, stek + (i - 6) * 4)); // one word each, as in C
                    asmInstr = nd->getChildPtr(i)->getVarTypeObj()->store[0];
                    bufferText->addAfter(string_format(asmInstr, 15, 1, start));
                }
            }
            else if (nd->getChildPtr(i)->getVarTypeObj()->_varType == __float__)
            {
            }
            reg_num++;
        }
    }
}

void _visitdefExtGlobalVariableNode(NodeToken *nd)
{
    if (safeMode && nd->isPointer)
        declareSafeArray(nd);
    header.addAfter(string_format("@_ext_%s:", nd->getText()));
    header.addAfter(".bytes 4");
}

// Emits a pseudo-instruction the assembler (asm_parser.cpp's parseline()/
// createBinaryHeader()) recognizes specially, matching the .bytes/.global
// pattern already used for external declarations: the json path, a
// reference to the target variable's own label (declared normally --
// parser.cpp's json-binding branch only records this metadata, then
// rewinds so the ordinary variable-declaration path runs too, giving the
// variable real storage and a @_name label the same as any other global),
// and its type. The assembler resolves that label to a real address once
// everything is laid out and emits a type-5 relocation header entry,
// which the loader (asm_execute.cpp, __JSON_OPTION__-guarded) uses to
// populate the variable from a JSON document at execution time.
void _visitjsonBindingNode(NodeToken *nd)
{
    // the last field: the variable's size in bytes (see parser.cpp)
    header.addAfter(string_format(".json %s @_%s %d %u", nd->getText(), nd->getTargetText(), nd->_vartype,
                                  (unsigned)nd->_total_size));
}

// One value of a global's initializer, as the bytes of `type`: -1 is a
// unary minus over the number 1, read through the signs (it used to read
// as 0).
static uint32_t initializerBits(NodeToken *ndt, varTypeEnum type)
{
    bool negative = false;
    while (ndt->_nodetype == unitaryOpNode && ndt->children_size() == 1 &&
           (ndt->type == TokenSubstraction || ndt->type == TokenNegation || ndt->type == TokenAddition))
    {
        if (ndt->type != TokenAddition)
            negative = !negative;
        ndt = ndt->getChildPtr(0);
    }
    if (type == __float__ || type == __ffloat__)
    {
        float __f = 0;
        sscanf(ndt->getText(), "%f", &__f);
        if (negative)
            __f = -__f;
        if (type == __ffloat__)
            return (uint32_t)(int32_t)(__f * (1 << FFLOAT_FRAC_BITS));
        uint32_t bits;
        memcpy(&bits, &__f, 4);
        return bits;
    }
    // hex as in expressions (0x38); %u alone read 0x38 as 0
    const char *text = ndt->getText();
    uint32_t __num = text == NULL ? 0 : (uint32_t)strtoul(text, NULL, strchr(text, 'x') || strchr(text, 'X') ? 16 : 10);
    return negative ? 0u - __num : __num;
}

// A string literal in an initializer ("red" in `char *names[] = {"red"}`)
static bool isStringValue(NodeToken *v)
{
    return v->_nodetype == globalVariableNode && v->getText() != NULL &&
           strncmp(v->getText(), "local_string_", 13) == 0;
}

// The address of a string can't be part of a global's data: the loader
// relocates the code's references, not data. The footer, the code run
// once at load for the globals, stores it: array's bytes at `offset` get
// the address of `label`.
static void storeStringAddress(const char *array, int offset, const char *label)
{
    footer.addAfter(string_format("l32r a14,@_%s", array));
    footer.addAfter(string_format("l32r a15,@_%s", label));
    while (offset > 1020) // s32i reaches 1020
    {
        int step = offset > 8188 ? 8188 : offset & ~3;
        footer.addAfter(string_format(movi, 13, step >> 2));
        footer.addAfter(string_format("slli a13,a13,2"));
        footer.addAfter(string_format("add a14,a14,a13"));
        offset -= step;
    }
    footer.addAfter(string_format(s32i, 15, 14, offset));
}

// The values of an initializer element, in order: {1, {2, 3}} and
// {1, CRGB(2, 3, 4)} are flattened.
static void initializerValues(NodeToken *nd, vect<NodeToken *> *values)
{
    for (int i = 0; i < nd->children_size(); i++)
    {
        NodeToken *v = nd->getChildPtr(i);
        if (v->_nodetype == statementNode || (v->_nodetype != unitaryOpNode && v->children_size() > 0))
            initializerValues(v, values);
        else
            values->push_back(v);
    }
}

// One element of a struct array's initializer, `{1, 2.5, 3}`: its fields
// in the struct's C layout, padding as zeros, missing fields as 0.
// A string goes in a char * field through the footer (see
// storeStringAddress()): `offset` is the element's place in `array`.
static char *structInitializerBytes(char *data, varType *st, NodeToken *element, const char *array, int offset)
{
    vect<NodeToken *> values;
    initializerValues(element, &values);
    int value = 0, member = 0, inMember = 0;
    for (int comp = 0; comp < st->size; comp++)
    {
        uint32_t bits = 0;
        if (!((st->fillers >> comp) & 1))
        {
            if (value < values.size() && isStringValue(values[value]))
                storeStringAddress(array, offset, values[value]->getText());
            else if (value < values.size())
                bits = initializerBits(values[value], st->types[member]);
            value++;
            if (++inMember >= st->memberSize[member])
            {
                member++;
                inMember = 0;
            }
        }
        for (int i = 0; i < st->sizes[comp]; i++)
        {
            data = str_concat("%s %02x", data, bits & 0xff);
            bits = bits / 256;
        }
        offset += st->sizes[comp];
    }
    return data;
}

void _visitdefGlobalVariableNode(NodeToken *nd)
{
    if (strcmp(nd->getText(), _handle_) == 0)
        return;
    if (safeMode && nd->isPointer)
        declareSafeArray(nd);
    header.addAfter(string_format("@_%s:", nd->getText()));
    if (nd->children_size() == 0)
    {
        header.addAfter(string_format(bytes, nd->_total_size));
    }
    else
    {
        char *_data_sav = NULL;
        if (nd->getVarTypeObj()->_varType == __CRGB__ or nd->getVarTypeObj()->_varType == __CRGBW__)
        {
            if (nd->children_size() > 0)
            {
                // for (NodeToken *ndt : *nd->children)
                for (int ndindex = 0; ndindex < nd->children_size(); ndindex++)
                {
                    NodeToken *ndt = nd->getChildPtr(ndindex);
                    if (ndt->children_size())
                    {
                        // for (NodeToken *ndtc : *ndt->children)
                        for (int ndtindex = 0; ndtindex < ndt->children_size(); ndtindex++)
                        {
                            NodeToken *ndtc = ndt->getChildPtr(ndtindex);
                            uint32_t __num = initializerBits(ndtc, __uint8_t__);
                            _data_sav = str_concat("%s %02x", _data_sav, __num & 0xff);
                        }
                    }
                }
            }
        }
        else if (nd->getVarTypeObj()->_varType == __char__ && isBarePointer(nd) &&
                 strncmp(nd->getText(), "local_string_", 13) != 0) // a literal is its characters
        {
            // char *word = "pointer"; a pointer, as in C: the characters
            // under a label of their own, their address stored at load
            // (see storeStringAddress()). They were word's own bytes, so
            // `word = other;` overwrote the text and word + 3 was wrong.
            char *str = nd->getChildPtr(0)->getText();
            char *chars = NULL;
            for (int i = 1; i < strlen(str) - 1; i++)
                chars = str_concat("%s %02x", chars, str[i]);
            chars = str_concat("%s 00", chars);
            nd->_total_size = 4;
            header.addAfter(".bytes 4 00 00 00 00");
            header.addAfter(string_format("@_%s__chars:", nd->getText()));
            header.addAfter(string_format(".bytes %d%s", (int)strlen(str) - 1, chars));
            free(chars);
            char *label = string_format("%s__chars", nd->getText());
            storeStringAddress(nd->getText(), 0, label);
            free(label);
            return;
        }
        else if (nd->getVarTypeObj()->_varType == __char__)
        {
            char *str = nd->getChildPtr(0)->getText();
            nd->_total_size = strlen(str) - 1; // we remove the size taken by " " adn we add 0 fo \0
            for (int i = 1; i < strlen(str) - 1; i++)
            {
                _data_sav = str_concat("%s %02x", _data_sav, str[i]);
            }
            _data_sav = str_concat("%s 00", _data_sav);
        }
        else if (nd->getVarTypeObj()->_varType == __userDefined__ &&
                 (nd->target == EOF_TEXTARRAY || nd->getTargetText()[0] != '@'))
        {
            // one structure: item one = {"apple", 3};
            _data_sav = structInitializerBytes(_data_sav, nd->getVarTypeObj(), nd, nd->getText(), 0);
        }
        else if (nd->getVarTypeObj()->_varType == __userDefined__)
        {
            for (int ndindex = 0; ndindex < nd->children_size(); ndindex++)
                _data_sav = structInitializerBytes(_data_sav, nd->getVarTypeObj(), nd->getChildPtr(ndindex),
                                                   nd->getText(), ndindex * nd->getVarTypeObj()->_varSize);
        }
        else
        {
            for (int ndindex = 0; ndindex < nd->children_size(); ndindex++)
            {
                uint32_t __num = 0;
                if (isStringValue(nd->getChildPtr(ndindex))) // char *names[] = {"red", ...}
                    storeStringAddress(nd->getText(), ndindex * nd->getVarTypeObj()->total_size,
                                       nd->getChildPtr(ndindex)->getText());
                else
                    __num = initializerBits(nd->getChildPtr(ndindex), nd->getVarTypeObj()->_varType);
                for (int i = 0; i < nd->getVarTypeObj()->total_size; i++)
                {
                    _data_sav = str_concat("%s %02x", _data_sav, __num & 0xff);
                    __num = __num / 256;
                }
            }
        }
        if (_data_sav != NULL)
        {
            header.addAfter(string_format(".bytes %d%s", nd->_total_size, _data_sav));
            free(_data_sav);
        }
        else
            header.addAfter(string_format(".bytes %d", nd->_total_size));
    }
}
void _visitstoreLocalVariableNode(NodeToken *nd)
{
    // //printf("jjjkkj\n");
    varType *v = nd->getVarTypeObj();
    // globalType.push(__float__);//v->_varType);
    // //printf("ona stocké:%d: %s\n",globalType.get(),varTypeEnumNames[globalType.get()].c_str());
    uint8_t regnum = 1;
    if (nd->asPointer or (nd->isPointer && nd->children_size() == 0))
        point_regnum++;
    if (nd->isPointer)
    {
        // start = nd->stack_pos;
        regnum = point_regnum;
    }
    int start = nd->stack_pos;
    // a constant index: in the store's offset (see constantIndexOffset())
    int foldedStart = 0;
    bool folded = !nd->asPointer && constantIndexOffset(nd, v, 0, &foldedStart);
    if (nd->isPointer)
    {
        start = folded ? foldedStart : 0;
    }
    int numl = register_numl.get();
    for (int h = 0; h < v->size - 1; h++)
    {
        start += v->sizes[h];
    }
    if (nd->children_size() > 0 or !nd->isPointer or nd->asPointer)
    {
        for (int i = v->size - 1; i >= 0; i--)
        {
            // //printf("jjjkkj: %d\n",i);
            // list<string>::iterator l=bufferText->sp.pop();
            // bufferText->addAfter(  bufferText->sp.pop(),  string_format("%s %s%d,%s%d,%d", v->store[i].c_str(), v->reg_name.c_str(), numl, v->reg_name.c_str(), regnum, start));
            bufferText->addAfter(bufferText->sp.pop(), string_format(v->store[i], numl, regnum, start));
            // numl++;
            start -= v->sizes[i];
        }
    }
    else
    {
        bufferText->addAfter(bufferText->sp.pop(), string_format(s32i, numl, regnum, 0)); // start
        // bufferText->addAfter(bufferText->sp.pop(), string_format("s32i a%d,a%d,%d", numl, 1,nd->stack_pos));
    }
    if (nd->isPointer)
    {
        register_numl.duplicate();
        bufferText->sp.push(bufferText->get());
        bufferText->sp.swap();
        bufferText->putIteratorAtPos(bufferText->sp.get());
        // bufferText->sp.displaystack("PILE");
        if (nd->children_size() > 0 && !folded)
        {
            globalType.push(__int__);
            register_numl.duplicate();
            nd->getChildPtr(0)->visitNode();
            register_numl.pop();
            globalType.pop();
        }
        if (nd->children_size() > 0)
        {
            bufferText->addAfter(string_format(l32i, point_regnum, 1, nd->stack_pos));
            if (!folded)
            {
            // Same strength reduction as _visitglobalVariableNode()'s
            // identical case: scale the index in place with a single
            // self-referencing add/addx2/addx4/subx8 instead of
            // v->total_size repeated adds. 4 uses two self-doublings;
            // any other size (1, 6, 8, 10+) keeps the plain repeated-add
            // loop -- no movi+mull path exists in this function to fall
            // back to for a large size.
            if (v->total_size == 2 || v->total_size == 3 || v->total_size == 5 || v->total_size == 7 || v->total_size == 9)
            {
                asmInstruction scaleInstr;
                switch (v->total_size)
                {
                case 2: scaleInstr = add; break;
                case 3: scaleInstr = addx2; break;
                case 5: scaleInstr = addx4; break;
                case 7: scaleInstr = subx8; break;
                default: scaleInstr = addx8; break; // 9
                }
                bufferText->addAfter(string_format(scaleInstr, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
            else if (v->total_size == 4)
            {
                bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
            else
            {
                for (int i = 0; i < v->total_size; i++)
                {
                    bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
                }
            }
                    }
        }
        else if (nd->asPointer)
        {
            if (nd->type == TokenUserDefinedVariableMember or nd->type == TokenUserDefinedVariableMemberFunction)
            {

                if (isStructFunction)
                {
                    emitAddImmediate(point_regnum, 2, (int)(nd->stack_pos / 1000));
                }
                else
                {
                    bufferText->addAfter(string_format(l32i, point_regnum, 1, nd->stack_pos - (int)(nd->stack_pos / 1000) * 1000));
                    emitAddImmediate(point_regnum, point_regnum, (int)(nd->stack_pos / 1000));
                }
            }
            else

                bufferText->addAfter(string_format(l32i, point_regnum, 1, nd->stack_pos));
        }
        else
        {
            // a remettre
            emitAddImmediate(point_regnum, 1, nd->stack_pos);
        }
        bufferText->end();
        bufferText->sp.pop();
        // point_regnum++;
        register_numl.pop();
        // point_regnum--;
        if (nd->asPointer or (nd->isPointer && nd->children_size() == 0))
            point_regnum--;
    }
}

void _visitstoreLocalVariableNodeAsRegister(NodeToken *nd)
{
    if (nd->getVarTypeObj()->_varType == __float__)
    {
        bufferText->addAfter(bufferText->sp.pop(), string_format(rfr, nd->target, register_numl.get()));
    }
    else
    {
        // a register holds 32 bits: a uint8_t local used to keep 260
        NodeToken *value = nd->parent != NULL && nd->parent->_nodetype == assignementNode && nd->parent->children_size() > 1
                               ? nd->parent->getChildPtr(1)
                               : NULL;
        varTypeEnum type = nd->getVarType();
        if (!nd->isPointer && value != NULL && needsNarrowing(type, value) && !loopStepFits(nd, value))
            bufferText->addAfter(bufferText->sp.pop(), narrowLine(type, nd->target, register_numl.get()));
        else
            bufferText->addAfter(bufferText->sp.pop(), string_format(mov, nd->target, register_numl.get()));
    }
}

void _visitdefLocalVariableNode(NodeToken *nd) {}
void _visitstoreGlobalVariableNode(NodeToken *nd)
{

    register_numl.duplicate();
    varType *v = nd->getVarTypeObj();
    int start = nd->stack_pos;
    // a constant index: in the store's offset (see constantIndexOffset())
    bool folded = constantIndexOffset(nd, v, nd->stack_pos, &start);
    // uint8_t regnum = 1;
    // int savreg_num=point_regnum;
    if (nd->asPointer or (nd->isPointer)) // && nd->children_size() == 0))
        point_regnum++;
    int savreg_num = point_regnum;
    point_regnum = 6; // YBA 25-02-20252
    if (nd->isPointer)
    {
        // start = nd->stack_pos;
        // regnum = point_regnum;
    }
    // string body = "";
    //  register_numl++;
    int pointerStart = start; // `gs = pts;` with `pt *gs`: the pointer itself, not its last member
    for (int h = 0; h < v->size - 1; h++)
    {
        start += v->sizes[h];
    }
    int j = bufferText->sp.get();
    if ((nd->children_size() > 0 or !nd->isPointer))
    {
        //  if (nd->target == EOF_TEXTARRAY)
        // {

        for (int i = v->size - 1; i >= 0; i--)
        {
            bufferText->addAfter(bufferText->sp.pop(), string_format(v->store[i], register_numl.get(), point_regnum, start));

            if (i > 0) // sizes[-1] would be read before the array
                start -= v->sizes[i - 1];
        }
    }

    else
    {
        bufferText->addAfter(bufferText->sp.pop(), string_format(s32i, register_numl.get(), point_regnum, pointerStart));
    }

    bufferText->sp.push(bufferText->get());
    bufferText->sp.swap();
    if (v->size > 0)
        bufferText->putIteratorAtPos(bufferText->sp.get());
    else
        bufferText->putIteratorAtPos(j);
    if (nd->children_size() > 0 && !folded)
    {
        vect<char *> tile;
        int nb = 0;
        // string sd = string(nd->getTargetText());
        // if (sd.compare(0, 1, "@") == 0)
        if (strncmp(nd->getTargetText(), (char *)"@", 1) == 0)
        {
            str_split(&tile, nd->getTargetText(), (char *)" ");
            sscanf(tile[0], "@%d", &nb);
        }
        if (nb > 1)
            emitFlatIndex(nd, tile, true);
        else
            emitSingleIndex(nd, true);
        tile.empty();
        tile.clear();
    }

    if (safeMode && nd->isPointer)
        emitSafeBoundsCheck(nd, point_regnum);

    if (folded)
    {
        bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
    }
    else if (nd->isPointer && nd->children_size() > 0)
    {

        if (nd->type == TokenUserDefinedVariableMember or nd->type == TokenUserDefinedVariableMemberFunction)
        {
            bufferText->addAfter(string_format(movi, point_regnum, nd->_total_size));
            bufferText->addAfter(string_format(mull, register_numl.get(), register_numl.get(), point_regnum));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else if (v->total_size == 2 || v->total_size == 3 || v->total_size == 5 || v->total_size == 7 || v->total_size == 9)
        {
            // See _visitglobalVariableNode()'s identical case for the
            // rationale -- one fewer instruction than movi+mull, via a
            // single self-referencing add/addx2/addx4/subx8.
            asmInstruction scaleInstr;
            switch (v->total_size)
            {
            case 2: scaleInstr = add; break;
            case 3: scaleInstr = addx2; break;
            case 5: scaleInstr = addx4; break;
            case 7: scaleInstr = subx8; break;
            default: scaleInstr = addx8; break; // 9
            }
            bufferText->addAfter(string_format(scaleInstr, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else if (v->total_size == 4)
        {
            // ar*4 via two self-doublings -- see
            // _visitglobalVariableNode()'s identical case.
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else if (v->total_size > 4)
        {

            // string tmp=content.l->back();
            // content.l->pop_back();
            bufferText->addAfter(string_format(movi, point_regnum, v->total_size));
            bufferText->addAfter(string_format(mull, register_numl.get(), register_numl.get(), point_regnum));
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else
        {
            bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
            for (int i = 0; i < v->total_size; i++)
            {
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
        }
    }
    else
    {
        bufferText->addAfter(string_format("l32r a%d,@_%s", point_regnum, nd->getText())); emitPointerLoad(nd, point_regnum);
    }
    bufferText->end();
    if (isStructFunction)
    {
        bufferText->addAfter(string_format(s32i, 2, 1, _STACK_SIZE));
    }
    bufferText->sp.pop();

    register_numl.pop();
    point_regnum = savreg_num;
    if (nd->asPointer or (nd->isPointer))
        point_regnum--;

    return;
}

void _visitstoreExtGlocalVariableNode(NodeToken *nd)
{

    register_numl.duplicate();
    varType *v = nd->getVarTypeObj();
    int start = nd->stack_pos;
    // a constant index: in the store's offset (see constantIndexOffset())
    bool folded = constantIndexOffset(nd, v, nd->stack_pos, &start);
    uint8_t regnum = 1;
    if (nd->isPointer)
    {
        // start = nd->stack_pos;
        regnum = point_regnum;
    }
    // string body = "";
    int savreg_num = point_regnum;
    point_regnum = 6; // YBA 25-02-2025
    // register_numl++;
    int pointerStart = start; // the pointer itself, not its last member
    for (int h = 0; h < v->size - 1; h++)
    {
        start += v->sizes[h];
    }
    if (nd->children_size() > 0 or !nd->isPointer or nd->asPointer)
    {
        for (int i = v->size - 1; i >= 0; i--)
        {
            bufferText->addAfter(bufferText->sp.pop(), string_format(v->store[i], register_numl.get(), point_regnum, start));
            // register_numl--;
            start -= v->sizes[i];
            // bufferText->sp.push(bufferText->get());
        }
    }
    else
    {
        bufferText->addAfter(bufferText->sp.pop(), string_format(s32i, register_numl.get(), point_regnum, pointerStart));
    }
    // res.f = f;
    // res.header = number.header + h;
    // bufferText->sp.push(bufferText->get());
    // bufferText->sp.swap();
    // bufferText->putIteratorAtPos(bufferText->sp.get());
    // bufferText->sp.displaystack("PILE");
    // bufferText->addAfter(bufferText->sp.l->front(),"");
    bufferText->putIteratorAtPos(bufferText->sp.front());
    if (folded)
    {
    }
    else if (nd->children_size() == 1)
    {
        register_numl.duplicate();
        nd->getChildPtr(0)->visitNode();
        register_numl.pop();
        if (nd->getChildPtr(0)->getVarTypeObj() != NULL)
        {
            translateType(__int__, nd->getChildPtr(0)->getVarTypeObj()->_varType, register_numl.get());
        }
        else
        {
            // translateType(__int__, nd->getChildPtr(0)->_token->_varType, register_numl.get());
        }
    }
    else if (nd->children_size() > 1)
    {

        vect<char *> tile;
        int nb = 0;
        // string sd = string(nd->getTargetText());
        // if (sd.compare(0, 1, "@") == 0)
        if (strncmp(nd->getTargetText(), (char *)"@", 1) == 0)
        {

            // tile = split(sd, " ");
            str_split(&tile, nd->getTargetText(), (char *)" ");
            sscanf(tile[0], "@%d", &nb);
            // r_size = stringToInt((char *)tile[1].c_str());
        }
        if (nb > 1)
            emitFlatIndex(nd, tile, true);
        else
            emitSingleIndex(nd, true);
        tile.empty();
        tile.clear();
    }

    if (safeMode && nd->isPointer)
        emitSafeBoundsCheck(nd, regnum);
    // see _visitextGlobalVariableNode(): scaled while point_regnum is free
    bool indexedMember = !folded && isIndexedMember(nd);
    if (indexedMember)
        emitScaleByConstant(register_numl.get(), register_numl.get(), nd->_total_size, point_regnum);
    // boolextern (see _visitforNode()): if the enclosing for-loop already
    // resolved this exact array's base address into a7 once, before the
    // loop, just copy it -- nbofextern's parse-time count already
    // guarantees a store reached while boolextern is true can only ever
    // be to that one hoisted array, no name check needed here either
    // (matching v1's identical, equally unconditional `if (!boolextern)`).
    if (!boolextern)
    {
        // A bare assignment to the external pointer variable itself
        // (`array = x;` -- no index, and not an element-of-pointer store,
        // i.e. the same shape the `s32i` branch at the top of this
        // function handles) only needs the binding slot's own address in
        // point_regnum to store the new pointer value into. That must be
        // a plain `l32r`, not `movExt`: optimize.cpp's Pass 1 treats
        // `movExt` as a freely re-derivable pure load (it's grouped with
        // l32i/l16ui/l8ui there) and will copy-propagate or fold it,
        // which is unsound here because the register is a live store
        // destination that may have to survive an intervening call or
        // compute for the right-hand side. `l32r` is opaque to that
        // pass, so the address stays put. Both assemble to the same
        // relocated l32r (asm_parser.cpp marks any `@_ext_`-prefixed
        // l32r target as an external_var_label too), so the emitted
        // bytes and the load-time patch are identical -- only the
        // optimizer's view differs.
        bool barePointerAssign =
            nd->isPointer && nd->children_size() == 0 && !nd->asPointer;
        bufferText->addAfter(string_format("%s a%d,@_ext_%s",
                                           barePointerAssign ? "l32r" : "movExt",
                                           point_regnum, nd->getText()));
    }
    else
    {
        bufferText->addAfter(string_format(mov, point_regnum, 7));
    }
    emitPointerLoad(nd, point_regnum);
    if (folded)
    {
    }
    else if (indexedMember)
        bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
    else if (nd->isPointer && nd->children_size() > 0)
    {
        // f=f+number.f;
        // Same strength reduction as _visitglobalVariableNode()/
        // _visitextGlobalVariableNode()'s identical case: scale the
        // index in place with a single self-referencing add/addx2/
        // addx4/subx8 instead of v->total_size repeated adds. 4 uses
        // two self-doublings; any other size (1, 6, 8, 10+) keeps the
        // plain repeated-add loop -- no movi+mull path exists in this
        // function to fall back to for a large size.
        if (v->total_size == 2 || v->total_size == 3 || v->total_size == 5 || v->total_size == 7 || v->total_size == 9)
        {
            asmInstruction scaleInstr;
            switch (v->total_size)
            {
            case 2: scaleInstr = add; break;
            case 3: scaleInstr = addx2; break;
            case 5: scaleInstr = addx4; break;
            case 7: scaleInstr = subx8; break;
            default: scaleInstr = addx8; break; // 9
            }
            bufferText->addAfter(string_format(scaleInstr, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else if (v->total_size == 4)
        {
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format(add, register_numl.get(), register_numl.get(), register_numl.get()));
            bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
        }
        else
        {
            for (int i = 0; i < v->total_size; i++)
            {
                bufferText->addAfter(string_format(add, point_regnum, point_regnum, register_numl.get()));
            }
        }
    }
    bufferText->end();
    bufferText->sp.pop();
    //;
    register_numl.pop();
    point_regnum = savreg_num;
    // point_regnum--;
    //    res.register_numl=register_numl;
    // res.register_numr=register_numr;
    return;
}

void _visitifNode(NodeToken *nd)
{
    // printf("oo\n");
    point_regnum = 5;
    _compare.push_back(bufferText->get());
    // printf("oo1\n");
    //  bufferText->addAfter(  string_format("%s:\n",nd->target.c_str()));

    register_numl.duplicate();
    // printf("oo2bis\n");

    if (nd->children_size() > 2)
    {
        nd->getChildPtr(1)->visitNode();
        nd->getChildPtr(2)->visitNode();
    }
    else
    {
        nd->getChildPtr(1)->visitNode();
    }
    register_numl.pop();
    // printf("oo2\n");

    nd->getChildPtr(0)->_total_size = (bufferText->get() - _compare.back()) * 3; // on estime que toutes les instructions ont la meme taille
    bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));
    // printf("oo3\n");
    bufferText->putIteratorAtPos(_compare.back());
    // bufferText->addAfter("");
    // bufferText->sp.push(bufferText->get());
    //  printf("oo4\n");
    register_numl.duplicate();
    intest = true;
    nd->getChildPtr(0)->visitNode();
    intest = false;
    register_numl.pop();
    // printf("oo5n");
    bufferText->putIteratorAtPos(bufferText->get());
    _compare.pop_back();
}

void _visitelseNode(NodeToken *nd)
{
    point_regnum = 5;
    bufferText->addBefore(string_format("j %s", nd->getTargetText()));
    // register_numl.duplicate();

    register_numl.duplicate();
    if (nd->children_size() > 1)
    {
        nd->getChildPtr(1)->visitNode();
    }
    else
    {
        nd->getChildPtr(0)->visitNode();
    }
    register_numl.pop();

    bufferText->addAfter(string_format("%s:", nd->getTargetText()));
}

void _visitwhileNode(NodeToken *nd)
{
    point_regnum = 5;
    bufferText->addAfter(string_format("%s_while:", nd->getTargetText()));
    bufferText->addAfter(string_format("%s_continue:", nd->getTargetText()));
    _compare.push_back(bufferText->get());

    // bufferText->addAfter(  string_format("%s:\n",nd->target.c_str()));

    register_numl.duplicate();
    if (nd->children_size() > 2)
    {
        nd->getChildPtr(1)->visitNode();
        nd->getChildPtr(2)->visitNode();
    }
    else
    {
        nd->getChildPtr(1)->visitNode();
    }
    register_numl.pop();

    bufferText->addAfter(string_format("j %s_while", nd->getTargetText()));
    nd->getChildPtr(0)->_total_size = (bufferText->get() - _compare.back()) * 3; // on estime que toutes les instructions ont la meme taille

    bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));
    if (nd->getChildPtr(0)->getChildPtr(0)->_nodetype != numberNode)
    {
        bufferText->putIteratorAtPos(_compare.back());
        intest = true;
        nd->getChildPtr(0)->visitNode();
        intest = false;
        register_numl.pop();
        bufferText->putIteratorAtPos(bufferText->get());
    }
    _compare.pop_back();
}

// The body, then the test branching back to it: one branch per turn.
void _visitdoWhileNode(NodeToken *nd)
{
    point_regnum = 5;
    const char *label = nd->getTargetText();
    bufferText->addAfter(string_format("%s:", label));
    int bodyStart = bufferText->get();
    NodeToken *condition = nd->children_backptr();
    register_numl.duplicate();
    for (int i = 0; i < nd->children_size() - 1; i++)
        nd->getChildPtr(i)->visitNode();
    register_numl.pop();
    bufferText->addAfter(string_format("%s_continue:", label));

    NodeToken *test = condition->getChildPtr(0);
    register_numl.duplicate();
    if (test->_nodetype == testNode && test->getChildPtr(0)->_vartype != __float__ &&
        test->getChildPtr(1)->_vartype != __float__ &&
        test->getChildPtr(0)->_vartype != __ffloat__ && test->getChildPtr(1)->_vartype != __ffloat__)
    {
        _visitforConditionRotated(test, nd->getTargetText(), (bufferText->get() - bodyStart) * 3);
    }
    else
    {
        // to <label>_end when it fails
        condition->_total_size = 0;
        condition->visitNode();
        bufferText->addAfter(string_format("j %s", label));
    }
    register_numl.pop();
    bufferText->addAfter(string_format("%s_end:", label));
}

void _visitreturnNode(NodeToken *nd)
{
    NodeToken *t = nd;
    while (t->_nodetype != defFunctionNode and t->parent != NULL)
    {
        t = t->parent;
    }
    t = t->getChildPtr(0);
    if (t->getVarTypeObj()->size > 1)
    {
        bufferText->addAfter(string_format("l32r a%d,@_stackr", 9)); // point_regnum
        for (int i = 0; i < nd->children_size(); i++)
        {
            globalType.push(t->getVarTypeObj()->_varType);
            register_numl.duplicate();
            nd->getChildPtr(i)->visitNode();
            register_numl.pop();
            int start = nd->stack_pos + t->getVarTypeObj()->total_size;
            int tot = t->getVarTypeObj()->size - 1;
            // bufferText->addBefore(bufferText->sp.get(),string_format("l32r a%d,@_stackr", 8));
            for (int j = 0; j < t->getVarTypeObj()->size; j++)
            {
                start -= t->getVarTypeObj()->sizes[tot - j];
                asmInstruction asmInstr = t->getVarTypeObj()->store[tot - j];
                bufferText->addAfter(bufferText->sp.pop(), string_format(asmInstr, register_numl.get(), 9, start)); // point_regnum
            }
            globalType.pop();
        }
    }
    else
    {
        for (int i = 0; i < nd->children_size(); i++)
        {
            globalType.push(t->getVarTypeObj()->_varType);
            register_numl.duplicate();
            nd->getChildPtr(i)->visitNode();
            register_numl.pop();
            translateType(t->getVarTypeObj()->_varType, nd->getChildPtr(i)->getVarTypeObj()->_varType, register_numl.get());
            // int start = nd->stack_pos + t->getVarTypeObj()->total_size;
            // int tot = t->getVarTypeObj()->size - 1;
            if (t->getVarTypeObj()->_varType == __float__)
            {
                // bufferText->addAfter(bufferText->sp.pop(), string_format("mov.s f2,f%d", register_numl.get()));
                bufferText->addAfter(string_format(movs, 2, register_numl.get()));
            }
            else
            {
                // bufferText->addAfter(bufferText->sp.pop(), string_format("mov a2,a%d", register_numl.get()));
                bufferText->addAfter(string_format(mov, 2, register_numl.get()));
            }

            globalType.pop();
        }
    }
    if (saveReg)
    {
        bufferText->addAfter(string_format(lsi, 15, 1, 16));
        bufferText->addAfter(string_format(lsi, 15, 1, 20));
        bufferText->addAfter(string_format(lsi, 13, 1, 24));
    }
    if (saveRegAbs)
    {
        bufferText->addAfter(string_format(l32i, 15, 1, 16));
        bufferText->addAfter(string_format(l32i, 14, 1, 20));
        bufferText->addAfter(string_format(l32i, 13, 1, 24));
    }
    bufferText->addAfter("retw.n");
}

void _visitdefAsmFunctionNode(NodeToken *nd)
{
    bufferText = &asmFunctions;
    asmFunctions.end();
    header.addAfter(string_format(".global @_%s", nd->getText()));
    bufferText->addAfter(string_format("@_%s:", nd->getText()));
    header.addAfter(string_format("@_stack_%s:", nd->getText()));
    header.addAfter(string_format(".bytes %d", (nd->getChildPtr(1)->children_size() + 1) * 4));

    // bufferText->addAfter(string_format("entry a1,%d", 80)); // ((nd->stack_pos) / 8 + 1) * 8)
    if (nd->children_size() >= 3)
    {
        nd->getChildPtr(2)->visitNode();
    } // f = f + g.f;
      // h = h + g.header;
    bufferText = &footer;
}

void _visitstringNode(NodeToken *nd)
{
    // Strips the surrounding quotes into a *new* buffer rather than
    // mutating nd->getText() in place: all_text's Text::addText() (see
    // stackfunctions.cpp) interns/deduplicates identical string literals,
    // so two distinct string-literal nodes with the same text (extremely
    // common inside __ASM__ function bodies -- e.g. "retw.n" or
    // "entry a1,32" repeated verbatim across several __ASM__ functions in
    // the same script) share the exact same underlying char*. The old
    // in-place memmove()/truncate corrupted that shared buffer a little
    // more on every subsequent visit -- the 2nd occurrence of a repeated
    // line lost its first char, the 3rd lost two, etc., producing
    // "Opcode ntry not found" style assembler errors for scripts with
    // more than one __ASM__ function sharing any instruction text (e.g.
    // squaresani.sc's setTime()/millis()/elapseMillis(), which all start
    // with "entry a1,32" and end with "retw.n").
    char *target = nd->getText();
    int size = strlen(target) - 2;
    bufferText->addAfter(string_format("%.*s", size, target + 1));
}

// The values an integer expression can take, from what it is made of: a
// constant, a variable of a narrow type, a comparison... Unknown: false.
static bool valueRange(NodeToken *nd, int64_t *lo, int64_t *hi)
{
    int64_t a, b, c, d;
    if (nd->_nodetype == changeTypeNode && nd->children_size() == 1 &&
        nd->_vartype != __float__ && nd->_vartype != __ffloat__ && strlen(nd->getText()) == 0)
        return valueRange(nd->getChildPtr(0), lo, hi);
    if (nd->_nodetype == numberNode && nd->children_size() == 0)
    {
        if (nd->_vartype == __float__ || nd->_vartype == __ffloat__ || nd->getText() == NULL)
            return false;
        *lo = *hi = (int64_t)(int32_t)strtoll(nd->getText(), NULL, strchr(nd->getText(), 'x') ? 16 : 10);
        return true;
    }
    if (nd->_nodetype == testNode || (nd->_nodetype == unitaryOpNode && nd->type == TokenNot))
    {
        *lo = 0;
        *hi = 1;
        return true;
    }
    bool call = nd->_nodetype == callFunctionNode || nd->_nodetype == extCallFunctionNode;
    if (call || isValueNode(nd))
    {
        NodeToken *typed = call && nd->children_size() > 0 ? nd->getChildPtr(0) : nd;
        if (typed->isPointer && !typed->asPointer && typed->children_size() == 0)
            return false;
        switch (typed->getVarType())
        {
        case __uint8_t__:
        case __char__:
            *lo = 0;
            *hi = 255;
            return true;
        case __bool__:
            *lo = 0;
            *hi = 1;
            return true;
        case __uint16_t__:
            *lo = 0;
            *hi = 65535;
            return true;
        case __s_int__:
            *lo = -32768;
            *hi = 32767;
            return true;
        case __int8_t__:
            *lo = -128;
            *hi = 127;
            return true;
        default:
            return false;
        }
    }
    if (nd->_nodetype == ternaryIfNode && nd->children_size() == 3)
    {
        if (!valueRange(nd->getChildPtr(1), &a, &b) || !valueRange(nd->getChildPtr(2), &c, &d))
            return false;
        *lo = a < c ? a : c;
        *hi = b > d ? b : d;
        return true;
    }
    if (nd->_nodetype == unitaryOpNode && nd->children_size() == 1)
    {
        if (!valueRange(nd->getChildPtr(0), &a, &b))
            return false;
        switch (nd->type)
        {
        case TokenSubstraction:
        case TokenNegation:
            *lo = -b;
            *hi = -a;
            return true;
        case TokenPlusPlus:
            *lo = a + 1;
            *hi = b + 1;
            return true;
        case TokenMinusMinus:
            *lo = a - 1;
            *hi = b - 1;
            return true;
        default:
            return false;
        }
    }
    if (nd->_nodetype != binOpNode || nd->children_size() != 2)
        return false;
    bool left = valueRange(nd->getChildPtr(0), &a, &b), right = valueRange(nd->getChildPtr(1), &c, &d);
    if (nd->type == TokenKeywordAnd)
    {
        // a value that is not negative bounds the result
        if (!(left && a >= 0) && !(right && c >= 0))
            return false;
        *lo = 0;
        *hi = !(left && a >= 0) ? d : !(right && c >= 0) ? b : b < d ? b : d;
        return true;
    }
    if (nd->type == TokenModulo && right && c == d && c > 0)
    {
        *lo = left && a >= 0 ? 0 : -(c - 1);
        *hi = c - 1;
        return true;
    }
    if (!left || !right)
        return false;
    switch (nd->type)
    {
    case TokenAddition:
        *lo = a + c;
        *hi = b + d;
        break;
    case TokenSubstraction:
        *lo = a - d;
        *hi = b - c;
        break;
    case TokenStar:
    {
        int64_t p[4] = {a * c, a * d, b * c, b * d};
        *lo = *hi = p[0];
        for (int i = 1; i < 4; i++)
        {
            *lo = p[i] < *lo ? p[i] : *lo;
            *hi = p[i] > *hi ? p[i] : *hi;
        }
        break;
    }
    case TokenSlash:
        if (c != d || c <= 0)
            return false;
        *lo = a / c;
        *hi = b / c;
        break;
    case TokenShiftRight:
        if (c != d || c < 0 || c > 31)
            return false;
        *lo = a >> c;
        *hi = b >> c;
        break;
    case TokenShiftLeft:
        if (c != d || c < 0 || c > 24 || a < 0)
            return false;
        *lo = a << c;
        *hi = b << c;
        break;
    case TokenKeywordOr:
        if (a < 0 || c < 0)
            return false;
        *lo = 0;
        for (*hi = 1; *hi <= b || *hi <= d;)
            *hi = *hi * 2;
        *hi -= 1;
        break;
    default:
        return false;
    }
    return *lo >= INT32_MIN && *hi <= INT32_MAX;
}

// Whether a value must be cut to fit the type (in memory its store does
// it; a register keeps all 32 bits).
static bool needsNarrowing(varTypeEnum type, NodeToken *value)
{
    int64_t lo, hi, min, max;
    switch (type)
    {
    case __uint8_t__:
        min = 0;
        max = 255;
        break;
    case __uint16_t__:
        min = 0;
        max = 65535;
        break;
    case __s_int__:
        min = -32768;
        max = 32767;
        break;
    case __int8_t__:
        min = -128;
        max = 127;
        break;
    default:
        return false;
    }
    return value == NULL || !valueRange(value, &lo, &hi) || lo < min || hi > max;
}

static char *narrowLine(varTypeEnum type, int dst, int src)
{
    if (type == __s_int__ || type == __int8_t__)
        return string_format("sext a%d,a%d,%d", dst, src, type == __int8_t__ ? 7 : 15);
    return string_format("extui a%d,a%d,0,%d", dst, src, type == __uint8_t__ ? 8 : 16);
}

// `for (uint8_t i = 0; i < n; i++)`: the step can't pass the type's end
// when the test keeps i inside it and the body doesn't change i.
static bool storesVariable(NodeToken *nd, NodeToken *var)
{
    if (nd->_nodetype == storeLocalVariableNodeAsRegister && nd->target == var->target)
        return true;
    for (int i = 0; i < nd->children_size(); i++)
        if (storesVariable(nd->getChildPtr(i), var))
            return true;
    return false;
}

static bool loopStepFits(NodeToken *store, NodeToken *value)
{
    NodeToken *statement = store->parent != NULL ? store->parent->parent : NULL;
    NodeToken *loop = statement != NULL ? statement->parent : NULL;
    if (value->_nodetype != unitaryOpNode || loop == NULL || loop->_nodetype != forNode || loop->children_size() < 4 ||
        loop->getChildPtr(2) != statement)
        return false;
    NodeToken *test = loop->getChildPtr(1)->getChildPtr(0);
    if (test->_nodetype != testNode || test->children_size() != 2)
        return false;
    NodeToken *var = test->getChildPtr(0);
    while (var->_nodetype == changeTypeNode && var->children_size() == 1)
        var = var->getChildPtr(0);
    int64_t lo, hi;
    if (var->_nodetype != localVariableNodeAsRegister || var->target != store->target ||
        !valueRange(test->getChildPtr(1), &lo, &hi))
        return false;
    int64_t min = store->getVarType() == __int8_t__ ? -128 : store->getVarType() == __s_int__ ? -32768 : 0;
    int64_t max = store->getVarType() == __uint8_t__    ? 255
                  : store->getVarType() == __uint16_t__ ? 65535
                  : store->getVarType() == __s_int__    ? 32767
                                                        : 127;
    bool fits = value->type == TokenPlusPlus
                    ? (test->type == TokenLessThan && hi <= max) || (test->type == TokenLessOrEqualThan && hi < max)
                    : (test->type == TokenMoreThan && lo >= min) || (test->type == TokenMoreOrEqualThan && lo > min);
    if (!fits)
        return false;
    for (int i = 3; i < loop->children_size(); i++)
        if (storesVariable(loop->getChildPtr(i), store))
            return false;
    return true;
}

void _visitchangeTypeNode(NodeToken *nd)
{
    // Its type was inferred while parsing from whatever came last (a float
    // literal made `ffloat m = 2.3/4 + 2;` a float computation, an int
    // literal after an ffloat variable made `m + 1` an int). Computed as
    // ffloat instead when it holds no float variable or call and either
    // its context is ffloat (an ffloat assigned to, passed, returned) or
    // it holds an ffloat value. Not for a cast: its type is the one
    // written.
    if (strlen(nd->getText()) == 0 && nd->_vartype != __ffloat__ && !containsValueOfType(nd, __float__) &&
        (globalType.get() == __ffloat__ || containsValueOfType(nd, __ffloat__)))
        nd->_vartype = __ffloat__;

    // a comparison's value is an int, 0 or 1, whatever it compares (`bool b =
    // x > 2.0;` read a float register that held no result)
    if (nd->_vartype == __float__ && isTruth(nd) && (nd->parent == NULL || nd->parent->_nodetype != testNode))
        nd->_vartype = __int__;

    // a pointer (`fl`, `fl + 2` with `float fl[4]`) is an address: computed
    // as an int, whatever it points to
    bool pointerExpr = strlen(nd->getText()) == 0 && nd->children_size() == 1 &&
                       pointerArithStep(nd->getChildPtr(0)) > 0;
    globalType.push(pointerExpr ? __int__ : nd->getVarTypeObj()->_varType);
    for (int i = 0; i < nd->children_size(); i++)
    {

        register_numl.duplicate();
        nd->getChildPtr(i)->visitNode();

        register_numl.pop();
        // f = f + g.f;
        // h = h + g.header;

        if (nd->getChildPtr(i)->getVarTypeObj() != NULL && !pointerExpr)
        {
            // register_numl.pop();
            if (strlen(nd->getChildPtr(i)->getText()) > 0)
                translateType(globalType.get(), nd->getChildPtr(i)->getVarTypeObj()->_varType, register_numl.get());
            else
                translateType(globalType.get(), nd->getChildPtr(i)->getVarTypeObj()->_varType, register_numl.get());
        }
        else
        {
            // translateType(globalType.get(), nd->getChildPtr(i)->_token->_varType, register_numl.get());
        }
        // a cast, (uint8_t)(x): cut to the type, as in C
        if (strlen(nd->getText()) > 0 && nd->type == TokenKeywordVarType && !nd->isPointer &&
            needsNarrowing(nd->getVarType(), nd->getChildPtr(i)))
            bufferText->addAfter(narrowLine(nd->getVarType(), register_numl.get(), register_numl.get()));
        register_numl.decrease();
    }
    // varTypeEnum s = globalType.pop();
    globalType.pop();
}

void _visitimportNode(NodeToken *nd) {}
void _visitcontinueNode(NodeToken *nd)
{
    bufferText->addAfter(string_format("j %s_continue", nd->getTargetText()));
}
void _visitbreakNode(NodeToken *nd)
{

    bufferText->addAfter(string_format("j %s_end", nd->getTargetText()));
}

// A case's value: the parser stores it as decimal text.
static int caseValue(NodeToken *c)
{
    return (int)strtol(c->getChildPtr(0)->getText(), NULL, 10);
}

// `value == K` jumps to the case's label: one beqi when K is in the
// B4CONST table, otherwise K loaded into the next temporary and a beq.
static void switchCompareEqual(int value, NodeToken *c)
{
    int k = caseValue(c);
    if (isBranchImmediate(k, false))
    {
        bufferText->addAfter(string_format(beqi, value, valBranchImmediate(k), c->getTargetText(), ""));
        return;
    }
    register_numl.duplicate();
    c->getChildPtr(0)->visitNode();
    register_numl.pop();
    bufferText->addAfter(string_format(beq, "", value, register_numl.get(), c->getTargetText(), ""));
}

// From this many cases a switch finds its case by halving the sorted
// values instead of comparing them one after the other: about
// 2*log2(n) branches taken in the worst case instead of n.
#define SWITCH_SEARCH_MIN 8

// The cases sorted[lo..hi], their values increasing: jumps to the one
// equal to `value`, else to `miss`. A range of 3 or fewer is compared in
// order; a longer one is split at its middle case K, loaded once for
// `value < K` (to the lower half, emitted after the upper one) and
// `value == K`.
static void switchSearch(int value, NodeToken **sorted, int lo, int hi, const char *miss, const char *name, int *labels)
{
    if (hi - lo < 3)
    {
        for (int i = lo; i <= hi; i++)
            switchCompareEqual(value, sorted[i]);
        bufferText->addAfter(string_format("j %s", miss));
        return;
    }
    int mid = (lo + hi) / 2;
    NodeToken *c = sorted[mid];
    int k = caseValue(c);
    const char *lower = string_format("%s_lt%d", name, (*labels)++);
    if (isBranchImmediate(k, false))
    {
        bufferText->addAfter(string_format(blti, value, valBranchImmediate(k), lower, ""));
        bufferText->addAfter(string_format(beqi, value, valBranchImmediate(k), c->getTargetText(), ""));
    }
    else
    {
        register_numl.duplicate();
        c->getChildPtr(0)->visitNode();
        register_numl.pop();
        bufferText->addAfter(string_format(blt, "", value, register_numl.get(), lower, ""));
        bufferText->addAfter(string_format(beq, "", value, register_numl.get(), c->getTargetText(), ""));
    }
    switchSearch(value, sorted, mid + 1, hi, miss, name, labels);
    bufferText->addAfter(string_format("%s:", lower));
    switchSearch(value, sorted, lo, mid - 1, miss, name, labels);
}

// switch (value) { case K: ... }: the value is evaluated once, compared
// with each case in order (switchCompareEqual()), or from 8 cases by
// halving the sorted values (switchSearch()), and execution jumps to the
// matching case's label, else to default's, else past the end.
// The body then runs from there like any block: the case labels are just
// labels in it (_visitcaseNode()), so cases fall through until a break,
// which jumps to <label>_end (parser.cpp's findForWhile(true)).
void _visitswitchNode(NodeToken *nd)
{
    NodeToken *body = nd->getChildPtr(1);
    int spDepthAtEntry = bufferText->sp._stack.size();

    globalType.push(__int__);
    register_numl.duplicate();
    nd->getChildPtr(0)->visitNode();
    register_numl.pop();
    translateType(__int__, nd->getChildPtr(0)->getVarTypeObj()->_varType, register_numl.get());
    globalType.pop();
    int value = register_numl.get();

    const char *otherwise = NULL;
    int cases = 0;
    for (int i = 0; i < body->children_size(); i++)
    {
        NodeToken *c = body->getChildPtr(i);
        if (c->_nodetype != caseNode)
            continue;
        if (c->children_size() == 0)
            otherwise = c->getTargetText();
        else
            cases++;
    }
    const char *miss = otherwise != NULL ? otherwise : string_format("%s_end", nd->getTargetText());

    register_numl.decrease();
    if (cases < SWITCH_SEARCH_MIN)
    {
        for (int i = 0; i < body->children_size(); i++)
        {
            NodeToken *c = body->getChildPtr(i);
            if (c->_nodetype == caseNode && c->children_size() > 0)
                switchCompareEqual(value, c);
        }
    }
    else
    {
        // sorted by value (the parser rejects duplicates)
        NodeToken **sorted = (NodeToken **)malloc(cases * sizeof(NodeToken *));
        int n = 0;
        for (int i = 0; i < body->children_size(); i++)
        {
            NodeToken *c = body->getChildPtr(i);
            if (c->_nodetype != caseNode || c->children_size() == 0)
                continue;
            int k = caseValue(c);
            int j = n++;
            while (j > 0 && caseValue(sorted[j - 1]) > k)
            {
                sorted[j] = sorted[j - 1];
                j--;
            }
            sorted[j] = c;
        }
        int labels = 0;
        switchSearch(value, sorted, 0, n - 1, miss, nd->getTargetText(), &labels);
        free(sorted);
    }
    register_numl.increase();
    if (cases < SWITCH_SEARCH_MIN)
        bufferText->addAfter(string_format("j %s", miss));

    body->visitNode();
    bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));

    while (bufferText->sp._stack.size() > spDepthAtEntry)
        bufferText->sp.pop();
}

void _visitcaseNode(NodeToken *nd)
{
    bufferText->addAfter(string_format("%s:", nd->getTargetText()));
}
void _visittestNode(NodeToken *nd)
{

    int numl = register_numl.get();

    ffloatComparison(nd);
    truthSides(nd);
    if (nd->getChildPtr(0)->_vartype == __float__)
        nd->getChildPtr(1)->_vartype = __float__;
    if (nd->getChildPtr(1)->_vartype == __float__)
        nd->getChildPtr(0)->_vartype = __float__;
    char *_add = NULL;
    if (nd->getChildPtr(0)->_vartype == __uint32_t__ || nd->getChildPtr(1)->_vartype == __uint32_t__)
        _add = str_concat("%s%s", _add, "u");
    else
        _add = str_concat("%s%s", _add, "");
    // register_numl.duplicate();
    nd->getChildPtr(0)->visitNode();
    // register_numl.pop();

    int leftl = register_numl.get();

    // register_numl.duplicate();
    nd->getChildPtr(1)->visitNode();
    // register_numl.pop();

    //////printf("compare %s %s\n",tokenNames[nd->_token->type ].c_str(),nd->_token->text.c_str());
    asmInstruction compop;
    asmInstruction compo2;
    // to compose
    int h = 999;

    if (nd->getChildPtr(1)->_vartype == __float__)
    {
        switch (nd->type)
        {
        case TokenLessThan:
            h = numl;
            compop = olts; //"olt.s"; // greater or equal
            //  bufferText->addAfter( string_format("%s_end:\n",nd->target.c_str()));
            compo2 = bf; // "bf";
            break;
        case TokenDoubleEqual:
            h = numl;
            compop = oeqs; //"oeq.s"; // not equal
            compo2 = bf;   //"bf";
            break;
        case TokenNotEqual:
            h = numl;
            compop = oeqs; //"oeq.s"; // equal
            compo2 = bt;   //"bt";
            break;
        case TokenMoreOrEqualThan:
            compop = oles; //"ole.s"; // less then
            h = numl;
            numl = leftl;
            leftl = h;
            compo2 = bf; //"bf";
            break;
        case TokenMoreThan:
            compop = olts; //"olt.s"; // not equal
            h = numl;
            numl = leftl;
            leftl = h;
            compo2 = bf; //"bf";
            break;
        case TokenLessOrEqualThan:
            h = numl;
            compop = oles; //"ole.s"; // not equal
            compo2 = bf;   //"bf";

            // compo2="bt";
            break;
        default:
            compop = oles; //"ole.s"; // not equal
            compo2 = bf;   //"bf";

            break;
        }
        // bufferText->addAfter(string_format("%s b0,f%d,f%d", compop.c_str(), numl, leftl));
        // bufferText->addAfter(string_format("%s b0,%s_end", compo2.c_str(), nd->getTargetText()));
        bufferText->addAfter(string_format(compop, numl, leftl));
        bufferText->addAfter(string_format(compo2, nd->getTargetText(), "_end"));
        bufferText->addAfter(string_format(movi, h, 1)); //"movi a%d,1", h));
        bufferText->addAfter(string_format("j %s_end_", nd->getTargetText()));
        bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));
        bufferText->addAfter(string_format(movi, h, 0)); //"movi a%d,0", h));
        bufferText->addAfter(string_format("%s_end_:", nd->getTargetText()));
        register_numl.increase();
    }
    else
    {

        switch (nd->type)
        {
        case TokenLessThan:
            h = numl;
            compop = bge; //"bge"; // greater or equal blt
            //  bufferText->addAfter( string_format("%s_end:\n",nd->target.c_str()));
            break;
        case TokenDoubleEqual:
            h = numl;
            compop = bne; //"bne"; // not equal beq
            break;
        case TokenNotEqual:
            h = numl;
            compop = beq; //"beq"; // equal
            break;
        case TokenMoreOrEqualThan:
            h = numl;
            compop = blt; //"blt"; // less then
            break;
        case TokenMoreThan:
            compop = bge; //"bge"; // not equal
            h = numl;
            numl = leftl;
            leftl = h;
            break;
        case TokenLessOrEqualThan:
            compop = blt; //"blt"; // not equal
            h = numl;
            numl = leftl;
            leftl = h;
            break;
        default:
            compop = blt; //"blt"; // not equal
            break;
        }

        // bufferText->addAfter(string_format("%s%s a%d,a%d,%s_end", compop.c_str(), _add.c_str(), numl, leftl, nd->getTargetText()));
        bufferText->addAfter(string_format(compop, branchSuffix(compop, _add), numl, leftl, nd->getTargetText(), "_end"));
        bufferText->addAfter(string_format(movi, h, 1)); //"movi a%d,1", h));
        bufferText->addAfter(string_format("j %s_end_", nd->getTargetText()));
        bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));
        bufferText->addAfter(string_format(movi, h, 0)); //"movi a%d,0", h));
        bufferText->addAfter(string_format("%s_end_:", nd->getTargetText()));
       
        register_numl.increase();
    }
    if(_add!=NULL)
    free(_add);
    nd->_vartype = __int__; // the 0 or 1
    // f = f + g.f;
}

// A branch of ?: is brought to the type the expression is computed in, as
// the other one is (`float f = c ? n : 0.5;` left the int n in its register).
static void branchType(NodeToken *branch)
{
    varType *v = branch->getVarTypeObj();
    if (v != NULL && v->_varType != __none__ && (!branch->isPointer || branch->children_size() > 0) && !branch->asPointer &&
        (globalType.get() == __float__) != (v->_varType == __float__))
        translateType(globalType.get(), v->_varType, register_numl.get());
}

void _visitternaryIfNode(NodeToken *nd)
{
    // Positions the condition and both branches push onto bufferText->sp
    // are dropped at the end -- see the end of this function.
    int spDepthAtEntry = bufferText->sp._stack.size();

    // A comparison (or && of them) as the condition branches straight to
    // the false arm, as in an if, rather than being computed as 0/1 first.
    NodeToken *cond = nd->getChildPtr(0);
    while (cond->_nodetype == comparatorNode && cond->children_size() == 1)
        cond = cond->getChildPtr(0);
    char *falseTarget = string_format("%s_f", nd->getTargetText());
    bool branches = isTestChain(cond);
    if (branches)
    {
        emitTestChain(cond, falseTarget);
    }
    else
    {
        register_numl.duplicate();
        nd->getChildPtr(0)->visitNode();
        register_numl.pop();
        bufferText->addAfter(string_format("beqz a%d,%s_end", register_numl.get(), falseTarget));
    }

    register_numl.duplicate();
    nd->getChildPtr(1)->visitNode();
    register_numl.pop();
    branchType(nd->getChildPtr(1));
    bufferText->addAfter(string_format("j %s_end", nd->getTargetText()));
    bufferText->addAfter(string_format("%s_end:", falseTarget));
    free(falseTarget);

    register_numl.duplicate();
    nd->getChildPtr(2)->visitNode();
    register_numl.pop();
    branchType(nd->getChildPtr(2));
    bufferText->addAfter(string_format("%s_end:", nd->getTargetText()));

    // Leave things the way any other expression does, so the expression
    // around this one keeps working:
    //  - the result occupies register_numl.get(): move past it, as a leaf
    //    does once it has loaded its value. Otherwise the next operand of
    //    an enclosing binary operator is evaluated into the same
    //    register: `(c ? 1 : 1) * 6` computed 6 * 6.
    //  - exactly one position, after the whole conditional, on top of
    //    bufferText->sp. The branches' own positions left in between made
    //    a store's address computation land inside one branch, where the
    //    other path skips it: in `x = (c ? a : b) * 6;` the `l32r` loading
    //    x's address ended up in the first branch only.
    while (bufferText->sp._stack.size() > spDepthAtEntry)
        bufferText->sp.pop();
    bufferText->sp.push(bufferText->get());
    register_numl.decrease();
}

void _visitcallConstructorNode(NodeToken *nd)
{
    // getVarTypeObj()->total_size (the struct's own per-instance byte
    // size, shared by the type -- NOT specific to this array
    // declaration) is 0 for a struct with no data members (a
    // constructor-only struct, e.g. one that only calls printfln()/does
    // other side effects). nd->_total_size (this array's total byte
    // footprint = element_count * that per-instance size) is then *also*
    // unavoidably 0, since count*0==0 regardless of count -- so this used
    // to be a genuine 0/0 integer division, undefined behavior in C++.
    // On host (ARM64) that silently evaluates to 0, masking it; compiled
    // for Xtensa/ESP32 (no hardware integer divide, so this routes
    // through a software libgcc division routine at actual script-
    // compile time, since Parser::parse() itself runs on-device),
    // divide-by-zero behavior is implementation-defined and was
    // confirmed to produce a real, reproduced-on-hardware crash (Guru
    // Meditation Error: InstrFetchProhibited, PC=0x00000000) for exactly
    // this case. Guarding the divisor to at least 1 makes this
    // deterministic instead: size still comes out 0 (the array's own
    // element count is unrecoverable once multiplied by a 0-byte
    // per-instance size -- a separate, pre-existing limitation, not
    // fixed here), so only the first element's constructor still runs,
    // but safely, with no UB.
    int size = nd->_total_size / (nd->getVarTypeObj()->total_size > 0 ? nd->getVarTypeObj()->total_size : 1);

    if (nd->stack_pos > 0)
    {
        emitAddImmediate(5, 1, nd->stack_pos);
    }
    else
    {
        bufferText->addAfter(string_format("l32r a5,@_%s", nd->getText()));
    }
    if (size > 1)
    {
        bufferText->addAfter(string_format(movi, 6, 0)); //"movi a6,0");
        bufferText->addAfter(string_format("loop_label_%d:", for_if_num2));
    }
    bufferText->addAfter(string_format(mov, 10, 5)); //"mov a10,a5");
    // bufferText->addAfter("mov a10,a2");
    bufferText->addAfter(string_format("call8 @_%s._@%s()", nd->getVarTypeObj()->varName, nd->getVarTypeObj()->varName));
    if (size > 1)
    {
        bufferText->addAfter(string_format(addi, 5, 5, nd->getVarTypeObj()->total_size));
        bufferText->addAfter(string_format(addi, 6, 6, 1)); //"addi a6,a6,1");
        bufferText->addAfter(string_format(movi, 7, size));

        bufferText->addAfter(string_format("bne a7,a6,loop_label_%d", for_if_num2));
        for_if_num2++;
    }
}
void _visitUnknownNode(NodeToken *nd) {}

void translateType(varTypeEnum to, varTypeEnum from, int regnum)

{
    // printf("to:%s from: %s\n",varTypeEnumNames[to].c_str(),varTypeEnumNames[from].c_str());
    // if(to==__none__)
    //       to=__int__;
    if (to == __none__ or from == to)
        return;
    if (to == __ffloat__ || from == __ffloat__)
    {
        // The FP conversions' scale is 4 bits (at most 2^15), so the 16th
        // bit goes through a 1-bit shift -- the lowest fraction bit is
        // lost converting from/to float at run time (literals are exact).
        bool fromInt = from != __float__ && from != __none__ && from != __void__ && from != __CRGB__ &&
                       from != __CRGBW__ && from != __Args__;
        bool toInt = to != __float__ && to != __void__ && to != __CRGB__ && to != __CRGBW__ && to != __Args__;
        if (to == __ffloat__ && from == __float__)
        {
            bufferText->addAfterNoDouble(string_format("trunc.s a%d,f%d,%d", regnum, regnum, FFLOAT_FRAC_BITS - 1));
            bufferText->addAfterNoDouble(string_format("slli a%d,a%d,1", regnum, regnum));
        }
        else if (to == __ffloat__ && fromInt)
        {
            bufferText->addAfterNoDouble(string_format("slli a%d,a%d,%d", regnum, regnum, FFLOAT_FRAC_BITS));
        }
        else if (from == __ffloat__ && to == __float__)
        {
            bufferText->addAfterNoDouble(string_format("srai a9,a%d,1", regnum));
            bufferText->addAfterNoDouble(string_format("float.s f%d,a9,%d", regnum, FFLOAT_FRAC_BITS - 1));
        }
        else if (from == __ffloat__ && toInt)
        {
            // Toward zero, as from float: add 2^16-1 first when negative
            // (the sign mask's low 16 bits).
            bufferText->addAfterNoDouble(string_format("srai a9,a%d,31", regnum));
            bufferText->addAfterNoDouble(string_format("extui a9,a9,0,%d", FFLOAT_FRAC_BITS));
            bufferText->addAfterNoDouble(string_format("add a%d,a%d,a9", regnum, regnum));
            bufferText->addAfterNoDouble(string_format("srai a%d,a%d,%d", regnum, regnum, FFLOAT_FRAC_BITS));
        }
        return;
    }
    switch (to)
    {
    case __float__:
        // bufferText->sp.pop();
        bufferText->addAfterNoDouble(string_format(floats, regnum, regnum));
        // bufferText->sp.push(bufferText->get());
        break;
    case __int__:
        switch (from)
        {
        case __float__:
            //  bufferText->sp.pop();
            bufferText->addAfterNoDouble(string_format(truncs, regnum, regnum));
            // bufferText->sp.push(bufferText->get());
            break;
        default:
            break;
        }
        break;
    case __uint8_t__:
        switch (from)
        {
        case __float__:
            //  bufferText->sp.pop();
            bufferText->addAfterNoDouble(string_format(truncs, regnum, regnum));
            // bufferText->sp.push(bufferText->get());
            break;
        default:
            break;
        }
        break;

    default:
        switch (from)
        {
        case __float__:
            //  bufferText->sp.pop();
            bufferText->addAfterNoDouble(string_format(truncs, regnum, regnum));
            // bufferText->sp.push(bufferText->get());
            break;
        default:
            break;
        }
        break;
        break;
    }
}

char *_numToBytes(uint32_t __num)
{
    char *val = string_format(bytes, 4);
    uint8_t c = __num & 0xff;
    val = str_concat("%s %02x", val, c);

    // val=val+'A';
    __num = __num / 256;
    c = __num & 0xff;
    val = str_concat("%s %02x", val, c);
    //  val = val + " " + string_format("%02x", c);
    // val=val+'A';
    __num = __num / 256;
    c = __num & 0xff;
    val = str_concat("%s %02x", val, c);
    // val = val + " " + string_format("%02x", c);
    //  val=val+'A';
    __num = __num / 256;
    c = __num & 0xff;
    val = str_concat("%s %02x", val, c);
    // val = val + " " + string_format("%02x", c);
    return val;
}

// True if `nd` or anything below it is a call.
static bool containsCall(NodeToken *nd)
{
    if (nd == NULL)
        return false;
    if (nd->_nodetype == callFunctionNode || nd->_nodetype == extCallFunctionNode)
        return true;
    for (int i = 0; i < nd->children_size(); i++)
        if (containsCall(nd->getChildPtr(i)))
            return true;
    return false;
}

// Largest argument count of any call in `nd`'s subtree (0 if none).
static int largestNestedCall(NodeToken *nd)
{
    if (nd == NULL)
        return 0;
    int best = 0;
    // a power computed by the script is a call to a routine, which writes
    // any of the argument registers
    int written;
    if (nd->_nodetype == binOpNode && nd->type == TokenPower && nd->children_size() == 2 &&
        !writtenPower(nd->getChildPtr(1), written))
        best = 6;
    if ((nd->_nodetype == callFunctionNode || nd->_nodetype == extCallFunctionNode) && nd->children_size() > 2)
        best = nd->getChildPtr(2)->children_size();
    for (int i = 0; i < nd->children_size(); i++)
    {
        int k = largestNestedCall(nd->getChildPtr(i));
        if (k > best)
            best = k;
    }
    return best;
}

// An argument whose value can be loaded straight into a given register
// without touching any other: a number, or a plain (unindexed, non-float)
// variable. Arguments arrive wrapped in a changeTypeNode.
static bool isTrivialArgument(NodeToken *arg)
{
    if (arg == NULL)
        return false;
    NodeToken *e = arg;
    if (e->_nodetype == changeTypeNode && e->children_size() == 1)
        e = e->getChildPtr(0);
    if (e->children_size() != 0 || e->isPointer || e->asPointer)
        return false;
    if (e->getVarTypeObj() != NULL && e->getVarTypeObj()->_varType == __float__)
        return false;
    return e->_nodetype == numberNode || e->_nodetype == globalVariableNode ||
           e->_nodetype == localVariableNode || e->_nodetype == localVariableNodeAsRegister;
}

// Whether a call inside one of the arguments has enough of its own to write
// the register of an argument to its right, already evaluated.
static bool nestedCallOverwrites(NodeToken *args)
{
    for (int j = 0; j < args->children_size(); j++)
        if (j + 1 < args->children_size() && largestNestedCall(args->getChildPtr(j)) > j + 1)
            return true;
    return false;
}

// An ffloat among the values of a printf-like function's `...`: passed as
// the float it stands for (its bits, as a float there), which %f prints.
static bool isFfloatVararg(NodeToken *func, NodeToken *args, int i)
{
    NodeToken *params = func->getChildPtr(1), *arg = args->getChildPtr(i);
    if (i < params->children_size())
    {
        varType *p = params->getChildPtr(i)->getVarTypeObj();
        if (p == NULL || p->_varType != __Args__)
            return false;
    }
    if (arg->isPointer || isTruth(arg)) // (`x > 1.0` is 0 or 1)
        return false;
    varType *a = arg->getVarTypeObj();
    return (a != NULL && a->_varType == __ffloat__) || isFfloatExpression(arg);
}

void _visitCallFunctionTemplate(NodeToken *nd, int regbase, bool isExtCall)
{

    bool convert = true;
    bool isArg = false;
    // int nbfloat = 0;
    if (nd == NULL)
    {
        return;
    }
    bool saveinstack[20];
    for (int i = 0; i < 20; i++)
    {
        if (isExtCall)
            saveinstack[i] = false;
        else
            saveinstack[i] = false;
        if (i >= 4)
            saveinstack[i] = true;
    }
    NodeToken *func = nd; //  _functions[nd->target];

    NodeToken *t = nd; // cntx.findFunction(nd->_token);
    if (t == NULL)
    {
        // globalType.pop();
        return;
    }
    // Arguments are evaluated right to left, each straight into its
    // argument register. That is only safe if nothing evaluated after it
    // -- the arguments to its left -- can change that register. Two
    // things can: a call (it sets its own argument registers, and a
    // script function's a2..a7 are our a10..a15), and, when the
    // surrounding expression has already used up the higher temporaries,
    // the temporaries of an ordinary expression, which count down from
    // a15 into the argument registers. `f(f(5, 1), 8)` passed 1 for the
    // 8; `ix(895 + g1, 1)` deep inside an index passed g1 for the 1.
    //
    // So, for the first four arguments (the rest go through the stack as
    // before), unless one is a CRGB:
    //  - a trivial argument (number, plain variable) that has a
    //    non-trivial one to its left is deferred: once everything else
    //    is in place, it is loaded directly into its own register, which
    //    disturbs nothing;
    //  - if two or more arguments are non-trivial, each one is pushed to
    //    the stack as soon as it is evaluated and popped straight into its
    //    argument register just before the call (push/pop are lowered by
    //    optimize.cpp's preserveAcrossCalls() to nested frame slots). They
    //    used to stay in temporaries, which ran the remaining arguments'
    //    temporaries down into a10 in nested calls: `(0 - 120) / dv(g0)`
    //    kept -120 in a10 and lost it to dv()'s own argument (seed 2165);
    //  - a single non-trivial argument is evaluated first and moved into
    //    its register directly, as before: only trivial arguments are
    //    loaded after it.
    // (Saving to the fixed stack slots, which this used to rely on, both
    // missed cases -- arguments 0 and 1 of a script function call were
    // never saved -- and was itself unsafe: the slots are shared by every
    // call in the function, so a nested call saving its own argument i
    // overwrote the outer call's saved argument i.)
    int nargs = nd->getChildPtr(2)->children_size();
    bool orderedArgs = true;
    for (int k = 0; k < nargs && k < func->getChildPtr(1)->children_size(); k++)
    {
        // Unknown (NULL) parameter types -- struct method calls among
        // others -- keep the previous behaviour too.
        varType *ptObj = func->getChildPtr(1)->getChildPtr(k)->getVarTypeObj();
        // a method's `this`, when a call in one argument would overwrite
        // another one already in its register: `s[g.f(2)].f(1)`
        if (k == 0 && ptObj == NULL && func->getChildPtr(1)->getChildPtr(0)->isPointer && nestedCallOverwrites(nd->getChildPtr(2)))
            continue;
        if (ptObj == NULL || ptObj->_varType == __CRGB__ || ptObj->_varType == __CRGBW__)
            orderedArgs = false;
        else if (ptObj->_varType == __Args__)
        {
            // Varargs (printfln) are plain 32-bit values in their
            // registers, a float as its bits, except CRGBs, which take
            // another path below. Without the ordering, `printfln("%d %d", f(1), x)`
            // loaded x into a12 before calling f, whose own a4 is our a12
            // (a loop counter in f printed 3 for x).
            for (int j = k; j < nargs; j++)
            {
                varType *a = nd->getChildPtr(2)->getChildPtr(j)->getVarTypeObj();
                // (a float used to end the ordering too: in
                // `printfln("%f %d %f", x / y, k, r)` with ffloats x and y, the
                // division's routine wrote over r, already in its register)
                if (a == NULL || a->_varType == __CRGB__ || a->_varType == __CRGBW__)
                    orderedArgs = false;
            }
        }
    }
    bool trivialArg[6];
    int nonTrivial = 0;
    for (int k = 0; k < 6; k++)
        trivialArg[k] = k < nargs && k < 4 && isTrivialArgument(nd->getChildPtr(2)->getChildPtr(k)) &&
                        !isFfloatVararg(func, nd->getChildPtr(2), k);
    for (int k = 0; k < nargs && k < 4; k++)
        if (!trivialArg[k])
            nonTrivial++;
    bool deferred[6] = {false, false, false, false, false, false};
    uint32_t held = 0; // bit i: argument i was pushed (see below)
    // Every argument expression visited below pushes buffer positions of
    // its own onto bufferText->sp and nothing pops them. Remember the
    // depth here so they can be dropped once the call is emitted -- see
    // the end of this function.
    int spDepthAtEntry = bufferText->sp._stack.size();

    // Temporaries above register_numl.get() hold values of the
    // expression this call is part of. This call's argument registers
    // a10..a(10+n-1) can reach into them -- `x + f(1, 2, 3, 4, 5, 6)`
    // with x in a15, or an outer call holding arguments in a14/a15 -- and
    // setting them up would destroy those values before
    // preserveAcrossCalls() (which saves right before the call) could
    // save them. Spill each one before the arguments are set up and fill
    // it back after the call; preserveAcrossCalls() turns the spill/fill
    // pseudo-instructions into stack stores and loads with nested slots.
    // a10 too when it is one of them: `0 - (dv(1) + 1)` deep in nested
    // calls held the 0 in a10 while dv(1) took its argument and returned
    // there (seed 11268). It carries the result, so its fill waits for
    // the caller to read that (resultFillPending).
    int spilledRegs[6];
    int spilledCount = 0;
    bool spillResult = register_numl.get() < regbase;
    if (spillResult)
        bufferText->addAfter(string_format("spill a%d", regbase));
    {
        int callArgs = nd->getChildPtr(2)->children_size();
        if (callArgs > 6)
            callArgs = 6;
        int firstLive = register_numl.get() + 1;
        if (firstLive < regbase + 1)
            firstLive = regbase + 1;
        for (int r = firstLive; r <= regbase + callArgs - 1 && r <= 15; r++)
        {
            bufferText->addAfter(string_format("spill a%d", r));
            spilledRegs[spilledCount++] = r;
        }
    }
    // printf(" %s %d %d\n",nd->_token->text.c_str(),  t->children_size(),t->getChildPtr(1)->children_size());
    // for (int i = 0; i < t->getChildPtr(1)->children_size(); i++)

    // printf("number of arg %s %d\r\n", nd->getTokenText(), nd->findMaxArgumentSize());
    for (int i = t->getChildPtr(2)->children_size() - 1; i >= 0; i--)
    {
        // printf("***number of arg %d %d\r\n", i, nd->getChildPtr(2)->getChildPtr(i)->findMaxArgumentSize());
        bool save_in_stack = false;
        for (int j = 0; j < i; j++)
        {
            if (nd->getChildPtr(2)->getChildPtr(j)->findMaxArgumentSize() - 1 >= i)
            {
                save_in_stack = true;
            }
        }
        if (isExtCall)
        {
            if (i == 0)
                save_in_stack = false;
        }
        else
        {
            if (i < 2)
                save_in_stack = false;
        }
        saveinstack[i] = save_in_stack;
        if (i >= 4)
        {
            save_in_stack = true;
            saveinstack[i] = true;
        }
        if (i >= 6)
        {
            save_in_stack = false;
            saveinstack[i] = false;
        }
        bool hold = false;
        if (orderedArgs && i < 4)
        {
            // The ordering above replaces the stack slots for these.
            save_in_stack = false;
            saveinstack[i] = false;
            bool nonTrivialToTheLeft = false;
            for (int j = 0; j < i; j++)
                if (!trivialArg[j])
                    nonTrivialToTheLeft = true;
            if (trivialArg[i] && nonTrivialToTheLeft)
            {
                deferred[i] = true;
                continue;
            }
            hold = !trivialArg[i] && nonTrivial >= 2;
        }
        else if (i >= 6 && i < 20)
        {
            // On the stack, where a call nested to the left with as many
            // arguments puts its own: parked until just before the call.
            for (int j = 0; j < i; j++)
                if (largestNestedCall(nd->getChildPtr(2)->getChildPtr(j)) > i)
                    hold = true;
        }
        else if (i >= 4 && i < 6)
        {
            // The fifth and sixth arguments still go through the fixed
            // stack slots at a1+_START_2+4*i -- one set per function. A
            // call nested in an argument to the left, if it also has an
            // argument i, saves that into the same slot before this one is
            // reloaded. Keep this one in a temporary instead in exactly
            // that case.
            for (int j = 0; j < i; j++)
                if (largestNestedCall(nd->getChildPtr(2)->getChildPtr(j)) > i)
                    hold = true;
            if (hold)
            {
                save_in_stack = false;
                saveinstack[i] = false;
            }
        }
        if (t->getChildPtr(2)->getChildPtr(i)->isPointer)
        {
            // An address is an int whatever the expression the call is in:
            // `ffloat r = f(&b[2]);` shifted the address as an int going
            // to an ffloat, and f read 65536 times too far.
            register_numl.duplicate();
            globalType.push(__int__);
            nd->getChildPtr(2)->getChildPtr(i)->visitNode();
            globalType.pop();
            register_numl.pop();
            if (hold)
            {
                bufferText->addAfter(string_format("push a%d", register_numl.get()));
                held |= 1u << i;
            }
            else if (save_in_stack == true)
            {
                bufferText->addAfter(string_format("s32i a%d,a1,%d", register_numl.get(), i * 4 + _START_2));
            }
            else if (i >= 6) // past the registers, on the stack
            {
                bufferText->addAfter(string_format("s32i a%d,a1,%d", register_numl.get(), (i - 6) * 4));
            }
            else
            {
                bufferText->addAfter(string_format("mov a%d,a%d", regbase + i, register_numl.get()));
            }
        }
        else

        {
            if (i < func->getChildPtr(1)->children_size())
            {
                if (func->getChildPtr(1)->getChildPtr(i)->getVarTypeObj()->_varType == __Args__)
                    convert = false;

                register_numl.duplicate();
                globalType.push(func->getChildPtr(1)->getChildPtr(i)->getVarTypeObj()->_varType);
                nd->getChildPtr(2)->getChildPtr(i)->visitNode();
                register_numl.pop();
            }
            else
            {
                register_numl.duplicate();
                // globalType.push(t->getChildPtr(2)->getChildPtr(i)->getVarTypeObj()->_varType);
                nd->getChildPtr(2)->getChildPtr(i)->visitNode();
                register_numl.pop();
            }
            if (isFfloatVararg(func, nd->getChildPtr(2), i) &&
                nd->getChildPtr(2)->getChildPtr(i)->getVarTypeObj() != NULL &&
                nd->getChildPtr(2)->getChildPtr(i)->getVarTypeObj()->_varType == __ffloat__)
            {
                translateType(__float__, __ffloat__, register_numl.get());
                bufferText->addAfter(string_format("rfr a%d,f%d", register_numl.get(), register_numl.get()));
            }
            else if (nd->getChildPtr(2)->getChildPtr(i)->getVarTypeObj() != NULL and convert)
                translateType(globalType.get(), nd->getChildPtr(2)->getChildPtr(i)->getVarTypeObj()->_varType, register_numl.get());
            varTypeEnum _vartype;
            NodeToken *l;
            if (i < func->getChildPtr(1)->children_size())
            {
                l = func->getChildPtr(1);
                _vartype = func->getChildPtr(1)->getChildPtr(i)->getVarTypeObj()->_varType;
                if (_vartype == __Args__)
                {
                    _vartype = t->getChildPtr(2)->getChildPtr(i)->getVarTypeObj()->_varType;
                    isArg = true;
                    /*
                    bufferText->pop();
                    bufferText->addAfter(string_format("l32i a12,a8"));
                     bufferText->addAfter(string_format("mov a12,a8"));
                     bufferText->addAfter(string_format("addi a8,a8,4"));
                     bufferText->addAfter(string_format("mov a13,a8"));
                     */
                }
            }
            else
            {
                l = t->getChildPtr(2);
                _vartype = t->getChildPtr(2)->getChildPtr(i)->getVarTypeObj()->_varType;
            }

            if (_vartype == __float__)
            {
                // A float in the `...` of a printf-like function goes as
                // its 32-bit pattern too, like the floats after it (the
                // runtime's printf reads %f that way). This position used
                // to pass nothing: printfln("%f", x) printed garbage.
                if (hold)
                {
                    // Float arguments travel as their bits in an a-register.
                    bufferText->addAfter(string_format("rfr a9,f%d", register_numl.get()));
                    bufferText->addAfter("push a9");
                    held |= 1u << i;
                }
                else if (save_in_stack == true)
                {
                    bufferText->addAfter(string_format("ssi f%d,a1,%d", register_numl.get(), i * 4 + _START_2));
                }
                else if (i >= 6) // past the registers, on the stack
                {
                    bufferText->addAfter(string_format("ssi f%d,a1,%d", register_numl.get(), (i - 6) * 4));
                }
                else
                {
                    bufferText->addAfter(string_format("rfr a%d,f%d", regbase + i, register_numl.get()));
                }
            }
            else if (l->getChildPtr(i)->getVarTypeObj()->_varType == __CRGB__ or l->getChildPtr(i)->getVarTypeObj()->_varType == __CRGBW__)
            {
                // bufferText->addAfter( bufferText->sp.pop(),string_format("mov a%d,a%d", 10 + i, register_numl.get()));
                if (t->getChildPtr(2)->getChildPtr(i)->getChildPtr(0)->_nodetype == numberNode)
                {

                    if (save_in_stack == true)
                    {
                        for (int k = 0; k < 3; k++)
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("s8i a%d,a1,%d", register_numl.get(), i * 4 + _START_2 + k));
                        }
                        // bufferText->addAfter(string_format("l32i a%d,a1,%d",10+i,i * 4 + _START_2));
                    }

                    else
                    {
                        for (int k = 2; k >= 0; k--)
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("s8i a%d,a1,%d", register_numl.get(), i * 4 + _START_2 + k));
                        }
                        bufferText->addAfter(string_format("l32i a%d,a1,%d", regbase + i, i * 4 + _START_2));
                    }
                }
                else
                {

                    for (int k = 0; k < t->getChildPtr(2)->getChildPtr(i)->getChildPtr(0)->getVarTypeObj()->size; k++)
                    {
                        // bufferText->addAfter(string_format("mov a15,a10"));
                        // bufferText->addAfter(bufferText->sp.pop(),string_format("slli a%d,a%d,%d", 10+i,register_numl.get(),  k* 8));
                        // register_numl--;
                        bufferText->pop();
                    }
                    if (t->getChildPtr(2)->getChildPtr(i)->getChildPtr(0)->_nodetype == callFunctionNode)
                    {
                        if (save_in_stack == true)
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("l32i a%d,a8,0", regbase + i));
                            bufferText->addAfter(string_format("s32i a%d,a1,%d", regbase + i, i * 4 + _START_2));
                        }
                        else
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("l32i a%d,a8,0", 10 + i));
                        }
                    }
                    if (t->getChildPtr(2)->getChildPtr(i)->getChildPtr(0)->_nodetype == extCallFunctionNode)
                    {
                        if (save_in_stack == true)
                        {
                            // bufferText->addAfter(bufferText->sp.pop(), string_format("mov a%d,a10", 10 + i));
                            bufferText->addAfter(string_format("s32i a10,a1,%d", i * 4 + _START_2));
                        }
                        else
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("mov a%d,a10", regbase + i));
                        }
                    }
                    else if (t->getChildPtr(2)->getChildPtr(i)->getChildPtr(0)->_nodetype == localVariableNode)
                    {
                        if (save_in_stack == true)
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("l32i a%d,a1,%d", regbase + i, t->getChildPtr(0)->getChildPtr(i)->getChildPtr(0)->stack_pos));
                            bufferText->addAfter(string_format("s32i a%d,a1,%d", regbase + i, i * 4 + _START_2));
                        }
                        else
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("l32i a%d,a1,%d", regbase + i, t->getChildPtr(0)->getChildPtr(i)->getChildPtr(0)->stack_pos));
                        }
                    }
                    else if (t->getChildPtr(2)->getChildPtr(i)->getChildPtr(0)->_nodetype == globalVariableNode)
                    {
                        // tobe done
                        if (save_in_stack == true)
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("l32i a%d,a5,0", regbase + i));
                            bufferText->addAfter(string_format("s32i a%d,a1,%d", regbase + i, i * 4 + _START_2));
                        }
                        else
                        {
                            bufferText->addAfter(bufferText->sp.pop(), string_format("l32i a%d,a5,0", regbase + i));
                        }
                    }
                }
            }

            else
            {
                if (i < func->getChildPtr(1)->children_size() && !func->getChildPtr(1)->getChildPtr(i)->isPointer &&
                    needsNarrowing(_vartype, nd->getChildPtr(2)->getChildPtr(i)))
                    bufferText->addAfter(narrowLine(_vartype, register_numl.get(), register_numl.get()));
                if (hold)
                {
                    bufferText->addAfter(string_format("push a%d", register_numl.get()));
                    held |= 1u << i;
                }
                else if (save_in_stack == true)
                {
                    bufferText->addAfter(string_format("s32i a%d,a1,%d", register_numl.get(), i * 4 + _START_2));
                }
                else
                {
                    // to change
                    if (i >= 6)
                    {
                        bufferText->addAfter(string_format("s32i a%d,a1,%d", register_numl.get(), (i - 6) * 4));
                    }
                    else
                    {
                        bufferText->addAfter(string_format("mov a%d,a%d", regbase + i, register_numl.get()));
                    }
                }
            }

            globalType.pop();
        }
    }

    // Held arguments, straight from their stack slots into their
    // argument registers. They were pushed as they were evaluated, right
    // to left, so they come back left to right.
    for (int i = 0; i < 6; i++)
        if ((held >> i) & 1)
            bufferText->addAfter(string_format("pop a%d", regbase + i));
    for (int i = 6; i < 20; i++)
        if ((held >> i) & 1)
        {
            bufferText->addAfter("pop a9");
            bufferText->addAfter(string_format("s32i a9,a1,%d", (i - 6) * 4));
        }

    // Deferred trivial arguments, loaded straight into their registers.
    for (int i = 0; i < 6; i++)
    {
        if (!deferred[i])
            continue;
        // A vararg has no parameter type to convert to: passed as is.
        bool typed = i < func->getChildPtr(1)->children_size() &&
                     func->getChildPtr(1)->getChildPtr(i)->getVarTypeObj() != NULL &&
                     func->getChildPtr(1)->getChildPtr(i)->getVarTypeObj()->_varType != __Args__;
        if (typed)
            globalType.push(func->getChildPtr(1)->getChildPtr(i)->getVarTypeObj()->_varType);
        register_numl.push(regbase + i);
        nd->getChildPtr(2)->getChildPtr(i)->visitNode();
        register_numl.pop();
        if (typed)
        {
            if (nd->getChildPtr(2)->getChildPtr(i)->getVarTypeObj() != NULL)
                translateType(globalType.get(), nd->getChildPtr(2)->getChildPtr(i)->getVarTypeObj()->_varType, regbase + i);
            if (!func->getChildPtr(1)->getChildPtr(i)->isPointer && needsNarrowing(globalType.get(), nd->getChildPtr(2)->getChildPtr(i)))
                bufferText->addAfter(narrowLine(globalType.get(), regbase + i, regbase + i));
            globalType.pop();
        }
    }

    // bufferText->end();
    for (int i = 0; i < nd->getChildPtr(2)->children_size(); i++)
    {
        if (i < 7)
        {
            if (saveinstack[i] == true)
            {
                varType *v;
                if (i < func->getChildPtr(1)->children_size())
                    v = func->getChildPtr(1)->getChildPtr(i)->getVarTypeObj();
                else
                    v = nd->getChildPtr(2)->getChildPtr(i)->getVarTypeObj();
                if (v->_varType == __none__)
                {
                    v = &_varTypes[__uint32_t__];
                }

                // the slot holds a whole register (s32i/ssi): a char * used
                // to be reloaded with the char type's l8ui, passing one byte
                // of the string's address
                (void)v;
                bufferText->addAfter(string_format(l32i, regbase + i, 1, i * 4 + _START_2));
            }
        }
    }

    if (isExtCall)
    {
        bufferText->addAfter(string_format("callExt a8,@_%s", nd->getText()));
#if ASM_TARGET_RISCV
        {
            // C passes floats in registers of their own there
            uint32_t floats = 0;
            NodeToken *parameters = func->getChildPtr(1);
            for (int i = 0; i < parameters->children_size() && i < 31; i++)
            {
                varType *type = parameters->getChildPtr(i)->getVarTypeObj();
                if (type != NULL && type->_varType == __float__ && !parameters->getChildPtr(i)->isPointer)
                    floats |= 1u << i;
            }
            varType *result = func->getChildPtr(0)->getVarTypeObj();
            if (result != NULL && result->_varType == __float__ && !func->getChildPtr(0)->isPointer)
                floats |= 1u << 31;
            char *label = string_format("@_%s", nd->getText());
            riscvExternalFloats(label, floats);
            free(label);
        }
#endif
    }
    else
    {
        // bufferText->addAfter(string_format("mov a10,a2"));
        bufferText->addAfter(string_format("call8 @_%s", nd->getText()));
    }
    for (int k = spilledCount - 1; k >= 0; k--)
        bufferText->addAfter(string_format("fill a%d", spilledRegs[k]));
    resultFillPending = spillResult;
    // A call has to leave bufferText->sp the way any other expression
    // does: nothing but the position(s) of its own result on top of what
    // was there before. The store visitors rely on that -- they pop one
    // position per stored component, then insert an array element's
    // address computation at the position underneath, which is meant to
    // be the statement's start (ahead of the whole right-hand side).
    // With the arguments' positions left in between, that was a position
    // inside the call sequence instead: `arr[i, j] = 160 + f(x);` got
    // its index code between the argument setup and the call (reusing
    // the register holding 160), and `arr[i, j] = f(x);` right after the
    // call (reusing a10 before the result was read out of it).
    while (bufferText->sp._stack.size() > spDepthAtEntry)
        bufferText->sp.pop();
    bufferText->sp.push(bufferText->get());

    return;
}
