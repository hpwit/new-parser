# The struct IR: plan

The compiler's intermediate form is lines of assembly text: `visitnode.cpp`
prints them (~540 `string_format` calls), the passes in `optimize.cpp` match
them back with `strcmp`/`sscanf`, and `asm_parser.cpp` re-parses every line
into `result_parse_line` before encoding. The `asm_optimzed` branch made the
text machinery fast (the pooled hash, the arenas, the label hash), but the
round trip itself remains: every instruction is formatted once and parsed
twice, and costs ~25 bytes of text plus a hash entry while it lives.

Replacing the text with a struct removes the formatting, both parses and
most of the per-line memory, and turns every optimizer pattern into integer
compares. Measured expectations, from profiling the current branch: another
3-5x on compile time, roughly half the remaining compile heap.

## The struct

One line becomes (12 bytes, in a flat `parsedLines`-style array):

    struct IRLine {
        uint16_t op;        // asmInstruction, plus label/pseudo kinds
        uint8_t  flags;     // label-target, no-cross, blanked
        uint8_t  nops;
        int32_t  v0, v1;    // registers or immediates, by the op's shape
        union { int32_t v2; uint32_t nameref; };   // nameref: asm_text, for
    };                      // labels, l32r targets, call names, .bytes

The operand shapes already exist as the `op_*` tables in `asm_encoders.h`;
the encoders (`bin_*`) take the same values array the struct holds. Text is
kept only as a *printer* (debugging, `display()`, inline asm input), never
as the working form.

## Done first: where the time went (stage 0)

A profile of GT 32's compile on a computer (CitySandbox, 3900 lines)
showed the time in a few analyses, not in the text as such: the
optimizer's register questions (`liveAcrossCall()` parsed every line once
per register it looked for, `buildFlow()` re-parsed a function after each
round of `allocateLoopRegisters()`), searches for a label through the
whole text once per branch (`relaxBranches()`, `findLoopHeads()`,
`buildFlow()`: quadratic), and allocations (`str_split()` one per token,
`snprintf("%s")` as a copy). So the struct came in where it is read,
before the emitter writes it:

- `src/ir.h`: `IRLine`, a line decoded once (kind, the registers named
  first and later, read and written, a call's argument count), and
  `IRCache`, the decoded lines of one function kept by address, forgotten
  when `Text` frees a line. `regRole()` and `registerUseDef()` answer from
  it; built with `-DIR_VERIFY` they also ask the text and stop at the first
  difference (none over every script of the repository).
- `src/name_index.h`: a name -> line table for the label searches.
- `src/split_result.h`: one split, cut in place, no allocation per token.

Measured on a computer: GT 32 604 ms -> 208 ms a compile; every script of
the repository 43-47% faster, and compiled to the same machine code
(`test/corpus/compare.py`). The compile's heap peak is unchanged (the
memory budget test: 260264 B, was 260744 B).

The stages below still stand: the text is still what the emitter writes
and the assembler reads, and the memory it costs is still there.

## Staged migration (each stage compiles, tests green, committed)

**Progress (branch `struct-ir-2`):** stage 1 done, stage 2 started.
`src/ir_buffer.h`: `IRInstr` (16 bytes: `op`, `nops`, three numbers, or a
pooled line of text) and `IRBuffer`, Text's cursor API copied method by
method onto an array of them, plus `emit(op, a, b, c)`. visitnode.cpp
writes into `irContent` / `irFooter` / `irAsmFunctions`; `flush()` prints
them into `content` / `footer` / `asmFunctions` for the optimizer --
`irContent` after each function, as the parser generates each function as
soon as it is read, so only one function's records are alive at a time
(the memory budget test has ~2 KB of room: a whole script's records next
to its text would not fit). Text lines are pooled in the destination Text
from the start, so flushing them moves a pointer. 169 of visitnode's
`addAfter(string_format(op, ...))` with numbers only are `emit()`; the 228
others (labels, names, `%s`, four operands) are still text. Same bytes for
every script, same heap peak (260192 B), same compile time.

Stage 2, the named lines: a line written as text is decoded into a record
when it can be -- a mnemonic of `src/ir_mnemonics.h` (127, every one the
compiler writes) and up to three operands, each an `a`/`f` register, a
number or a name (an index in the buffer's names, pooled in its Text); a
label; a blanked line -- and kept only when the record prints back the
same characters, so the bytes cannot change. `extui`'s fourth operand
shares the third's slot. Over the repository's scripts: 29102 lines from
`emit()`, 49055 decoded, 11422 labels and blanks, 26 left as text
(`call8  @___div(d|d)`, two spaces), of 89605. Same bytes, same heap peak;
compile +3-9% on a computer (a decode and a print more per line, until
stages 3-4 drop the optimizer's and the assembler's reading of the text).
The generator's own folds (a constant's `movi` folded into an `addi`, a
shift, a multiply, a division) ask `currentMovi()` instead of reading the
last line as text; `emit()` builds the same record a decoded line has.

Stage 3 started: the optimizer runs on each function as soon as it is
generated (`optimizeFunction()` in parser.cpp: irContent flushes into
`functionText`, the passes run on it in the same order, the lines go to
the end of content), instead of once over the whole program. Same bytes
for every script: no pass looks beyond a function. The heap peak of the
memory budget test drops from 260192 to 243808 B (the passes' tables are
a function's size). For now each line is pooled twice (functionText, then
content): +15-24% compile time on a computer, until the passes read the
records and the buffer flushes straight into content.

1. **The emitter API.** `emit(op, a, b, c)` / `emitLabel(nameref)` on a new
   `IRBuffer`, plus `emitText(line)` which parses one line with the current
   `parseline()` (inline assembly, the few hand-written blocks like
   `_ffdiv[]`). `IRBuffer` replaces `Text` for content/footer only; `Text`
   stays for the tokenizer (`all_text`) and `asm_text`, which are string
   tables, not instruction streams.
2. **visitnode.** Mechanical: `bufferText->addAfter(string_format(asmInstr,
   r1, r2, r3))` becomes `buffer->emit(asmInstr, r1, r2, r3)`. The
   `string_format(asmInstructionsName[i], ...)` table maps 1:1 -- the enum
   is already in hand at every call site. The iterator dance
   (`putIteratorAtPos`, `sp` positions, `addAfter(pos, ...)`) maps to
   insert-at-index on the flat array; `blankCurrent()` sets the blanked
   flag instead of swapping in " ".
3. **optimize.** Each pass's `strncmp`/`sscanf` head becomes a switch on
   `op` and field reads. Port in this order (simplest first):
   `foldAddressScales`, `scheduleLoadUse`, Pass 1 reload-blanking,
   `optimizeSpeed`, `preserveAcrossCalls`, `promoteFrameSlots`,
   `allocateLoopRegisters` (`registerUseDef` becomes a table lookup on
   `op`). MiniXtensa in `test/host` grows an IR entry point, or interprets
   the printer's output -- the equivalence tests keep their meaning.
4. **The assembler.** `parseline()` collapses to: labels and pseudos as
   today, everything else straight to the encoder with the struct's values
   (the narrow-form choice moves with it). `splitOpcodeOperande`,
   `operandeParse` and the mnemonic chain remain only behind `emitText()`.
5. **Two-pass sizing** (now nearly free): a first walk sums real sizes, so
   `_instr_size`/`tmp_instr_size` stop being the `lines*3` estimate, data
   addresses are exact, and a `.bin` stops carrying ~15% of dead tail
   (wickwire today: 109 KB buffer for 63.6 KB of code -- the serialized
   file, the FFat copy and the load-time PSRAM copy all shrink).
6. **Cleanups unlocked:** the register allocator at emission (subsumes the
   post-hoc promotion passes), `LOOP`/`LOOPNEZ` for counted loops (sizes
   and nesting are visible in the IR), the single-expression inliner at the
   AST level feeding the emitter.

## Invariants to keep

- The fuzzer (`test/fuzz`, QEMU) and `test/host` must pass at every stage;
  binaries should stay bit-identical through stages 1-3 (the IR prints to
  the same text until stage 4 flips the assembler).
- `.bytes` payloads are binary (NULs) -- they keep the nameref/size path.
- Inline assembly functions still enter through the text parser.
- `asm_text`'s `nameref` is `int16_t`: widen to `int32_t` when the struct
  lands (a giant script's unique label texts could pass 32767).
