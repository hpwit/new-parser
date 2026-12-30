#include "asm_parser.h"
#include "asm_encoders.h"
#include "string_functions.h"
#include "vect.h"
#include "parser.h"
#include "compile_progress.h"
#include "asm_pie.h"
#include "asm_riscv.h"
#include "name_index.h"
#include "split_result.h"
#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO_ARCH_ESP32)
#include "sdkconfig.h"
#define ASM_PIE_ON_TARGET 1
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ALIGN_INSTR 4
#define ALIGN_DATA 4
#define ALIGN_VECTOR 16

static asm_error_message_struct asm_Error;
static uint8_t *tmp_exec = NULL;
static uint8_t *tmp_binary_data = NULL;
static uint8_t *binary_header = NULL;
static uint32_t _address_instr = 0;
static uint32_t _address_data = 0;
static uint32_t _tmp_data_address = 0;
// 32 bits: a large script's code passes 64KB (the sizes wrapped round,
// and the buffer below came out too small)
static uint32_t _instr_size = 0;
static uint32_t tmp_instr_size = 0;
static uint32_t _data_size = 0; // globals can pass 64KB
static uint32_t tmp_data_size = 0;
static uint32_t binary_header_size = 0;
static parsedLines _asm_parsed;

// Truncates `s` at the first "//" and strips leading/trailing whitespace,
// in place. Returns a pointer into `s` (possibly offset past leading
// whitespace) -- not a fresh allocation, so callers must keep their own
// copy of `s` if they need to free() it later.
static char *trim(char *s)
{
    char *comment = strstr(s, "//");
    if (comment)
        *comment = 0;
    int len = (int)strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\n' || s[len - 1] == '\r' || s[len - 1] == '\t'))
        s[--len] = 0;
    char *start = s;
    while (*start == ' ' || *start == '\n' || *start == '\r' || *start == '\t')
        start++;
    return start;
}

// The jump-offset functions, by their number in an assembled line
// (asmJumpRef, asm_types.h); 0 is none.
static const asmJumpFunction kJumpFunctions[] = {NULL,      jump_bnez, jump_loop, jump_j,    jump_blt,
                                                 jump_bge,  jump_beq,  jump_bne,  jump_l32r, jump_call8};

uint8_t asmJumpNumber(asmJumpFunction function)
{
    for (uint8_t k = 0; k < sizeof(kJumpFunctions) / sizeof(kJumpFunctions[0]); k++)
        if (kJumpFunctions[k] == function)
            return k;
    assert(!"a jump function that is not in kJumpFunctions");
    return 0;
}

asmJumpFunction asmJumpOfNumber(uint8_t number)
{
    return number < sizeof(kJumpFunctions) / sizeof(kJumpFunctions[0]) ? kJumpFunctions[number] : NULL;
}

static result_parse_line *getInstrAtPos(int pos) { return _asm_parsed.getChildAtPos(pos); }

// Appends `operande` to asm_parsed and encodes it into tmp_exec, handling
// Xtensa's variable-width (2 or 3 byte) instruction alignment: labels
// marked `align` must land on a 4-byte boundary, so a 2/3/5-byte run of
// nop padding is inserted first if needed.
static void addInstr(result_parse_line operande, parsedLines *asm_parsed)
{
    if (operande.op != opCodeType::data && operande.op != opCodeType::number)
    {
        operande.address = _address_instr;
        if (operande.align)
        {
            int add_size = 0;
            uint32_t unst_local;
            int op = (_address_instr % ALIGN_INSTR);
            switch (op)
            {
            case 2:
                add_size = 2;
                unst_local = 0xF03D;
                memcpy(tmp_exec + operande.address, &unst_local, 2);
                break;
            case 1:
                add_size = 3;
                unst_local = 0x0020F0;
                memcpy(tmp_exec + operande.address, &unst_local, 3);
                break;
            case 3:
                add_size = 5;
                unst_local = 0x0020F0;
                memcpy(tmp_exec + operande.address, &unst_local, 3);
                unst_local = 0xF03D;
                memcpy(tmp_exec + operande.address + 3, &unst_local, 2);
                break;
            default:
                add_size = 0;
                break;
            }
            operande.address += add_size;
        }
        else if (operande.loopStart && (_address_instr % ALIGN_INSTR == 0 || _address_instr % ALIGN_INSTR == 3))
        {
            // the body starts 3 bytes on: at +3 or +2 it would straddle
            uint32_t nop_n = 0xF03D;
            memcpy(tmp_exec + operande.address, &nop_n, 2);
            operande.address += 2;
        }
        else if (operande.noCross && _address_instr % ALIGN_INSTR >= 2)
        {
            // at +2 or +3 a 3-byte instruction straddles the word; a nop.n
            // moves it to +0 or +1
            uint32_t nop_n = 0xF03D;
            memcpy(tmp_exec + operande.address, &nop_n, 2);
            operande.address += 2;
        }
        memcpy(tmp_exec + operande.address, &operande.bincode, operande.size);
        _address_instr = operande.address + operande.size;
        asm_parsed->push_back(operande);
    }
    else
    {
        // A .bytes reservation (data/number): doesn't emit an instruction,
        // but still reserves 4 bytes of instruction-stream address space --
        // that's the jump-table slot a later l32r/callExt resolves through.
        // The *preceding* label (already pushed, since labels take the `if`
        // branch above) records where this reservation's value lives in the
        // separate data region, via its bincode field.
        // An array of 16 bytes or more starts on a multiple of 16 (the
        // globals' block does too, asm_execute.cpp): where the ESP32-S3's
        // vector loads and stores need it.
        int add_size = 0;
        int reserved = (int)(operande.op == opCodeType::data ? operande.bincode : operande.size);
        int boundary = reserved >= ALIGN_VECTOR ? ALIGN_VECTOR : ALIGN_DATA;
        int op = (int)(_address_data % boundary);
        if (op > 0)
        {
            add_size = boundary - op;
            _address_data += add_size;
        }
        asm_parsed->last()->bincode = _address_data;

        _address_instr += 4;
        if (operande.nameref != EOF_TEXTARRAY)
        {
            operande.address = _address_data;
            memcpy(tmp_binary_data + _tmp_data_address, operande.getText(), operande.size);
            _tmp_data_address += operande.size;
            asm_parsed->push_back(operande);
        }
        _address_data += operande.op == opCodeType::data ? operande.bincode : operande.size;
    }
}

// ---- operand parsing ----

static result_parse_operande parseRegisterLike(char *s, char prefix)
{
    result_parse_operande res;
    res.error.error = 0;
    s = trim(s);
    if (s[0] == prefix && strlen(s) > 1)
    {
        char *endptr = NULL;
        long value = strtol(s + 1, &endptr, 10);
        if (*endptr == 0 && value >= 0 && value <= 15)
        {
            res.value = (int)value;
            return res;
        }
    }
    res.error.error = 1;
    res.error.error_message = string_format("Unknown register %s\n", s);
    return res;
}

static result_parse_operande parseNumberRange(char *s, int min, int max)
{
    result_parse_operande res;
    res.error.error = 0;
    s = trim(s);
    if (strlen(s) > 0)
    {
        char *endptr = NULL;
        long value = strtol(s, &endptr, 10);
        if (*endptr == 0 && value >= min && value <= max)
        {
            res.value = (int)value;
            return res;
        }
    }
    res.error.error = 1;
    res.error.error_message = string_format("incorrect value %s should be between %d and %d\n", s, min, max);
    return res;
}

static result_parse_operande parseHexRange(char *s, uint32_t min, uint32_t max)
{
    result_parse_operande res;
    res.error.error = 0;
    s = trim(s);
    if (strlen(s) > 0)
    {
        char *endptr = NULL;
        long value = strtol(s, &endptr, 10);
        if (*endptr == 0 && (uint32_t)value >= min && (uint32_t)value <= max)
        {
            res.value = (int)value;
            return res;
        }
    }
    res.error.error = 1;
    res.error.error_message = string_format("incorrect value %s should be between %u and %u\n", s, min, max);
    return res;
}

static result_parse_operande parseLabelOperand(char *s)
{
    result_parse_operande res;
    res.error.error = 0;
    s = trim(s);
    if (strlen(s) > 0)
    {
        res.label = s; // non-owning: points into the caller's split token
        return res;
    }
    res.error.error = 1;
    res.error.error_message = string_format("label %s is not valid\n", s);
    return res;
}

static result_parse_operande operandeParse(char *s, operandeType optype)
{
    switch (optype)
    {
    case operandeType::registers:
        return parseRegisterLike(s, 'a');
    case operandeType::floatregisters:
        return parseRegisterLike(s, 'f');
    case operandeType::boolregisters:
        return parseRegisterLike(s, 'b');
    case operandeType::l0_255:
        return parseNumberRange(s, 0, 255);
    case operandeType::lm32_95:
        return parseNumberRange(s, -32, 95);
    case operandeType::lm2048_2047:
        return parseNumberRange(s, -2048, 2047);
    case operandeType::l0_15:
        return parseNumberRange(s, 0, 15);
    case operandeType::l0_32760:
        return parseNumberRange(s, 0, 32760);
    case operandeType::l0_240:
        return parseNumberRange(s, 0, 240);
    case operandeType::l0_31:
        return parseNumberRange(s, 0, 31);
    case operandeType::lm128_127:
        return parseNumberRange(s, -128, 127);
    case operandeType::lm32768_32512:
        // -32768..32512: ADDMI's range (imm8 << 8). 35512 here was a typo --
        // it let 32513..35512 through to a wrong encoding (latent: nothing
        // emits addmi today).
        return parseNumberRange(s, -32768, 32512);
    case operandeType::l1_31:
        return parseNumberRange(s, 1, 31);
    case operandeType::l1_16:
        return parseNumberRange(s, 1, 16);
    case operandeType::l7_22:
        return parseNumberRange(s, 7, 22);
    case operandeType::l0_60:
        return parseNumberRange(s, 0, 60);
    case operandeType::lm64_m4:
        return parseNumberRange(s, -64, -4);
    case operandeType::l0_510:
        return parseNumberRange(s, 0, 510);
    case operandeType::lm8_7:
        return parseNumberRange(s, -8, 7);
    case operandeType::l0_1020:
        return parseNumberRange(s, 0, 1020);
    case operandeType::lm1_15:
        return parseNumberRange(s, -1, 15);
    case operandeType::l0_FFFFFFFF:
        return parseHexRange(s, 0, 0xFFFFFFFF);
    case operandeType::label:
        return parseLabelOperand(s);
    }
    result_parse_operande res;
    res.error.error = 1;
    res.error.error_message = (char *)"Unknown operande";
    return res;
}

static result_parse_line parseOperandesV(char *str, int nboperande, const operandeType *optypes, int size,
                                          uint32_t (*createbin)(uint32_t *val), uint32_t *outValues)
{
    result_parse_line result;
    uint32_t *values = outValues;
    values[0] = values[1] = values[2] = values[3] = 0;
    asm_Error.error = 0;
    result.align = false;
    result.size = size;

    if (nboperande == 0)
    {
        if (createbin)
            result.bincode = createbin(values);
        result.op = opCodeType::standard;
        return result;
    }

    SplitResult operandes(str, ",");
    if (operandes.size() == nboperande)
    {
        for (int i = 0; i < nboperande; i++)
        {
            result_parse_operande res = operandeParse(operandes.get(i), optypes[i]);
            if (res.error.error)
            {
                asm_Error.error = res.error.error;
                asm_Error.error_message = res.error.error_message;
            }
            else
            {
                if (optypes[i] == operandeType::label)
                    result.addText(string_format("%s", res.label));
                values[i] = (uint32_t)res.value;
            }
        }
        if (asm_Error.error == 0 && createbin)
            result.bincode = createbin(values);
    }
    else
    {
        asm_Error.error = 1;
        asm_Error.error_message = string_format("asm_Error:expected %d arguments got %d\n", nboperande, operandes.size());
    }
    result.op = opCodeType::standard;
    return result;
}

static result_parse_line parseOperandes(char *str, int nboperande, const operandeType *optypes, int size,
                                        uint32_t (*createbin)(uint32_t *val))
{
    uint32_t values[4];
    return parseOperandesV(str, nboperande, optypes, size, createbin, values);
}

// The narrow (16-bit) form of an instruction whose fields fit, the wide
// one otherwise: the same line of text either way, so nothing upstream
// changes -- the codegen and the optimizer keep writing "add a5,a6,a7",
// and the assembler packs it in 2 bytes. fits() sees the parsed operand
// values (fits == NULL: always). The jump offsets and the alignment
// padding both work from each line's size, so they follow along.
static result_parse_line parseOperandesNarrow(char *str, int nboperande, const operandeType *optypes,
                                              uint32_t (*wide)(uint32_t *), uint32_t (*narrow)(uint32_t *),
                                              bool (*fits)(uint32_t *))
{
    uint32_t values[4];
    result_parse_line res = parseOperandesV(str, nboperande, optypes, 3, NULL, values);
    if (asm_Error.error != 0)
        return res;
    if (fits == NULL || fits(values))
    {
        res.size = 2;
        res.bincode = narrow(values);
    }
    else
        res.bincode = wide(values);
    return res;
}

static bool fitsAddiN(uint32_t *v)
{
    int32_t imm = (int32_t)v[2];
    return imm == -1 || (imm >= 1 && imm <= 15);
}

static bool fitsMoviN(uint32_t *v)
{
    int32_t imm = (int32_t)v[1];
    return imm >= -32 && imm <= 95;
}

static bool fitsL32iN(uint32_t *v)
{
    return v[2] <= 60 && (v[2] & 3) == 0;
}


// trim() without the mutation: the trimmed text of src in dst. The
// labels findLabel() reads are pooled (asm_text) -- trimming them in
// place would change a pooled string under its hash key.
static const char *trimCopy(char *dst, size_t n, const char *src)
{
    while (*src == ' ' || *src == '\n' || *src == '\r' || *src == '\t')
        src++;
    size_t len = 0;
    while (src[len] && len < n - 1)
    {
        if (src[len] == '/' && src[len + 1] == '/')
            break;
        dst[len] = src[len];
        len++;
    }
    while (len > 0 && (dst[len - 1] == ' ' || dst[len - 1] == '\n' || dst[len - 1] == '\r' || dst[len - 1] == '\t'))
        len--;
    dst[len] = 0;
    return dst;
}

static bool isLabelKind(opCodeType op)
{
    return op == opCodeType::label || op == opCodeType::data_label || op == opCodeType::number_label ||
           op == opCodeType::external_var_label || op == opCodeType::external_call;
}

// The labels seen so far, hashed (FNV-1a, linear probing): what
// findLabel() scanned every parsed line for, per jump and per label's
// duplicate check. Grown as the parse appends lines (the labels a call
// could see are exactly the ones parsed before it, as the scan's were),
// and rebuilt whenever the parsedLines it mirrors changes or starts over.
static struct
{
    parsedLines *owner;
    int scanned;
    uint32_t cap;   // a power of two, or 0
    uint32_t used;
    // 4 bytes a slot: the hash's top 8 bits, and the line number + 1 in
    // the low 24 (0 is an empty slot). The labels' text stays in the
    // parsed lines, which a hit is checked against.
    uint32_t *e;
} _labels = {NULL, 0, 0, 0, NULL};

static uint32_t labelHash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
    {
        h ^= (uint8_t)*s++;
        h *= 16777619u;
    }
    return h == 0 ? 1 : h;
}

static void labelCacheReset()
{
    free(_labels.e);
    _labels.e = NULL;
    _labels.owner = NULL;
    _labels.scanned = 0;
    _labels.cap = 0;
    _labels.used = 0;
}

static void labelCacheInsert(uint32_t h, int idx)
{
    assert(idx >= 0 && idx < 0xFFFFFF);
    if (_labels.cap == 0 || _labels.used * 4 >= _labels.cap * 3)
    {
        uint32_t newCap = _labels.cap == 0 ? 256 : _labels.cap * 2;
        uint32_t *old = _labels.e;
        uint32_t oldCap = _labels.cap;
        _labels.e = (uint32_t *)calloc(newCap, sizeof(uint32_t));
        assert(_labels.e != NULL);
        _labels.cap = newCap;
        char stored[128];
        for (uint32_t i = 0; i < oldCap; i++)
            if (old[i] != 0)
            {
                // the hash is not kept: from the label's own text
                int at = (int)(old[i] & 0xFFFFFF) - 1;
                uint32_t oh = labelHash(trimCopy(stored, sizeof(stored), _labels.owner->getChildAtPos(at)->getText()));
                uint32_t j = oh & (newCap - 1);
                while (_labels.e[j] != 0)
                    j = (j + 1) & (newCap - 1);
                _labels.e[j] = old[i];
            }
        free(old);
    }
    uint32_t j = h & (_labels.cap - 1);
    while (_labels.e[j] != 0)
        j = (j + 1) & (_labels.cap - 1);
    _labels.e[j] = (h & 0xFF000000u) | (uint32_t)(idx + 1);
    _labels.used++;
}

static int findLabel(char *s, parsedLines *asm_parsed)
{
    char name[128];
    char stored[128];
    trimCopy(name, sizeof(name), s);
    if (_labels.owner != asm_parsed || _labels.scanned > asm_parsed->size())
    {
        labelCacheReset();
        _labels.owner = asm_parsed;
    }
    // the lines parsed since the last call: their labels into the table
    for (int i = _labels.scanned; i < asm_parsed->size(); i++)
    {
        result_parse_line *it = asm_parsed->getChildAtPos(i);
        if (isLabelKind(it->op))
            labelCacheInsert(labelHash(trimCopy(stored, sizeof(stored), it->getText())), i);
    }
    _labels.scanned = asm_parsed->size();
    if (_labels.cap == 0)
        return -1;
    uint32_t h = labelHash(name);
    uint32_t j = h & (_labels.cap - 1);
    while (_labels.e[j] != 0)
    {
        if ((_labels.e[j] & 0xFF000000u) == (h & 0xFF000000u))
        {
            int at = (int)(_labels.e[j] & 0xFFFFFF) - 1;
            result_parse_line *it = asm_parsed->getChildAtPos(at);
            if (strcmp(trimCopy(stored, sizeof(stored), it->getText()), name) == 0)
                return at;
        }
        j = (j + 1) & (_labels.cap - 1);
    }
    return -1;
}

// a text's own copy (what string_format("%s", s) gave, without formatting it)
static char *copyOf(const char *s)
{
    const size_t n = strlen(s) + 1;
    char *copy = (char *)malloc(n);
    memcpy(copy, s, n);
    return copy;
}

static asm_line splitOpcodeOperande(char *s)
{
    asm_line res;
    res.opcde = NULL;
    res.operandes = NULL;
    s = trim(s);
    if (strlen(s) < 2)
    {
        res.error = 1;
        return res;
    }
    res.error = 0;
    char *space = strchr(s, ' ');
    if (space)
    {
        int oplen = (int)(space - s);
        res.opcde = (char *)malloc(oplen + 1);
        memcpy(res.opcde, s, oplen);
        res.opcde[oplen] = 0;
        res.operandes = copyOf(space);
    }
    else
    {
        res.opcde = copyOf(s);
        res.operandes = copyOf("");
    }
    return res;
}

// The big mnemonic dispatch table -- one branch per instruction this
// codebase's codegen (visitnode.cpp / asmInstructionsName) can emit, plus
// the pseudo-ops (labels, .bytes, callExt) the assembler itself needs.
// Labels kept from straddling a 4-byte boundary: the ESP32 loses a cycle
// fetching a taken branch's target when its first instruction does. Those
// are the loop heads (some later branch or jump goes back to them: taken
// on every iteration, while the padding before them runs once, on entry)
// and the targets of unconditional jumps (`j` lands there every time; the
// padding only runs on the path falling into the label), and a forward
// branch's target right after a `j` or `ret`, where nothing falls into
// the padding at all -- an if's else, taken every time the test fails.
// A nop.n before the label is enough: a target at +0 or +1 doesn't
// straddle.
// Filled by parseASM() before assembling.
static vect<char *> _loopHeads;

// No index of them: it would be alive while the assembler holds the most
// memory. findLoopHeads() sorts the list once it is whole, and a name is
// looked for by halves: no memory more, a few comparisons instead of one
// with each name.
static bool isLoopHead(const char *name)
{
    int lo = 0, hi = _loopHeads.size() - 1;
    while (lo <= hi)
    {
        const int mid = (lo + hi) / 2;
        const int c = strcmp(_loopHeads.get(mid), name);
        if (c == 0)
            return true;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return false;
}

static void addLoopHead(const char *name)
{
    _loopHeads.push_back(strdup(name));
}

static int compareLoopHeads(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// The label a branch or jump line goes to, or NULL: the last operand of
// a line starting with 'b' or "j ".
static const char *branchTarget(const char *line, char *buf, size_t n)
{
    while (*line == ' ')
        line++;
    if (!(line[0] == 'b' || strncmp(line, "j ", 2) == 0))
        return NULL;
    const char *t = strrchr(line, ',');
    if (t == NULL)
        t = strchr(line, ' ');
    if (t == NULL)
        return NULL;
    t++;
    while (*t == ' ')
        t++;
    size_t len = strcspn(t, " ");
    if (len == 0 || len >= n)
        return NULL;
    memcpy(buf, t, len);
    buf[len] = 0;
    return buf;
}

// The loop heads are needed while assembling only: freed when the binary is
// made, so they don't stay in the heap between compiles.
static void freeLoopHeads()
{
    for (int i = 0; i < _loopHeads.size(); i++)
        free(_loopHeads.get(i));
    _loopHeads.clear();
}

static void findLoopHeads(Text *t)
{
    char name[96], target[96];
    // the labels some `j` goes to, and for every label branched or jumped
    // to, the last line that does
    NameIndex jumpTargets, lastBranch;
    for (int i = 0; i < t->size(); i++)
    {
        const char *str = t->getText(i);
        while (*str == ' ')
            str++;
        if (branchTarget(str, target, sizeof(target)) == NULL)
            continue;
        if (strncmp(str, "j ", 2) == 0)
            jumpTargets.put(target, 1);
        lastBranch.put(target, i);
    }
    for (int i = 0; i < t->size(); i++)
    {
        const char *str = t->getText(i);
        while (*str == ' ')
            str++;
        const char *colon = strchr(str, ':');
        if (colon == NULL || strncmp(str, "@_", 2) == 0 || (size_t)(colon - str) >= sizeof(name))
            continue;
        memcpy(name, str, colon - str);
        name[colon - str] = 0;
        if (jumpTargets.get(name) >= 0)
        {
            addLoopHead(name);
            continue;
        }
        // the instruction before the label, past the other labels there
        int prev = i - 1;
        while (prev >= 0 && strchr(t->getText(prev), ':') != NULL)
            prev--;
        const char *before = prev >= 0 ? t->getText(prev) : "";
        while (*before == ' ')
            before++;
        bool unreachable = strncmp(before, "j ", 2) == 0 || strncmp(before, "ret", 3) == 0;
        // a branch to it from below (from anywhere when the label can only
        // be reached by a branch)
        int last = lastBranch.get(name);
        if (last >= 0 && (unreachable || last > i))
            addLoopHead(name);
    }
    // (in order, for isLoopHead())
    if (_loopHeads.size() > 1)
        qsort(_loopHeads.begin(), (size_t)_loopHeads.size(), sizeof(char *), compareLoopHeads);
}

// An ee.* line: the ESP32-S3's PIE (see asm_pie.h). Refused when built for
// another chip, where it would be an illegal instruction; accepted on a
// computer, for the tests.
static result_parse_line parsePie(const char *op, char *str)
{
    result_parse_line res;
    asm_Error.error = 0;
    res.op = opCodeType::standard;
    res.size = 3;
    res.align = false;
    const PieOp *p = findPieOp(op);
    if (p == NULL)
    {
        asm_Error.error = 1;
        asm_Error.error_message = string_format("Opcode %s not found", op);
        return res;
    }
#if ASM_PIE_ON_TARGET && !CONFIG_IDF_TARGET_ESP32S3
    asm_Error.error = 1;
    asm_Error.error_message = string_format("%s needs an ESP32-S3 (PIE instructions)", op);
    return res;
#endif
    res.size = p->size; // 3 bytes, or 4
    int32_t values[PIE_MAX_OPERANDS] = {};
    SplitResult operandes(str, ",");
    if (operandes.size() != p->nops)
    {
        asm_Error.error = 1;
        asm_Error.error_message = string_format("asm_Error:expected %d arguments got %d\n", p->nops, operandes.size());
        return res;
    }
    for (int i = 0; i < p->nops; i++)
    {
        const PieField &f = pieFields[p->first + i];
        result_parse_operande r;
        if (f.kind == PIE_Q)
        {
            r = parseRegisterLike(operandes.get(i), 'q');
            if (r.error.error == 0 && r.value > 7)
            {
                r.error.error = 1;
                r.error.error_message = string_format("Unknown register %s\n", operandes.get(i));
            }
        }
        else if (f.kind == PIE_A)
            r = parseRegisterLike(operandes.get(i), 'a');
        else
        {
            r = parseNumberRange(operandes.get(i), f.min, f.max);
            if (r.error.error == 0 && r.value % f.step != 0)
            {
                r.error.error = 1;
                r.error.error_message = string_format("%s: %d is not a multiple of %d\n", op, r.value, f.step);
            }
        }
        if (r.error.error)
        {
            asm_Error.error = 1;
            asm_Error.error_message = r.error.error_message;
            return res;
        }
        values[i] = r.value;
    }
    // (two results in one register, the two halves of a zip...: as refuses them)
    for (int i = 0; i < p->nops; i++)
        for (int j = i + 1; j < p->nops; j++)
            if ((p->distinct >> (i * 8 + j) & 1) && values[i] == values[j])
            {
                asm_Error.error = 1;
                asm_Error.error_message = string_format("%s: its operands %d and %d cannot be the same register\n", op, i + 1, j + 1);
                return res;
            }
    res.bincode = pieEncode(p, values);
    return res;
}

static result_parse_line parseline(asm_line sp, parsedLines *asm_parsed)
{
    if (strchr(sp.opcde, ':') != NULL)
    {
        result_parse_line res;
        asm_Error.error = 0;
        res.op = opCodeType::label;
        res.size = 0;
        res.align = false;
        char *colon = strchr(sp.opcde, ':');
        char *name = (char *)malloc(colon - sp.opcde + 1);
        memcpy(name, sp.opcde, colon - sp.opcde);
        name[colon - sp.opcde] = 0;
        char *trimmed = trim(name);
        res.addText(string_format("%s", trimmed));
        free(name);
        if (findLabel(res.getText(), asm_parsed) != -1)
        {
            asm_Error.error = 1;
            asm_Error.error_message = string_format("label %s is already declared\n", res.getText());
        }
        if (strncmp(sp.opcde, "@_", 2) == 0)
            res.align = true;
        else if (isLoopHead(res.getText()))
            res.noCross = true;
        return res;
    }

    char *op = sp.opcde;
    if (strcmp(op, "add") == 0)
        return parseOperandesNarrow(sp.operandes, 3, op_add, bin_add, bin_add_n, NULL);
    if (strcmp(op, "sub") == 0)
        return parseOperandes(sp.operandes, 3, op_sub, 3, bin_sub);
    if (strcmp(op, "quou") == 0)
        return parseOperandes(sp.operandes, 3, op_quou, 3, bin_quou);
    if (strcmp(op, "quos") == 0)
        return parseOperandes(sp.operandes, 3, op_quou, 3, bin_quos);
    if (strcmp(op, "addx2") == 0)
        return parseOperandes(sp.operandes, 3, op_addx2, 3, bin_addx2);
    if (strcmp(op, "addx4") == 0)
        return parseOperandes(sp.operandes, 3, op_addx4, 3, bin_addx4);
    if (strcmp(op, "addx8") == 0)
        return parseOperandes(sp.operandes, 3, op_addx8, 3, bin_addx8);
    if (strcmp(op, "subx2") == 0)
        return parseOperandes(sp.operandes, 3, op_subx2, 3, bin_subx2);
    if (strcmp(op, "subx4") == 0)
        return parseOperandes(sp.operandes, 3, op_subx4, 3, bin_subx4);
    if (strcmp(op, "subx8") == 0)
        return parseOperandes(sp.operandes, 3, op_subx8, 3, bin_subx8);
    if (strcmp(op, "addi") == 0)
        return parseOperandesNarrow(sp.operandes, 3, op_addi, bin_addi, bin_addi_n, fitsAddiN);
    if (strcmp(op, "and") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_and);
    if (strcmp(op, "or") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_or);

    if (strcmp(op, "bnez") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_bnez, 3, bin_bnez);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_bnez;
        return ps;
    }
    if (strcmp(op, "beqz") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_bnez, 3, bin_beqz);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_bnez;
        return ps;
    }
    if (strcmp(op, "bltz") == 0 || strcmp(op, "bgez") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_bnez, 3, op[1] == 'l' ? bin_bltz : bin_bgez);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_bnez;
        return ps;
    }
    if (strcmp(op, "slli") == 0)
        return parseOperandes(sp.operandes, 3, op_slli, 3, bin_slli);
    if (strcmp(op, "srai") == 0)
        return parseOperandes(sp.operandes, 3, op_srai, 3, bin_srai);
    if (strcmp(op, "srli") == 0)
        return parseOperandes(sp.operandes, 3, op_srli, 3, bin_srli);
    if (strcmp(op, "ssai") == 0)
        return parseOperandes(sp.operandes, 1, op_ssai, 3, bin_ssai);
    if (strcmp(op, "src") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_src);
    if (strcmp(op, "xor") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_xor);
    if (strcmp(op, "mulsh") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_mulsh);
    if (strcmp(op, "loop") == 0 || strcmp(op, "loopnez") == 0 || strcmp(op, "loopgtz") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_bnez, 3,
                                              op[4] == 0 ? bin_loop : op[4] == 'n' ? bin_loopnez : bin_loopgtz);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_loop;
        ps.loopStart = true;
        return ps;
    }
    if (strcmp(op, "j") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 1, op_j, 3, bin_j);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_j;
        return ps;
    }
    if (strcmp(op, "bt") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_jumpfloat, 3, bin_bt);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "bf") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_jumpfloat, 3, bin_bf);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "olt.s") == 0)
        return parseOperandes(sp.operandes, 3, op_floatco, 3, bin_olts);
    if (strcmp(op, "oeq.s") == 0)
        return parseOperandes(sp.operandes, 3, op_floatco, 3, bin_oeqs);
    if (strcmp(op, "ole.s") == 0)
        return parseOperandes(sp.operandes, 3, op_floatco, 3, bin_oles);

    if (strcmp(op, "blt") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_blt, 3, bin_blt);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    // visitnode.cpp's comparisonNode/whileNode codegen (the "%s" in
    // asmInstructionsName[]'s "blt%s ..."/"bge%s ..." entries) emits the
    // unsigned variant whenever either compared operand is uint32_t --
    // bin_bltu()/bin_bgeu() (asm_encoders.h) already encode them
    // correctly, they just weren't wired into the opcode dispatch here,
    // so any script comparing a uint32_t (e.g. `while (h < 700)` with
    // `uint32_t h`) failed to assemble with "Opcode bltu not found".
    // Same operand shape and jump-offset calculation as the signed forms.
    if (strcmp(op, "bltu") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_blt, 3, bin_bltu);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "blti") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_blti, 3, bin_blti);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "bgei") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_blti, 3, bin_bgei);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "bltui") == 0 || strcmp(op, "bgeui") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_blti, 3, op[1] == 'l' ? bin_bltui : bin_bgeui);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "bnei") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_blti, 3, bin_bnei);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "beqi") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_blti, 3, bin_beqi);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_blt;
        return ps;
    }
    if (strcmp(op, "bge") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_bge, 3, bin_bge);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_bge;
        return ps;
    }
    // See "bltu" above -- same gap, unsigned counterpart of "bge".
    if (strcmp(op, "bgeu") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_bge, 3, bin_bgeu);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_bge;
        return ps;
    }
    if (strcmp(op, "beq") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_beq, 3, bin_beq);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_beq;
        return ps;
    }
    if (strcmp(op, "bne") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 3, op_bne, 3, bin_bne);
        ps.op = opCodeType::jump;
        ps.calculateOfssetJump = jump_bne;
        return ps;
    }

    if (strcmp(op, "l32i") == 0)
        return parseOperandesNarrow(sp.operandes, 3, op_l32i, bin_l32i, bin_l32i_n, fitsL32iN);
    if (strcmp(op, "l32r") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_l32r, 3, bin_l32r);
        ps.op = opCodeType::jump_32aligned;
        ps.calculateOfssetJump = jump_l32r;
        // An `l32r` whose target is an `@_ext_` label is a reference to a
        // bound external variable's slot, exactly like `movExt` -- mark
        // the label so createBinaryHeader() emits the type-1 relocation
        // for it. visitnode emits this form (rather than `movExt`) for a
        // bare `extPtr = x;` assignment so optimize.cpp's Pass 1 leaves
        // the live store-destination register alone; without this marking
        // a script that only assigns such a pointer (never indexes it,
        // so no sibling `movExt` marks the label) would resolve the slot
        // to zero.
        if (strncmp(trim(ps.getText()), (char *)"@_ext_", 6) == 0)
        {
            int index = findLabel(ps.getText(), asm_parsed);
            if (index > -1)
            {
                result_parse_line *ps1 = getInstrAtPos(index);
                ps1->op = opCodeType::external_var_label;
            }
        }
        return ps;
    }
    if (strcmp(op, "call8") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 1, op_call8, 3, bin_call8);
        ps.op = opCodeType::jump_32aligned;
        ps.calculateOfssetJump = jump_call8;
        return ps;
    }

    if (strcmp(op, "rsr") == 0 || strcmp(op, "wsr") == 0)
    {
        // a special register by its name as well as its number
        static const struct { const char *name; int number; } srNames[] = {
            {"sar", 3}, {"ccount", 234}, {"prid", 235}, {"ccompare0", 240}, {"ccompare1", 241}, {"ccompare2", 242}};
        char ops[64];
        snprintf(ops, sizeof(ops), "%s", sp.operandes);
        char *comma = strchr(ops, ',');
        if (comma != NULL)
        {
            char *name = comma + 1;
            while (*name == ' ')
                name++;
            for (unsigned k = 0; k < sizeof(srNames) / sizeof(srNames[0]); k++)
                if (strcmp(name, srNames[k].name) == 0)
                    snprintf(name, ops + sizeof(ops) - name, "%d", srNames[k].number);
        }
        return parseOperandes(ops, 2, op_rsr, 3, strcmp(op, "rsr") == 0 ? bin_rsr : bin_wsr);
    }
    if (strcmp(op, "min") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_min);
    if (strcmp(op, "max") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_max);
    if (strcmp(op, "minu") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_minu);
    if (strcmp(op, "maxu") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_maxu);
    if (strcmp(op, "mul16u") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_mul16u);
    if (strcmp(op, "mul16s") == 0)
        return parseOperandes(sp.operandes, 3, op_and, 3, bin_mul16s);
    if (strcmp(op, "nsau") == 0)
        return parseOperandes(sp.operandes, 2, op_mov, 3, bin_nsau);
    if (strcmp(op, "nsa") == 0)
        return parseOperandes(sp.operandes, 2, op_mov, 3, bin_nsa);
    if (strcmp(op, "clamps") == 0)
        return parseOperandes(sp.operandes, 3, op_rr_imm7_22, 3, bin_clamps);
    if (strcmp(op, "sext") == 0)
        return parseOperandes(sp.operandes, 3, op_rr_imm7_22, 3, bin_sext);
    if (strcmp(op, "mov") == 0)
        return parseOperandesNarrow(sp.operandes, 2, op_mov, bin_mov, bin_mov_n, NULL);
    if (strcmp(op, "movr") == 0)
        return parseOperandesNarrow(sp.operandes, 2, op_mov, bin_mov, bin_mov_n, NULL);
    if (strcmp(op, "abs") == 0)
        return parseOperandes(sp.operandes, 2, op_mov, 3, bin_abs);
    if (strcmp(op, "sll") == 0)
        return parseOperandes(sp.operandes, 2, op_mov, 3, bin_sll);
    if (strcmp(op, "ssl") == 0)
        return parseOperandes(sp.operandes, 1, op_ssl, 3, bin_ssl);
    if (strcmp(op, "srl") == 0)
        return parseOperandes(sp.operandes, 2, op_mov, 3, bin_srl);
    if (strcmp(op, "sra") == 0)
        return parseOperandes(sp.operandes, 2, op_mov, 3, bin_sra);
    if (strcmp(op, "mull") == 0)
        return parseOperandes(sp.operandes, 3, op_add, 3, bin_mull);
    if (strcmp(op, "neg") == 0)
        return parseOperandes(sp.operandes, 2, op_mov, 3, bin_neg);
    if (strcmp(op, "movi") == 0)
        return parseOperandesNarrow(sp.operandes, 2, op_movi, bin_movi, bin_movi_n, fitsMoviN);
    if (strcmp(op, "s32i") == 0)
        return parseOperandesNarrow(sp.operandes, 3, op_l32i, bin_s32i, bin_s32i_n, fitsL32iN);
    if (strcmp(op, "s8i") == 0)
        return parseOperandes(sp.operandes, 3, op_l8ui, 3, bin_s8i);
    if (strcmp(op, "l8ui") == 0)
        return parseOperandes(sp.operandes, 3, op_l8ui, 3, bin_l8ui);
    if (strcmp(op, "s16i") == 0)
        return parseOperandes(sp.operandes, 3, op_l16si, 3, bin_s16i);
    if (strcmp(op, "l16si") == 0)
        return parseOperandes(sp.operandes, 3, op_l16si, 3, bin_l16si);
    if (strcmp(op, "l16ui") == 0)
        return parseOperandes(sp.operandes, 3, op_l16si, 3, bin_l16ui);
    if (strcmp(op, "remu") == 0)
        return parseOperandes(sp.operandes, 3, op_remu, 3, bin_remu);
    if (strcmp(op, "rems") == 0)
        return parseOperandes(sp.operandes, 3, op_remu, 3, bin_rems);
    if (strcmp(op, "entry") == 0)
        return parseOperandes(sp.operandes, 2, op_entry, 3, bin_entry);
    if (strcmp(op, "extui") == 0)
        return parseOperandes(sp.operandes, 4, op_extui, 3, bin_extui);
    if (strcmp(op, "retw.n") == 0)
        return parseOperandes(sp.operandes, 0, NULL, 2, bin_retw_n);
    if (strcmp(op, "memw") == 0)
        return parseOperandes(sp.operandes, 0, NULL, 3, bin_memw);
    if (strcmp(op, "extw") == 0)
        return parseOperandes(sp.operandes, 0, NULL, 3, bin_extw);
    if (strcmp(op, "isync") == 0)
        return parseOperandes(sp.operandes, 0, NULL, 3, bin_isync);
    if (strcmp(op, "nop") == 0)
        return parseOperandes(sp.operandes, 0, NULL, 3, bin_nop);

    if (strcmp(op, ".bytes") == 0)
    {
        char *endptr = NULL;
        char *depart = trim(sp.operandes);
        char *space = strchr(depart, ' ');
        long value;
        char *suite = NULL; // the trailing "XX XX XX ..." hex byte list, if any
        if (space)
        {
            *space = 0;
            value = strtol(depart, &endptr, 10);
            suite = space + 1;
        }
        else
        {
            value = strtol(depart, &endptr, 10);
        }
        if (*endptr == 0)
        {
            result_parse_line ps;
            ps.op = opCodeType::data;
            result_parse_line *ps1 = getInstrAtPos(asm_parsed->size() - 1);
            if (ps1 != NULL && ps1->op == opCodeType::label)
            {
                ps1->size = 4;
                ps1->op = opCodeType::data_label;
                ps1->align = true;
                asm_Error.error = 0;
                ps.size = (uint16_t)((value / 4) * 4 + 4);
                // the whole reservation, for globals past 64KB (`size`
                // is 16 bits to keep every assembled line small; a data
                // line has no instruction word of its own to put there)
                ps.bincode = (uint32_t)((value / 4) * 4 + 4);
                // ".bytes N" (no trailing values) is a plain zeroed
                // reservation (e.g. the built-in _handle_ scratch word)
                // -- nothing to store. ".bytes N
                // XX XX XX ..." (a string literal's initial value,
                // visitnode.cpp's globalVariableNode/stringNode
                // handling) carries N space-separated hex byte values
                // that need to survive into the loaded executable's
                // data region -- ported from upstream's identical
                // ESPLiveScript asm_parser.h ".bytes" handling, which
                // this v2 port had dropped, silently discarding every
                // string literal's actual content (the assembled
                // output reserved the right *size* but never stored
                // the *bytes*, so any script string -- including any
                // printf/printfln format string -- read back as zeros
                // at runtime). addInstr()'s existing
                // `if (operande.nameref != EOF_TEXTARRAY)` branch
                // already does the rest (computing the data-region
                // address, copying these bytes into the binary's
                // temporary data-staging area, and reserving a type-3
                // relocation record for the loader to copy them into
                // the real data region) -- it was simply never reached
                // because nameref was never set.
                if (suite != NULL && *suite != 0)
                {
                    // addInstr()'s data branch later copies exactly
                    // ps.size bytes out of whatever addText() stores
                    // here (see its `memcpy(tmp_binary_data + ...,
                    // operande.getText(), operande.size)`) -- ps.size
                    // is value rounded up to a 4-byte boundary (+4),
                    // not the raw decoded byte count, so pad up to
                    // ps.size (zero-filled) rather than storing exactly
                    // `value` bytes: storing fewer than ps.size would
                    // make that later copy read past the end of this
                    // allocation.
                    SplitResult parts(suite, " ");
                    char *name = (char *)calloc(ps.size, 1);
                    int n = 0;
                    for (int i = 0; i < parts.size() && n < ps.size; i++)
                    {
                        unsigned int byteVal = 0;
                        sscanf(parts.get(i), "%x", &byteVal);
                        name[n++] = (char)byteVal;
                    }
                    ps.addText(name, ps.size);
                    free(name);
                }
                return ps;
            }
            asm_Error.error = 1;
            asm_Error.error_message = (char *)"Prior instruction is not a label";
            return ps;
        }
        result_parse_line ps;
        asm_Error.error = 1;
        asm_Error.error_message = (char *)"Not Valid size for bytes";
        return ps;
    }
    if (strcmp(op, ".json") == 0)
    {
        // Pure metadata (see visitnode.cpp's _visitjsonBindingNode): store
        // the whole "<path> @_<var> <vartype>" operand text verbatim and
        // re-split it later in createBinaryHeader(), where the referenced
        // variable's real address is actually resolvable. Deliberately
        // leaves .size/.bincode at their zero defaults so addInstr()'s
        // memcpy is a no-op and no instruction-stream address space gets
        // consumed by it.
        result_parse_line ps;
        ps.op = opCodeType::json_binding;
        // string_format() makes a fresh copy -- trim(sp.operandes) only
        // returns an offset into sp.operandes's own allocation, which
        // assembleBuffer() frees right after parseline() returns, so
        // storing that pointer directly (as opposed to e.g. the .bytes
        // handling above, which only ever reads it locally) would leave
        // asm_text holding a dangling pointer.
        ps.addText(string_format("%s", trim(sp.operandes)));
        asm_Error.error = 0;
        return ps;
    }
    if (strcmp(op, ".global") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 1, op_global, 0, NULL);
        ps.op = opCodeType::function_declaration;
        return ps;
    }
    if (strcmp(op, ".var") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 1, op_global, 0, NULL);
        ps.op = opCodeType::variable;
        return ps;
    }

    if (strcmp(op, "callExt") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_callExt, 0, bin_movExt);
        if (asm_Error.error != 0)
            return ps;

        int savbin = (int)ps.bincode;
        char *l32rArgs = string_format("a%d,%s", ps.bincode, ps.getText());
        ps = parseOperandes(l32rArgs, 2, op_l32r, 3, bin_l32r);
        free(l32rArgs);
        ps.op = opCodeType::jump_32aligned;
        ps.calculateOfssetJump = jump_l32r;
        int index = findLabel(ps.getText(), asm_parsed);
        if (index > -1)
        {
            result_parse_line *ps1 = getInstrAtPos(index);
            ps1->op = opCodeType::external_call;
            ps1->align = true;
        }
        addInstr(ps, asm_parsed);
        char *callxArgs = string_format("a%d", savbin);
        ps = parseOperandes(callxArgs, 1, op_callx8, 3, bin_callx8);
        free(callxArgs);
        return ps;
    }

    if (strcmp(op, "movExt") == 0)
    {
        result_parse_line ps = parseOperandes(sp.operandes, 2, op_l32r, 3, bin_l32r);
        ps.op = opCodeType::jump_32aligned;
        ps.calculateOfssetJump = jump_l32r;
        int index = findLabel(ps.getText(), asm_parsed);
        if (index > -1)
        {
            result_parse_line *ps1 = getInstrAtPos(index);
            ps1->op = opCodeType::external_var_label;
        }
        return ps;
    }

    /************float operator********/
    if (strcmp(op, "lsi") == 0)
        return parseOperandes(sp.operandes, 3, op_lsi, 3, bin_lsi);
    if (strcmp(op, "ssi") == 0)
        return parseOperandes(sp.operandes, 3, op_lsi, 3, bin_ssi);
    if (strcmp(op, "rfr") == 0)
        return parseOperandes(sp.operandes, 2, op_rfr, 3, bin_rfr);
    if (strcmp(op, "wfr") == 0)
        return parseOperandes(sp.operandes, 2, op_wfr, 3, bin_wfr);
    if (strcmp(op, "add.s") == 0)
        return parseOperandes(sp.operandes, 3, op_adds, 3, bin_adds);
    if (strcmp(op, "sub.s") == 0)
        return parseOperandes(sp.operandes, 3, op_adds, 3, bin_subs);
    if (strcmp(op, "float.s") == 0)
        return parseOperandes(sp.operandes, 3, op_floats, 3, bin_floats);
    if (strcmp(op, "mul.s") == 0)
        return parseOperandes(sp.operandes, 3, op_adds, 3, bin_muls);
    if (strcmp(op, "trunc.s") == 0)
        return parseOperandes(sp.operandes, 3, op_truncs, 3, bin_truncs);
    if (strcmp(op, "mov.s") == 0)
        return parseOperandes(sp.operandes, 2, op_movs, 3, bin_movs);
    if (strcmp(op, "abs.s") == 0)
        return parseOperandes(sp.operandes, 2, op_movs, 3, bin_abss);
    if (strcmp(op, "neg.s") == 0)
        return parseOperandes(sp.operandes, 2, op_negs, 3, bin_negs);
    // The rest of the Xtensa FP Option's reciprocal/division-support
    // subset -- Xtensa has no hardware FDIV, so float division compiles
    // to a call to a hand-assembled __div helper built entirely out of
    // these (see visitnode.cpp's _div[] and TokenSlash's float-divide
    // case). Their encoders/operand tables were already ported to
    // asm_encoders.h; only this dispatch was missing.
    if (strcmp(op, "div0.s") == 0)
        return parseOperandes(sp.operandes, 2, op_div0s, 3, bin_div0s);
    if (strcmp(op, "nexp01.s") == 0)
        return parseOperandes(sp.operandes, 2, op_nexp01s, 3, bin_nexp01s);
    if (strcmp(op, "maddn.s") == 0)
        return parseOperandes(sp.operandes, 3, op_maddns, 3, bin_maddns);
    if (strcmp(op, "mkdadj.s") == 0)
        return parseOperandes(sp.operandes, 2, op_mkdadjs, 3, bin_mkdadjs);
    if (strcmp(op, "addexpm.s") == 0)
        return parseOperandes(sp.operandes, 2, op_addexpms, 3, bin_addexpms);
    if (strcmp(op, "addexp.s") == 0)
        return parseOperandes(sp.operandes, 2, op_addexps, 3, bin_addexps);
    if (strcmp(op, "const.s") == 0)
        return parseOperandes(sp.operandes, 2, op_consts, 3, bin_consts);
    if (strcmp(op, "divn.s") == 0)
        return parseOperandes(sp.operandes, 3, op_divns, 3, bin_divns);
    if (strncmp(op, "ee.", 3) == 0)
        return parsePie(op, sp.operandes);

    result_parse_line res;
    asm_Error.error = 1;
    asm_Error.error_message = string_format("Opcode %s not found", op);
    return res;
}

// ---- driver ----

struct BranchForm
{
    const char *op;
    const char *inverse;
    int bits;
};
static const BranchForm kBranchForms[] = {
    {"blt", "bge", 8}, {"bge", "blt", 8}, {"bltu", "bgeu", 8}, {"bgeu", "bltu", 8},
    {"beq", "bne", 8}, {"bne", "beq", 8}, {"blti", "bgei", 8}, {"bgei", "blti", 8},
    {"beqi", "bnei", 8}, {"bnei", "beqi", 8}, {"bt", "bf", 8}, {"bf", "bt", 8},
    {"beqz", "bnez", 12}, {"bnez", "beqz", 12}, {"bltz", "bgez", 12}, {"bgez", "bltz", 12},
    {"bltui", "bgeui", 8}, {"bgeui", "bltui", 8}};

static const BranchForm *branchFormOf(const char *line)
{
    while (*line == ' ')
        line++;
    if (line[0] != 'b') // (every form's mnemonic starts with b)
        return NULL;
    size_t len = strcspn(line, " ");
    for (size_t k = 0; k < sizeof(kBranchForms) / sizeof(kBranchForms[0]); k++)
        if (strlen(kBranchForms[k].op) == len && strncmp(line, kBranchForms[k].op, len) == 0)
            return &kBranchForms[k];
    return NULL;
}

// every line assembled, for the compile progress
static int assembleTotal = 0;

static void assembleBuffer(Text *text, int lineOffset, parsedLines *asm_parsed, asm_error_message_struct *main_error)
{
    // Each line is freed once assembled, in place: taking them off the
    // front moved every line after it, ~1.3 GB of memmove for a 46 KB
    // script, about 30 s in PSRAM.
    int size = text->size();
    for (int i = lineOffset; i < lineOffset + size; i++)
    {
        if ((i & 63) == 0)
            compileProgressPart(PROGRESS_ASM_LINES, PROGRESS_ASM_LINES_END, i, assembleTotal, "assembling");
        char *front = text->getText(i - lineOffset);
        if (front != NULL && strcmp(front, " ") != 0)
        {
            // the line as written, for an error message (an __ASM__ function's
            // instruction is there as its author typed it)
            // (on the stack when it fits: one allocation less for every line)
            char writtenShort[160];
            const size_t writtenLength = strlen(front);
            char *written = writtenLength < sizeof(writtenShort) ? writtenShort : (char *)malloc(writtenLength + 1);
            if (written == NULL)
                written = writtenShort, writtenShort[0] = 0;
            else
                memcpy(written, front, writtenLength + 1);
            asm_line res = splitOpcodeOperande(front);
            if (!res.error)
            {
                result_parse_line re_sparse = parseline(res, asm_parsed);
                re_sparse.line = i + 1;
                const BranchForm *form = branchFormOf(front);
                if (form != NULL)
                    re_sparse.branchBits = (uint8_t)form->bits;
                if (asm_Error.error)
                {
                    main_error->error = 1;
                    char *msg = string_format("\"%s\": %s\n", written, asm_Error.error_message ? asm_Error.error_message : "");
                    main_error->error_message = main_error->error_message
                                                     ? str_concat("%s%s", main_error->error_message, msg)
                                                     : msg;
                    if (main_error->error_message != msg)
                        free(msg);
                }
                else
                {
                    addInstr(re_sparse, asm_parsed);
                }
            }
            free(res.opcde);
            free(res.operandes);
            if (written != writtenShort)
                free(written);
        }
        text->releaseLine(i - lineOffset);
    }
    text->clear();
}

static asm_error_message_struct parseASM(Text *_footer, Text *_header, Text *_content, parsedLines *asm_parsed)
{
    asm_error_message_struct main_error;
    main_error.error = 0;
    main_error.error_message = NULL;

    tmp_exec = NULL;
    _address_instr = 0;
    _address_data = 0;
    _tmp_data_address = 0;
    _instr_size = 0;
    _data_size = 0;
    tmp_data_size = 0;

    int nb_align_label = 0;
    int nb_not_aligned_label = 0;
    // A "callExt ..." line in _content/_footer is a single line of text but
    // expands to *two* real instructions once assembled (see this file's
    // own "callExt" parseline() branch: an l32r loading the target address,
    // then a callx8) -- 6 bytes, not the 3 the per-line estimate below
    // assumes. Undercounting this was silent for scripts with few external
    // calls (the `(_content->size()+...)*3` estimate has enough slack from
    // other sources -- blanked/no-op lines still counted at their full 3
    // bytes despite emitting none, alignment padding, etc.), but a
    // short, external-call-heavy script (confirmed against a real one: 6
    // callExt lines in ~50 total, an 18-byte shortfall) can undershoot the
    // true byte count enough that createExecutableFromBinary()/callers
    // copying exactly `instruction_size` bytes silently truncate the
    // function's tail -- up to and including its own retw.n, so execution
    // runs off the end of the copied buffer into whatever memory follows.
    int nb_callExt = 0;
    int nb_loops = 0;
    int nb_pie4 = 0;
    freeLoopHeads();
    labelCacheReset();
    findLoopHeads(_content);
    findLoopHeads(_footer);
    for (int pass = 0; pass < 2; pass++)
    {
        Text *t = pass == 0 ? _content : _footer;
        for (int i = 0; i < t->size(); i++)
        {
            char *str = t->getText(i);
            if (strncmp(str, "@_", 2) == 0)
                nb_align_label++;
            else if (strchr(str, ':') != NULL)
                nb_not_aligned_label++;
            else if (strncmp(str, "callExt", 7) == 0)
                nb_callExt++;
            else if (strncmp(str, "loop", 4) == 0)
                nb_loops++; // up to a nop.n before it
            else if (strncmp(str, "ee.", 3) == 0)
            {
                // (a PIE instruction of 4 bytes: one more than the 3 counted below for a line)
                char name[40];
                int n = 0;
                while (str[n] != 0 && str[n] != ' ' && str[n] != '\t' && n < (int)sizeof(name) - 1)
                {
                    name[n] = str[n];
                    n++;
                }
                name[n] = 0;
                const PieOp *pie = findPieOp(name);
                if (pie != NULL && pie->size == 4)
                    nb_pie4++;
            }
        }
    }

    // Every ".bytes" line in header reserves 4 bytes of instruction-stream
    // address space (the jump table addInstr's data branch consumes), which
    // isn't covered by the content/footer-only heuristic below -- count
    // them explicitly so the buffer is sized large enough.
    int header_reservations = 0;
    for (int i = 0; i < _header->size(); i++)
    {
        char *line = _header->getText(i);
        if (strncmp(line, ".bytes", 6) == 0)
        {
            header_reservations++;
            // ".bytes N XX XX XX ..." (a string literal's initial
            // value -- see the parser's own .bytes handling for the
            // full explanation) needs its N-rounded-up-to-4-plus-4
            // bytes reserved in tmp_exec's *temporary data-staging*
            // area too (tmp_binary_data, past _instr_size), not just
            // the 4-byte jump-table slot every ".bytes" line gets
            // above -- addInstr() copies that many bytes into it once
            // this line gets assembled. ".bytes N" alone (no trailing
            // values, e.g. the built-in _handle_ scratch word) doesn't
            // need this -- there's no payload to stage. Ported
            // from upstream ESPLiveScript's identical
            // asm_parser.h size-estimation pass, which this v2 port
            // had dropped -- without it, tmp_exec was always allocated
            // 4 bytes too small for any actual string content,
            // overflowed the moment addInstr() copied it in.
            char *rest = trim(line + 6);
            if (strchr(rest, ' ') != NULL)
            {
                long n = strtol(rest, NULL, 10);
                tmp_data_size += (uint32_t)((n / 4) * 4 + 4);
            }
        }
    }

    _instr_size = (uint32_t)((nb_align_label + 1) * ALIGN_INSTR +
                              (_content->size() + _footer->size() - nb_not_aligned_label) * 3 +
                              header_reservations * 4 + nb_callExt * 3 + _loopHeads.size() * 2 + nb_loops * 2 + nb_pie4);
    _instr_size = (_instr_size / 8) * 8 + 8;
    tmp_instr_size = (uint32_t)(_instr_size + (tmp_data_size / 4) * 4 + 4);

    tmp_exec = (uint8_t *)malloc(tmp_instr_size);
    memset(tmp_exec, 0, tmp_instr_size);
    tmp_binary_data = tmp_exec + _instr_size;

    int tmp_size = _header->size();
    int tmp_size2 = _content->size() + _header->size();
    // One entry per line, two for a callExt: the table of their blocks is
    // sized here, the blocks come as the lines are assembled (parsedLines).
    asm_parsed->reserve(_header->size() + _content->size() + _footer->size() + nb_callExt + 8);
    assembleTotal = _header->size() + _content->size() + _footer->size();
    compileProgress(PROGRESS_ASM_LINES, "assembling");
    assembleBuffer(_header, 0, asm_parsed, &main_error);
    assembleBuffer(_content, tmp_size, asm_parsed, &main_error);
    assembleBuffer(_footer, tmp_size2, asm_parsed, &main_error);
    if (parserPhaseHook != NULL)
        parserPhaseHook("assembler lines");
    compileProgress(PROGRESS_ASM_LINES_END, "assembling");

    if (main_error.error == 1)
        free(tmp_exec);
    else
        // Every reservation (jump-table slot's backing "value" address --
        // handle/execaddr/sync scratch words, internal constants, ...)
        // lives in this range even when nothing is ever written there, so
        // the loader's data buffer needs to be at least this big.
        _data_size = _address_data;

    // the label lookup is not needed past the assembling: its table goes
    // now, not at the next compile
    labelCacheReset();
    return main_error;
}

static asm_error_message_struct calculateJump(uint8_t *exec, parsedLines *asm_parsed)
{
    asm_error_message_struct error;
    error.error = 0;
    error.error_message = NULL;
    for (int i = 0; i < asm_parsed->size(); i++)
    {
        result_parse_line *parse_line = asm_parsed->getChildAtPos(i);
        if (parse_line->op == opCodeType::jump || parse_line->op == opCodeType::jump_32aligned)
        {
            int index = findLabel(parse_line->getText(), asm_parsed);
            if (index != -1)
            {
                if (parse_line->calculateOfssetJump)
                {
                    parse_line->bincode = parse_line->calculateOfssetJump(
                        parse_line->bincode, parse_line->address, getInstrAtPos(index)->address);
                    memcpy(exec + parse_line->address, &parse_line->bincode, parse_line->size);
                }
                else
                {
                    error.error = 1;
                }
            }
            else
            {
                error.error = 1;
                error.error_message = string_format("line : %d label %s not found\n", parse_line->line, parse_line->getText());
            }
        }
    }
    return error;
}

// A function_declaration's args descriptor: the ".var" line visitnode.cpp
// emits right after its ".global". Struct member functions, @__footer and
// the builtin helpers have none -- they get an empty descriptor rather
// than a copy of whatever line comes next.
static const char *functionVariables(parsedLines *asm_parsed, int i)
{
    result_parse_line *next = asm_parsed->getChildAtPos(i + 1);
    if (next == NULL || next->op != opCodeType::variable)
        return "";
    return next->getText();
}

static uint8_t *createBinaryHeader(parsedLines *asm_parsed)
{
    uint16_t nb_data = 0;
    uint16_t nb_objects = 0;
    uint8_t type;
    uint16_t text_size;
    binary_header_size = 2;

    for (int i = 0; i < asm_parsed->size(); i++)
    {
        result_parse_line *it = asm_parsed->getChildAtPos(i);
        if (it->op == opCodeType::data_label || it->op == opCodeType::number_label)
        {
            nb_objects++;
            binary_header_size += 1 + 4 + 2;
        }
        else if (it->op == opCodeType::external_var_label || it->op == opCodeType::external_call)
        {
            nb_objects++;
            binary_header_size += 1 + 2 + (uint16_t)(strlen(it->getText()) + 1) + 2;
        }
        else if (it->op == opCodeType::function_declaration)
        {
            nb_objects++;
            binary_header_size += 1 + 2 + (uint16_t)(strlen(it->getText()) + 1);
            binary_header_size += 2 + (uint16_t)(strlen(functionVariables(asm_parsed, i)) + 1);
            binary_header_size += 2 + 4 + 4;
        }
        else if (it->op == opCodeType::json_binding)
        {
            nb_objects++;
            SplitResult parts(it->getText(), " ");
            binary_header_size += 1 + 2 + (uint16_t)(strlen(parts.get(0)) + 1) + 4 + 1 + 2;
        }
        else if (it->op == opCodeType::data)
        {
            // A string literal's initial value (see the .bytes parser
            // and addInstr()'s data branch) -- type 3 (addr + running
            // tmp_data offset + size). decodeBinaryHeader's case 3
            // (asm_execute.cpp) already implements the consuming half
            // of this -- copying these bytes into the real data region
            // at load time -- ported from upstream ESPLiveScript
            // already, just never fed a type-3 record to consume,
            // since nothing ever emitted one. This is the missing
            // producer half.
            nb_objects++;
            binary_header_size += 1 + 4 + 2 + 2;
        }
    }

    uint8_t *_binary_header = (uint8_t *)malloc(binary_header_size);
    binary_header = _binary_header;
    memcpy(binary_header, &nb_objects, 2);
    binary_header += 2;

    // Running offset into the temporary data-staging area (tmp_binary_data,
    // asm_parser.cpp's addInstr()) each type-3 record's bytes came from --
    // matches decodeBinaryHeader's case-3 `exec + offset + tmp_data` source
    // address exactly, since addInstr() appended each string's bytes there
    // in the same order asm_parsed itself holds them.
    uint16_t tmp_data = 0;

    for (int i = 0; i < asm_parsed->size(); i++)
    {
        result_parse_line *it = asm_parsed->getChildAtPos(i);
        if (it->op == opCodeType::data_label || it->op == opCodeType::number_label)
        {
            type = 0;
            memcpy(binary_header, &type, 1);
            binary_header += 1;
            memcpy(binary_header, &it->bincode, 4);
            binary_header += 4;
            memcpy(binary_header, &nb_data, 2);
            binary_header += 2;
            nb_data++;
        }
        else if (it->op == opCodeType::external_var_label)
        {
            type = 1;
            memcpy(binary_header, &type, 1);
            binary_header += 1;
            text_size = (uint16_t)(strlen(it->getText()) + 1);
            memcpy(binary_header, &text_size, 2);
            binary_header += 2;
            memcpy(binary_header, it->getText(), text_size - 1);
            binary_header[text_size - 1] = 0;
            binary_header += text_size;
            memcpy(binary_header, &nb_data, 2);
            binary_header += 2;
            nb_data++;
        }
        else if (it->op == opCodeType::external_call)
        {
            type = 2;
            memcpy(binary_header, &type, 1);
            binary_header += 1;
            text_size = (uint16_t)(strlen(it->getText()) + 1);
            memcpy(binary_header, &text_size, 2);
            binary_header += 2;
            memcpy(binary_header, it->getText(), text_size - 1);
            binary_header[text_size - 1] = 0;
            binary_header += text_size;
            memcpy(binary_header, &nb_data, 2);
            binary_header += 2;
            nb_data++;
        }
        else if (it->op == opCodeType::function_declaration)
        {
            type = 4;
            memcpy(binary_header, &type, 1);
            binary_header += 1;
            text_size = (uint16_t)(strlen(it->getText()) + 1);
            memcpy(binary_header, &text_size, 2);
            binary_header += 2;
            memcpy(binary_header, it->getText(), text_size - 1);
            binary_header[text_size - 1] = 0;
            binary_header += text_size;

            const char *variables = functionVariables(asm_parsed, i);
            text_size = (uint16_t)(strlen(variables) + 1);
            memcpy(binary_header, &text_size, 2);
            binary_header += 2;
            memcpy(binary_header, variables, text_size - 1);
            binary_header[text_size - 1] = 0;
            binary_header += text_size;

            int num = 0;
            sscanf(variables, "%d", &num);
            memcpy(binary_header, &num, 2);
            binary_header += 2;

            int index = findLabel(it->getText(), asm_parsed);
            uint32_t bc = index > -1 ? getInstrAtPos(index)->address : 0;
            memcpy(binary_header, &bc, 4);
            binary_header += 4;
            memcpy(binary_header, &bc, 4);
            binary_header += 4;
        }
        else if (it->op == opCodeType::json_binding)
        {
            // type 6: type 5 (path, address, vartype) plus the variable's
            // size; loaders still read type 5 from older saved binaries
            type = 6;
            memcpy(binary_header, &type, 1);
            binary_header += 1;

            SplitResult parts(it->getText(), " ");
            text_size = (uint16_t)(strlen(parts.get(0)) + 1);
            memcpy(binary_header, &text_size, 2);
            binary_header += 2;
            memcpy(binary_header, parts.get(0), text_size - 1);
            binary_header[text_size - 1] = 0;
            binary_header += text_size;

            // The target variable's own @_name label -- declared
            // normally (see parser.cpp's json-binding branch and its
            // comment) -- resolves through the same data_label path
            // every other internal variable uses; .bincode is its
            // offset into the data region (see addInstr()'s data/number
            // branch), exactly what the loader needs to compute
            // ex->data + address.
            int index = findLabel(parts.get(1), asm_parsed);
            uint32_t bc = index > -1 ? getInstrAtPos(index)->bincode : 0;
            memcpy(binary_header, &bc, 4);
            binary_header += 4;

            uint8_t vartype = 0;
            sscanf(parts.get(2), "%hhu", &vartype);
            memcpy(binary_header, &vartype, 1);
            binary_header += 1;

            uint16_t varsize = 0;
            if (parts.size() > 3)
                sscanf(parts.get(3), "%hu", &varsize);
            memcpy(binary_header, &varsize, 2);
            binary_header += 2;
        }
        else if (it->op == opCodeType::data)
        {
            type = 3;
            memcpy(binary_header, &type, 1);
            binary_header += 1;
            memcpy(binary_header, &it->address, 4);
            binary_header += 4;
            memcpy(binary_header, &tmp_data, 2);
            binary_header += 2;
            memcpy(binary_header, &it->size, 2);
            binary_header += 2;
            tmp_data += it->size;
        }
    }
    return _binary_header;
}

// ---------------------------------------------------------------------
// Branch relaxation.
//
// Xtensa's conditional branches reach only so far: 8-bit signed offsets
// for the two-register and register-immediate forms (blt, bgei...), 12
// bits for beqz/bnez. The encoders just mask the offset to the field, so
// a loop or if body longer than about 128 bytes made its closing branch
// jump to some unrelated address -- in the middle of an instruction of
// another function, typically, and a double exception. The code
// generator cannot know distances, so the assembler fixes them: after
// assembling once, every short branch whose target is out of reach is
// rewritten as its inverse over an unconditional `j` (18 bits):
//
//     blti a3,2,label_4        bgei a3,2,__relax_N
//                       ->     j label_4
//                            __relax_N:
//
// and the whole thing is assembled again, until everything fits (each
// rewrite only adds bytes, so this converges).
// ---------------------------------------------------------------------
// Upper bound on the bytes a line of assembly text assembles to: 3 per
// instruction (2 for the narrow ones), 6 for callExt (l32r + callx8), the
// padding a label can get (up to 5 to align a function entry, 2 for a
// branch target, see addInstr()), and a generous allowance for a data line.
// *colon: the line's ':' when it is a label (NULL otherwise), for the caller
// that wants its name too.
static int maxLineBytes(const char *line, const char **colon)
{
    *colon = NULL;
    while (*line == ' ')
        line++;
    if (*line == 0)
        return 0;
    if ((*colon = strchr(line, ':')) != NULL)
        return strncmp(line, "@_", 2) == 0 ? 5 : 2;
    if (strncmp(line, "callExt", 7) == 0)
        return 6;
    if (strncmp(line, "loop", 4) == 0)
        return 5;
    if (*line == '.')
        return 64;
    return 3;
}

// Rewrites the branch at line `idx` of `t` as inverse + j + label, so that
// only the unconditional j (range +-128 KB) has to reach the target. The
// branch's own line is rewritten here; the two lines that follow it are
// given back in *jump and *label for the caller to add after line idx
// (relaxBranches() adds a whole pass's lines at once). False, and nothing
// done, for a line that is not such a branch.
static bool relaxBranch(Text *t, int idx, const BranchForm *form, char **jump, char **label)
{
    static int relaxCount = 0;
    bool done = false;
    char *line = strdup(t->getText(idx));
    char *operands = line + strspn(line, " ");
    operands += strcspn(operands, " ");
    operands += strspn(operands, " ");
    char *lastComma = strrchr(operands, ',');
    if (lastComma != NULL)
    {
        *lastComma = 0;
        char *skip = string_format("__relax_%d", relaxCount++);
        t->replaceText(idx, string_format("%s %s,%s", form->inverse, operands, skip));
        *jump = string_format("j %s", lastComma + 1);
        *label = string_format("%s:", skip);
        free(skip);
        done = true;
    }
    free(line);
    return done;
}

// The lines relaxBranches() has yet to add: a pair after line at[g], the
// places going down (it reads the text from its end).
struct RelaxPending
{
    int *at = NULL;
    char **jump = NULL;
    char **label = NULL;
    int count = 0, room = 0;
    void add(int line, char *j, char *l)
    {
        if (count == room)
        {
            room = room == 0 ? 64 : room * 2;
            at = (int *)realloc(at, room * sizeof(int));
            jump = (char **)realloc(jump, room * sizeof(char *));
            label = (char **)realloc(label, room * sizeof(char *));
            assert(at != NULL && jump != NULL && label != NULL);
        }
        at[count] = line;
        jump[count] = j;
        label[count] = l;
        count++;
    }
    // into the text, which takes the strings
    void flush(Text *t)
    {
        t->addPairsAfter(at, jump, label, count);
        count = 0;
    }
    ~RelaxPending()
    {
        free(at);
        free(jump);
        free(label);
    }
};

// Relaxes, before assembling, every short branch in `t` that might not
// reach its label: the distance is bounded from above with maxLineBytes(),
// so a branch is only kept when it surely fits. Repeats until nothing
// changes, since each relaxation adds a jump and a label. Branches to a
// label outside `t` are left to the check after assembling.
static void relaxBranches(Text *t)
{
    for (bool changed = true; changed;)
    {
        changed = false;
        int n = t->size();
        int *offset = (int *)malloc((n + 1) * sizeof(int));
        assert(offset != NULL);
        offset[0] = 0;
        // where each label is now (the first line of that name), kept up
        // to date as relaxations insert lines. The names are the lines' own
        // (a relaxation rewrites a branch and adds two lines: no label's
        // line is freed while the index lives). Filled in the same pass
        // over the lines as their offsets: each line is read once.
        NameIndex labels(true);
        RelaxPending pending;
        for (int i = 0; i < n; i++)
        {
            if ((i & 63) == 0)
                compileProgressStep(i, n);
            const char *l = t->getText(i);
            while (*l == ' ')
                l++;
            const char *colon;
            offset[i + 1] = offset[i] + maxLineBytes(l, &colon);
            if (colon != NULL)
                labels.put(l, (size_t)(colon - l), i, true);
        }
        for (int i = n - 1; i >= 0; i--)
        {
            const char *line = t->getText(i);
            const BranchForm *form = branchFormOf(line);
            if (form == NULL)
                continue;
            const char *target = strrchr(line, ',');
            if (target == NULL)
                continue;
            target++;
            size_t len = strlen(target);
            // the first of the first n lines that is `target:` (a target
            // with a colon in it, never written, is looked for line by line)
            int found = -1;
            if (strchr(target, ':') == NULL)
            {
                found = labels.get(target, len);
                if (found >= n)
                    found = -1;
            }
            else
            {
                // (read line by line: the lines waiting go in first, and
                // the index, which has pointers into them, is made again
                // from the text -- each label's first line, as it holds)
                if (pending.count > 0)
                {
                    pending.flush(t);
                    labels.clear();
                    for (int k = 0; k < t->size(); k++)
                    {
                        const char *l = t->getText(k);
                        while (*l == ' ')
                            l++;
                        const char *colon;
                        maxLineBytes(l, &colon);
                        if (colon != NULL)
                            labels.put(l, (size_t)(colon - l), k, true);
                    }
                }
                for (int k = 0; k < n && found < 0; k++)
                {
                    const char *l = t->getText(k);
                    while (*l == ' ')
                        l++;
                    if (strncmp(l, target, len) == 0 && l[len] == ':')
                        found = k;
                }
            }
            if (found >= 0)
            {
                int k = found;
                // the label's own padding and the branch's pc + 4 base
                int distance = offset[k] - offset[i];
                if (distance < 0)
                    distance = -distance;
                if (distance + 12 >= (1 << (form->bits - 1)))
                {
                    char *jump = NULL, *label = NULL;
                    bool relaxed = relaxBranch(t, i, form, &jump, &label);
                    changed = true;
                    if (relaxed)
                    {
                        // `j target` and `__relax_N:` after line i: added
                        // with the pass's others, in one move of the lines
                        // (every line read from here on is before line i,
                        // where nothing moves). The labels' places follow
                        // now, as if the two lines were there already.
                        pending.add(i, jump, label);
                        labels.shiftAbove(i, 2);
                        const char *l = label; // (the index keeps this pointer: until the flush)
                        while (*l == ' ')
                            l++;
                        const char *colon = strchr(l, ':');
                        if (colon != NULL)
                        {
                            int was = labels.get(l, (size_t)(colon - l));
                            if (was < 0 || was > i + 2)
                                labels.put(l, (size_t)(colon - l), i + 2);
                        }
                    }
                }
            }
        }
        pending.flush(t);
        free(offset);
    }
}

// Assembles in one pass: branches that might be out of range are relaxed
// first (relaxBranches()), so the text can be consumed as it is assembled
// instead of kept, or copied, for a second pass -- on a large script the
// text is one of the biggest things in memory. A short branch still found
// out of range afterwards is reported as an error. On return the three
// Texts are consumed.
static asm_error_message_struct parseASMRelaxed(Text *_footer, Text *_header, Text *_content, parsedLines *asm_parsed)
{
    relaxBranches(_content);
    relaxBranches(_footer);
    asm_parsed->clear();
    asm_error_message_struct err = parseASM(_footer, _header, _content, asm_parsed);
    if (err.error)
        return err;
    for (int i = 0; i < asm_parsed->size(); i++)
    {
        result_parse_line *pl = asm_parsed->getChildAtPos(i);
        if (pl->op != opCodeType::jump || pl->calculateOfssetJump == NULL || (pl->branchBits == 0 && !pl->loopStart))
            continue;
        int index = findLabel(pl->getText(), asm_parsed);
        if (index < 0)
            continue;
        int32_t dif = (int32_t)getInstrAtPos(index)->address - (int32_t)pl->address - 4;
        if (pl->loopStart)
        {
            // the optimizer keeps loop bodies well inside this
            if (dif < 0 || dif > 255)
            {
                err.error = 1;
                err.error_message = string_format("line %d: loop body to %s out of range\n", pl->line, pl->getText());
                return err;
            }
            continue;
        }
        int32_t limit = 1 << (pl->branchBits - 1);
        if (dif < -limit || dif >= limit)
        {
            err.error = 1;
            err.error_message = string_format("line %d: branch to %s out of range\n", pl->line, pl->getText());
            return err;
        }
    }
    return err;
}

#if ASM_TARGET_RISCV
// ---------------------------------------------------------------------
// The RISC-V chips. The header (the table of addresses the code starts
// with, the globals' first values, the functions' names) is assembled as on
// Xtensa; the functions are translated to machine code (asm_riscv.cpp) and
// come after the table, their labels as lines of the assembler's list, so
// that the binary's own header is written by the same code.
// ---------------------------------------------------------------------
static int riscvSlot(const char *label, bool call)
{
    int index = findLabel((char *)label, &_asm_parsed);
    if (index < 0)
        return -1;
    // (what the loader puts there: createBinaryHeader() goes by this)
    if (call)
        getInstrAtPos(index)->op = opCodeType::external_call;
    else if (strncmp(label, "@_ext_", 6) == 0)
        getInstrAtPos(index)->op = opCodeType::external_var_label;
    return (int)getInstrAtPos(index)->address;
}

static void riscvFunction(const char *label, uint32_t address)
{
    result_parse_line line;
    line.op = opCodeType::label;
    line.address = address;
    line.addText(string_format("%s", label)); // (the pool keeps it)
    _asm_parsed.push_back(line);
}

static asm_error_message_struct parseRiscv(Text *_footer, Text *_header, Text *_content)
{
    // the header alone first: its table's size, and what the globals start with
    int slots = 0;
    tmp_exec = NULL;
    _address_instr = _address_data = _tmp_data_address = 0;
    _data_size = tmp_data_size = 0;
    for (int i = 0; i < _header->size(); i++)
    {
        char *line = _header->getText(i);
        if (strncmp(line, ".bytes", 6) != 0)
            continue;
        slots++;
        char *rest = trim(line + 6);
        if (strchr(rest, ' ') != NULL)
            tmp_data_size += (uint32_t)((strtol(rest, NULL, 10) / 4) * 4 + 4);
    }
    const uint32_t table = (uint32_t)slots * 4;
    asm_error_message_struct error = {NULL, 0};
    // (the assembler writes the table's words, zeros, and each value it stages)
    uint8_t *head = (uint8_t *)calloc(1, table + 16 + tmp_data_size + 8);
    tmp_exec = head;
    tmp_binary_data = head + table + 16;
    labelCacheReset();
    assembleTotal = _header->size() + _content->size() + _footer->size();
    compileProgress(PROGRESS_ASM_LINES, "assembling");
    _asm_parsed.reserve(_header->size() + 64);
    assembleBuffer(_header, 0, &_asm_parsed, &error);
    _data_size = _address_data;

    vect<uint32_t> code;
    const RiscvLabels labels = {riscvSlot, riscvFunction};
    char *problem = NULL;
    if (!error.error)
    {
        problem = riscvTranslate(_content, code, table, labels);
        if (problem == NULL)
            problem = riscvTranslate(_footer, code, table, labels);
        char *late = riscvLinkCalls(code, table);
        if (problem == NULL)
            problem = late;
    }
    compileProgress(PROGRESS_ASM_LINES_END, "assembling");
    if (problem != NULL)
    {
        error.error = 1;
        error.error_message = problem;
    }
    if (error.error)
    {
        free(head);
        tmp_exec = NULL;
        labelCacheReset();
        return error;
    }
    _instr_size = table + (uint32_t)code.size() * 4;
    _instr_size = (_instr_size / 8) * 8 + 8;
    tmp_instr_size = _instr_size + (tmp_data_size / 4) * 4 + 4;
    tmp_exec = (uint8_t *)calloc(1, tmp_instr_size);
    if (code.size() > 0)
        memcpy(tmp_exec + table, code.getptr(0), (size_t)code.size() * 4);
    memcpy(tmp_exec + _instr_size, tmp_binary_data, tmp_data_size);
    tmp_binary_data = tmp_exec + _instr_size;
    free(head);
    return error;
}
#endif

Binary createBinary(Text *_footer, Text *_header, Text *_content, bool display)
{
    Binary bin;
    bin.binary_data = NULL;
    bin.function_data = NULL;
    bin.error.error = 0;
    _asm_parsed.clear();

#if ASM_TARGET_RISCV
    asm_error_message_struct err = parseRiscv(_footer, _header, _content);
#else
    asm_error_message_struct err = parseASMRelaxed(_footer, _header, _content, &_asm_parsed);
#endif

    _header->clear();
    _content->clear();
    _footer->clear();

    if (err.error == 0)
    {
#if ASM_TARGET_RISCV
        asm_error_message_struct error = {NULL, 0}; // (its jumps are done)
#else
        asm_error_message_struct error = calculateJump(tmp_exec, &_asm_parsed);
#endif
        if (error.error == 1)
        {
            bin.error = error;
            _asm_parsed.clear();
            asm_text.clear();
            freeLoopHeads();
            return bin;
        }

        if (display)
        {
            for (int i = 0; i < _asm_parsed.size(); i++)
            {
                result_parse_line *line = _asm_parsed.getChildAtPos(i);
                if (line->op == opCodeType::label)
                    printf("%08x\t<%s>:\n", (unsigned int)line->address, line->getText());
                else
                    printf("%08x\t%08x\t%s\n", (unsigned int)line->address,
                           (unsigned int)line->bincode, line->getText());
            }
        }

        uint8_t *rr = createBinaryHeader(&_asm_parsed);
        labelCacheReset();

        bin.binary_data = tmp_exec;
        bin.function_data = rr;
        bin.function_size = binary_header_size;
        bin.data_size = _data_size;
        bin.instruction_size = _instr_size;
        bin.tmp_instruction_size = tmp_instr_size;
    }
    else
    {
        bin.error = err;
        bin.error.error = 1;
    }
    _asm_parsed.clear();
    asm_text.clear();
    freeLoopHeads();
    return bin;
}
