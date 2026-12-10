#pragma once
// The code generator's output, one record per line: stage 1 of the struct IR
// (docs/struct_ir_plan.md).
//
// visitnode.cpp writes its lines here instead of into a Text. A line is
// either an instruction kept as numbers -- emit(op, a, b, c), op an entry of
// asmInstructionsName whose operands are all numbers -- or a line of text, as
// before (labels, data, anything with a name in it). The cursor and the
// positions work exactly as Text's do (addAfter(pos, ...), the sp stack,
// putIteratorAtPos(), blankCurrent()...), each method a copy of Text's with
// an index in place of the pointer, so the code generator does not change.
//
// The optimizer and the assembler still read text: flush() prints the lines
// into the Text the buffer is for (content, footer, asmFunctions) and
// empties the buffer. visitnode.cpp flushes `content` after each function,
// so only one function's records are alive at a time (the compile's memory
// budget leaves no room for a whole script of them). Text lines are pooled
// in that Text from the start: flushing them moves a pointer.
#include <stdint.h>
#include "stackfunctions.h"

// A line is one of:
// - emit()'s: op an asmInstruction, its format filled with nops numbers
//   (flags IR_FORMAT);
// - an instruction decoded from its text (flags 0): op an index in
//   irMnemonics (ir_mnemonics.h), nops operands, each an `a` or `f`
//   register, a number, or a name (an index in the buffer's names), its
//   kind in two bits of flags (irKind());
//   With four operands (extui's), the last two are numbers from 0 to
//   65535, both in v[2] (nops 4);
// - a label (IR_OP_LABEL): v[0] its name;
// - a blanked line (IR_OP_BLANK), printed " ";
// - a line of text (IR_OP_TEXT): anything else, or a line that would not
//   print back the same (spaces, a comment, a fourth operand...).
#define IR_OP_TEXT 0xFFFF
#define IR_OP_LABEL 0xFFFE
#define IR_OP_BLANK 0xFFFD

#define IR_FORMAT 1
enum IROperandKind
{
    IR_REG_A,
    IR_REG_F,
    IR_NUMBER,
    IR_NAME,
};
inline int irKind(uint8_t flags, int i) { return (flags >> (1 + 2 * i)) & 3; }

struct IRInstr
{
    uint16_t op;
    uint8_t nops;
    uint8_t flags;
    union
    {
        int32_t v[3];
        char *text; // IR_OP_TEXT: pooled in the destination Text
    };
};

class IRBuffer
{
public:
    explicit IRBuffer(Text *dest);
    ~IRBuffer();

    // An instruction as numbers: printed as string_format(op, a, b, c) is.
    // op's format must take only numbers (%d), nops of them.
    void emit(int op);
    void emit(int op, int a);
    void emit(int op, int a, int b);
    void emit(int op, int a, int b, int c);

    // Text's API, the same meaning (see stackfunctions.h). A char * given
    // is owned from then on, as with Text; a const char * is copied.
    void addAfter(char *s);
    void addAfter(const char *s);
    void addAfter(int pos, char *s);
    void addBefore(char *s);
    void addBefore(const char *s);
    void addBefore(int pos, char *s);
    void addAfterNoDouble(char *s);
    void replaceText(int pos, char *s);
    void replaceText(int pos, const char *s);
    void blankCurrent();
    // The line under the cursor / the last line, as text. An instruction
    // is printed into a buffer of this object's: valid until the next call.
    char *current();
    // Whether the line under the cursor is `movi a<reg>,<number>`, and
    // the number: what the generator's folds look for (a constant operand).
    bool currentMovi(int reg, int32_t *value);
    char *back();
    void putIteratorAtPos(int pos);
    int currentPos();
    void begin();
    void end();
    void pop();
    int get();
    int size();
    void clear();

    // The lines, printed, appended to the destination Text; then empty.
    void flush();

    Stack<int> sp;

private:
    IRInstr *_lines = nullptr;
    int _size = 0, _cap = 0;
    int _it = 0; // the cursor: a line, or _size (Text's end())
    int position = 0;
    bool _beforeFirst = false;
    Text *_dest;
    char _print[160];

    // the names of the lines: pooled in _dest, given back by flush()/clear()
    char **_names = nullptr;
    int _nnames = 0, _capNames = 0;
    int addName(const char *s, int n);
    void releaseNames();

    IRInstr textLine(char *s); // s owned: a record when it prints back the same, else pooled in _dest
    bool decode(const char *s, IRInstr *l);
    void operand(const char *p, int n, IRInstr *l, int k);
    bool fromFormat(const char *f, const int *args, int nargs, IRInstr *l);
    void emitN(int op, int nops, int a, int b, int c);
    void addLine(const IRInstr &l);
    int insertAt(int at, const IRInstr &l); // returns at
    int childAt(int pos);                   // Text::getChildAtPos(): pos, or _size
    void release(IRInstr &l);
    char *printed(const IRInstr &l, char *out, size_t n);
};

extern IRBuffer irContent, irFooter, irAsmFunctions;
