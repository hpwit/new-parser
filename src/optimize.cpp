#include <limits.h>
#include "optimize.h"
#include "compile_progress.h"
#include "parser_define.h"
#include "string_functions.h"
#include "vect.h"
#include "name_index.h"
#include "ir.h"
#include "split_result.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// `src` into `dst`, cut to n - 1 characters: snprintf(dst, n, "%s", src)
// without the formatting machinery (a fifth of the loop-register pass's
// time went to it).
static inline void copyLine(char *dst, size_t n, const char *src)
{
    size_t len = strlen(src);
    if (len >= n)
        len = n - 1;
    memcpy(dst, src, len);
    dst[len] = 0;
}

static char *ownedCopy(const char *s)
{
    return string_format("%s", s);
}

// from/to/index track live "aY came from aX at line index" facts (as set up
// by a `movr` instruction) so a later use of aY can be rewritten to use aX
// directly and the movr dropped. from/to entries are owned copies (see
// ownedCopy) independent of the Text buffer's own strings.
static void trackReset(vect<char *> &from, vect<char *> &to, vect<int> &index)
{
    from.empty();
    to.empty();
    index.clear();
}

static void trackRemoveAt(vect<char *> &from, vect<char *> &to, vect<int> &index, int i)
{
    free(from.get(i));
    free(to.get(i));
    from.erase(i);
    to.erase(i);
    index.erase(i);
}

static void trackAdd(vect<char *> &from, vect<char *> &to, vect<int> &index, char *f, char *t, int idx)
{
    from.push_back(ownedCopy(f));
    to.push_back(ownedCopy(t));
    index.push_back(idx);
}

// Base register of a register-indirect load ("l8ui a14,a5,0" -> "a5"),
// written into `base` (empty if the line isn't one). Returns false only
// for a load that overwrites its own base -- "l32i a5,a5,0" -- which must
// not be tracked at all: an identical repeat is a second dereference,
// never a redundant reload. Pass 1 and
// optimizeSpeed() use it to forget a tracked load as soon as its base is
// rewritten: two textually identical loads only read the same address if
// the base still holds the same value. Confirmed load-bearing against
// examples/GameOfLife: `line1[i + 1] + line1[i]` compiles to the same
// `l8ui a14,a5,0` twice with `l32r a5,@_line1; add a5,a5,a4` re-deriving
// a5 in between, and the second load used to be blanked.
static bool indirectLoadBase(const char *op, const char *operands, char *base, size_t n)
{
    base[0] = 0;
    if (strcmp(op, "l32i") != 0 && strcmp(op, "l16i") != 0 &&
        strcmp(op, "l16ui") != 0 && strcmp(op, "l8ui") != 0)
        return true;
    const char *b = strchr(operands, ',');
    if (b == NULL)
        return true;
    b++;
    size_t len = strcspn(b, ",");
    if (len == 0 || len >= n)
        return true;
    if (strcspn(operands, ",") == len && strncmp(operands, b, len) == 0)
        return false;
    memcpy(base, b, len);
    base[len] = 0;
    return true;
}

// True if the store `line` (s8i/s16i/s32i/ssi, else false) may change
// what the tracked load `tracked` ("l32i a14,a1,92") read: same base and
// overlapping bytes, or any other base, which may point anywhere. Pass 1
// and optimizeSpeed() forget the load then. They used to forget it only
// when its base was rewritten: `l13 -= l13` stored the new value with
// `s32i a15,a1,92`, and the next `l32i a14,a1,92` was dropped as a repeat
// of the one before, reading the old value (fuzz seed 12212).
static bool storeMayClobber(const char *line, const char *tracked)
{
    // cheap test first: this runs for every line, once per register
    if (line[0] != 's' || tracked[0] != 'l')
        return false;
    char op[16], lop[16], lbase[16], sbase[16];
    int soff, loff;
    if (sscanf(line, "%15s %*[^,],%15[^,],%d", op, sbase, &soff) != 3)
        return false;
    int sw = strcmp(op, "s8i") == 0 ? 1 : strcmp(op, "s16i") == 0 ? 2
             : strcmp(op, "s32i") == 0 || strcmp(op, "ssi") == 0 ? 4 : 0;
    if (sw == 0)
        return false;
    if (sscanf(tracked, "%15s %*[^,],%15[^,],%d", lop, lbase, &loff) != 3)
        return false;
    int lw = strcmp(lop, "l8ui") == 0 ? 1 : strcmp(lop, "l16i") == 0 || strcmp(lop, "l16ui") == 0 ? 2
             : strcmp(lop, "l32i") == 0 ? 4 : 0;
    if (lw == 0)
        return false; // movi, l32r...: not a memory read
    if (strcmp(sbase, lbase) != 0)
        return true;
    return soff < loff + lw && loff < soff + sw;
}

// True if `operands`' first operand is exactly `reg` -- i.e. the line may
// write it. Stores and branches also name a register first without
// writing it; treating those as writes only costs a missed fold.
static bool firstOperandIs(const char *operands, const char *reg)
{
    size_t len = strcspn(operands, ",");
    return reg[0] != 0 && strlen(reg) == len && strncmp(operands, reg, len) == 0;
}

enum RegRole
{
    REG_UNTOUCHED,
    REG_READ,
    REG_WRITTEN
};
static RegRole regRole(const char *line, const char *reg, bool allVarargs = false);
static void trimmedLine(const char *src, char *dst, size_t n);
static bool isFunctionLabel(const char *line);
static bool lineWritesRegister(const char *line, const char *reg);
static bool writtenRegister(const char *line, char *out, size_t n);

// Pass 4 helper: blanks the `movr aY,aX` / `mov aY,aX` at `defPos` once a
// read of aY at line `usePos` has been rewritten to read aX instead --
// but only if nothing after `usePos` still reads aY before it is
// rewritten. Pass 4 used to blank the copy unconditionally at its first
// rewritten use; when that use was a branch (which also drops the tracked
// fact) or was followed by a label or call (which reset every fact),
// later reads of aY were left as they were, now reading a register nobody
// had loaded. Seen with safe_mode's bounds check: the index copied into
// a15 was compared (rewritten, copy blanked), then read again by the
// address computation that follows the check.
static void blankCopyIfDead(Text *text, int defPos, const char *reg, int usePos)
{
    char line[160];
    // Every read of aY between the copy and this use that Pass 4 knows how
    // to rewrite has been rewritten already; one still reading aY there is
    // an instruction it doesn't rewrite (srai/slli/mulsh/src... in ffloat
    // arithmetic), which still needs the copy.
    for (int j = defPos + 1; j < usePos; j++)
    {
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        if (regRole(line, reg) == REG_READ)
            return;
    }
    // The line being rewritten may itself overwrite aY
    // (`mull a15,a15,a11` -> `mull a15,a3,a11`): the copy is dead right
    // there, whatever reads a15 afterwards reads the new value.
    // A later write ends the search only on straight-line code: past a
    // branch or a label it may be on one path only (`bnez a13,L / movi
    // a13,-1 / ... / L: quos a14,a14,a13`), so the rest of the function
    // is searched for a read.
    trimmedLine(*text->getChildAtPos(usePos), line, sizeof(line));
    bool overwritten = lineWritesRegister(line, reg);
    bool straight = line[0] != 'b' && strncmp(line, "j ", 2) != 0;
    for (int j = usePos + 1; !overwritten && j < text->size(); j++)
    {
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        if (isFunctionLabel(line))
            break;
        if (strchr(line, ':') != NULL || line[0] == 'b' || strncmp(line, "j ", 2) == 0)
            straight = false;
        RegRole role = regRole(line, reg);
        if (role == REG_READ)
            return;
        if (role == REG_WRITTEN && straight)
            break;
    }
    text->replaceText(defPos, " ");
}

// A line cut at its blanks as SplitResult(line, " ") cuts it, for the first
// two words only and without copying the line when it has one blank at
// most (nearly every instruction: "op a,b,c"): the mnemonic alone is copied,
// the operands are read where they are. Any other line goes to SplitResult.
struct TwoWords
{
    TwoWords(const char *line)
    {
        const char *sp = strchr(line, ' ');
        if (sp == NULL)
        {
            // no blank: the line is its only word (none when it is empty)
            first = line;
            n = line[0] != 0 ? 1 : 0;
            return;
        }
        const size_t opLength = (size_t)(sp - line);
        if (sp[1] != 0 && strchr(sp + 1, ' ') == NULL && opLength < sizeof(op))
        {
            memcpy(op, line, opLength);
            op[opLength] = 0;
            first = op;
            second = sp + 1;
            n = 2;
            return;
        }
        slow = new SplitResult(line, " ");
    }
    ~TwoWords() { delete slow; }
    int size() { return slow != NULL ? slow->size() : n; }
    const char *get(int i) { return slow != NULL ? slow->get(i) : i == 0 ? first : second; }

private:
    char op[24];
    const char *first = NULL, *second = NULL;
    int n = 0;
    SplitResult *slow = NULL;
};

void optimize(Text *text)
{
    // Pass 1: for each register a3..a10, walk the buffer and blank out an
    // instruction that reloads a register with the exact same source
    // instruction as the last one seen for it, provided nothing since
    // (a label, a call, or an unrelated write to that register) could have
    // invalidated it.
    for (int regnum = 3; regnum < 11; regnum++)
    {
        compileProgressStep(regnum - 3, 8);
        char *registername = string_format("a%d", regnum);
        char *str = ownedCopy("__");
        char base[8] = "";

        for (int i = 0; i < text->size(); i++)
        {
            char *tmp = *text->getChildAtPos(i);
            if (tmp != NULL && strlen(tmp) > 0)
            {
                if (strncmp(tmp, "@_", 2) == 0 || strchr(tmp, ':') != NULL)
                {
                    free(str);
                    str = ownedCopy("__");
                }
                else
                {
                    TwoWords d(tmp);
                    if (d.size() > 0 && base[0] != 0 && atoi(base + 1) >= 8 &&
                        (strcmp(d.get(0), "call8") == 0 || strcmp(d.get(0), "callExt") == 0))
                    {
                        // the tracked register survives the call, its base doesn't
                        free(str);
                        str = ownedCopy("__");
                        base[0] = 0;
                    }
                    else if (d.size() > 0 && strcmp(d.get(0), "call8") == 0 && regnum >= 8)
                    {
                        free(str);
                        str = ownedCopy("_");
                    }
                    else if (d.size() > 1)
                    {
                        if (firstOperandIs(d.get(1), base) || storeMayClobber(tmp, str))
                        {
                            free(str);
                            str = ownedCopy("__");
                            base[0] = 0;
                        }
                        // NOTE: this is a prefix match inherited from the
                        // original algorithm, so "a1" also matches "a10",
                        // "a11", etc. Preserved as-is rather than changed
                        // to an exact-register match.
                        if (strncmp(d.get(1), registername, strlen(registername)) == 0)
                        {
                            if (strcmp(str, tmp) == 0)
                            {
                                text->replaceText(i, " ");
                            }
                            else
                            {
                                const char *op = d.get(0);
                                free(str);
                                if (strcmp(op, "movi") == 0 || strcmp(op, "l32i") == 0 ||
                                    strcmp(op, "l16i") == 0 || strcmp(op, "l16ui") == 0 ||
                                    strcmp(op, "l8ui") == 0 || strcmp(op, "movExt") == 0)
                                    str = ownedCopy(tmp);
                                else
                                    str = ownedCopy("__");
                                if (!indirectLoadBase(op, d.get(1), base, sizeof(base)))
                                {
                                    free(str);
                                    str = ownedCopy("__");
                                }
                            }
                        }
                    }
                }
            }
        }

        free(str);
        free(registername);
    }

    // Pass 2: a float.s reload is dead if either an identical float.s line
    // already ran with nothing since touching its destination register, or
    // the register a float.s loaded into gets overwritten before its first
    // use.
    char *before = ownedCopy(" ");
    int indexbefore = 0;
    char *torep = ownedCopy(" ");

    for (int i = 0; i < text->size(); i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp == NULL)
        {
            printf("************************** %d \n\r", i);
            continue;
        }
        if (strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0)
            continue;

        SplitResult d(tmp, " ");
        if (d.size() > 0 && strcmp(d.get(0), "float.s") == 0)
        {
            if (strcmp(tmp, before) == 0)
            {
                text->replaceText(indexbefore, " ");
                free(before);
                before = ownedCopy(" ");
            }
            else
            {
                free(before);
                before = ownedCopy(tmp);
                indexbefore = i;
                SplitResult d2(d.get(1), ",");
                free(torep);
                torep = ownedCopy(d2.size() > 1 ? d2.get(1) : " ");
            }
        }
        else if (strchr(d.get(0), ':') != NULL || strcmp(d.get(0), "call8") == 0 || strcmp(d.get(0), "callExt") == 0)
        {
            free(before);
            before = ownedCopy(" ");
            free(torep);
            torep = ownedCopy(" ");
        }
        else if (d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            if (d2.size() > 0 && strcmp(d2.get(0), torep) == 0)
            {
                free(before);
                before = ownedCopy(" ");
                free(torep);
                torep = ownedCopy(" ");
            }
        }
    }

    // Pass 3: fold "<op> aX,...; mov aY,aX" into "<op> aY,..." when aX is
    // otherwise dead right after the mov. movr (a register local read) is
    // folded as l32i (a stack local read) is: the code generator loads a
    // call's arguments one by one into a scratch register that can already
    // hold an earlier argument (`movi a13,1867` for the 4th, then `movr
    // a13,a7 / mov a11,a13` for the 2nd) and relies on this fold to never
    // actually write it. Only the destination is rewritten, never the
    // register local itself.
    free(torep);
    free(before);
    before = ownedCopy(" ");
    indexbefore = 0;

    for (int i = 0; i < text->size(); i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp == NULL)
            continue;
        if (strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0)
            continue;

        SplitResult d2(tmp, " ");
        if (d2.size() > 0 && strcmp(d2.get(0), "mov") == 0)
        {
            SplitResult d(before, " ");
            char *op = d.size() > 0 ? d.get(0) : (char *)"";
            if (d.size() > 1 &&
                (strcmp(op, "mull") == 0 || strcmp(op, "quou") == 0 || strcmp(op, "quos") == 0 ||
                 strcmp(op, "sub") == 0 || strcmp(op, "add") == 0 || strcmp(op, "mov") == 0 ||
                 strcmp(op, "movi") == 0 || strcmp(op, "l32i") == 0 || strcmp(op, "l32r") == 0 ||
                 strcmp(op, "l16i") == 0 || strcmp(op, "l16ui") == 0 || strcmp(op, "l8ui") == 0 ||
                 strcmp(op, "addi") == 0 || strcmp(op, "movr") == 0))
            {
                SplitResult p(d.get(1), ",");
                SplitResult p2(d2.get(1), ",");
                // a2 is this function's own implicit return-value register
                // (retw.n has no textual operand naming it -- the ABI just
                // reads whatever's in a2 -- so this pass, which only ever
                // looks at what the *visible* instruction stream reads
                // again, has no way to see that use). Folding a write into
                // a2 forward into some other destination -- e.g. an
                // outgoing call-argument register (a8..a15) right before a
                // call8/callExt that will clobber it -- would silently
                // lose the return value once optimize() runs a second time
                // over the now-compacted output (removeBlankLines() can
                // make lines adjacent that weren't when this fold first
                // had a chance to run, re-triggering it on the same value
                // a second time): a real, QEMU-confirmed bug for any
                // function that computes its return value, passes that
                // same value to an external call, and returns it
                // afterward (e.g. `int f(){int c; c=...; report(c); return
                // c;}`). Keeping the extra `mov aY,a2` intact is always
                // correct, just one instruction short of maximally
                // optimal.
                if (strcmp(p.get(0), "a2") == 0 && strcmp(p2.get(0), "a2") != 0)
                {
                    // fall through without folding
                }
                else if (p.size() > 0 && p2.size() > 1 && strcmp(p.get(0), p2.get(1)) == 0)
                {
                    text->replaceText(indexbefore, " ");
                    char *newstr = string_format("%s %s", d.get(0), p2.get(0));
                    for (int k = 1; k < p.size(); k++)
                        newstr = str_concat("%s,%s", newstr, p.get(k));
                    text->replaceText(i, newstr);
                    // replaceText() just freed the old content at i (which
                    // is what tmp still points to) and stored the
                    // replacement -- possibly a pooled duplicate rather
                    // than newstr itself. Re-read it so "before = tmp"
                    // below reflects what's actually there now.
                    tmp = *text->getChildAtPos(i);
                }
            }
        }

        free(before);
        before = ownedCopy(tmp);
        indexbefore = i;
    }
    free(before);

    // Pass 4: register-copy propagation. A `movr aY,aX` records "aY is
    // currently just a copy of aX"; later instructions that read aY get
    // rewritten to read aX directly and the movr's source slot is blanked,
    // until a label/call or a write to either register invalidates the
    // fact. Plain `mov aY,aX` gets the same treatment, but registered
    // separately, further down in this same pass's op-dispatch (see the
    // neg/abs/mov/sll/srl branch's own comment) -- `mov` already has to
    // run through that dispatch regardless (to consume/rewrite against
    // *older* facts, e.g. blanking a stale movr whose value this mov
    // itself is just forwarding), so folding trackAdd() into the tail of
    // that existing branch avoids re-processing the same line twice with
    // conflicting effects: doing it here too, as a second, independent
    // trigger, would have this pass's own dest-invalidation check (a few
    // lines into that same dispatch branch) immediately undo the fact
    // this trigger just added, since by the time dispatch runs, `from`
    // already contains this line's own destination register -- confirmed
    // the hard way, via a `movr a15,a2 / mov a2,a15` return-value
    // round-trip (previously fully eliminated) surviving intact once
    // both triggers ran independently on the same "mov a2,a15" line.
    vect<char *> from, to;
    vect<int> index;

    for (int i = 0; i < text->size(); i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp == NULL)
            continue;
        if (strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0)
            continue;

        SplitResult d(tmp, " ");
        if (d.size() == 0)
            continue;

        if (strcmp(d.get(0), "movr") == 0 && d.size() > 1)
        {
            SplitResult d1(d.get(1), ",");
            if (d1.size() > 1)
            {
                bool found = false;
                int ind = -1;
                for (int mp = 0; mp < index.size(); mp++)
                    if (strcmp(d1.get(1), to.get(mp)) == 0)
                    {
                        found = true;
                        ind = mp;
                    }
                if (found)
                    trackRemoveAt(from, to, index, ind);

                found = false;
                for (int mp = 0; mp < index.size(); mp++)
                    if (strcmp(d1.get(0), from.get(mp)) == 0)
                    {
                        found = true;
                        ind = mp;
                    }
                if (found)
                    trackRemoveAt(from, to, index, ind);

                trackAdd(from, to, index, d1.get(0), d1.get(1), i);
            }
        }

        if (strncmp(d.get(0), "b", 1) == 0 && d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            bool found = false;
            int ind = -1;
            for (int mp = 0; mp < index.size(); mp++)
                if (d2.size() > 0 && strcmp(d2.get(0), to.get(mp)) == 0)
                {
                    found = true;
                    ind = mp;
                }
            if (found)
                trackRemoveAt(from, to, index, ind);
        }

        // "mov" is the one op-dispatch branch below that can *establish*
        // a tracked fact (see its own comment), not just consume/
        // invalidate an existing one -- so, unlike every other branch
        // here, it still needs to run even when nothing is tracked yet
        // (e.g. fib()'s very first `mov a15,a10`, with no prior movr/mov
        // anywhere to have populated `index`).
        if (index.size() == 0 && strcmp(d.get(0), "mov") != 0)
            continue;

        char *op = d.get(0);
        if ((strcmp(op, "bnez") == 0 || strcmp(op, "beqz") == 0) && d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            char *newstr = string_format("%s ", op);
            bool found = false;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(0), from.get(mp)) == 0)
                {
                    newstr = str_concat("%s%s,", newstr, to.get(mp));
                    blankCopyIfDead(text, index.get(mp), from.get(mp), i);
                    found = true;
                }
            if (!found)
                newstr = str_concat("%s%s,", newstr, d2.get(0));
            newstr = str_concat("%s%s", newstr, d2.get(1));
            text->replaceText(i, newstr);
            // The original algorithm does not drop the tracked entry here
            // even when it was consumed above -- preserved as-is.
        }
        else if ((strcmp(op, "bge") == 0 || strcmp(op, "blt") == 0 || strcmp(op, "beq") == 0 ||
                  strcmp(op, "bne") == 0 || strcmp(op, "blti") == 0 || strcmp(op, "bgei") == 0 ||
                  strcmp(op, "beqi") == 0 || strcmp(op, "bnei") == 0 || strcmp(op, "bltui") == 0 ||
                  strcmp(op, "bgeui") == 0) &&
                 d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            char *newstr = string_format("%s ", op);
            bool found = false;
            int ind = -1;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(0), from.get(mp)) == 0)
                {
                    newstr = str_concat("%s%s,", newstr, to.get(mp));
                    blankCopyIfDead(text, index.get(mp), from.get(mp), i);
                    found = true;
                    ind = mp;
                }
            if (!found)
                newstr = str_concat("%s%s,", newstr, d2.get(0));
            if (found)
                trackRemoveAt(from, to, index, ind);

            found = false;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(1), from.get(mp)) == 0)
                {
                    newstr = str_concat("%s%s,", newstr, to.get(mp));
                    blankCopyIfDead(text, index.get(mp), from.get(mp), i);
                    found = true;
                    ind = mp;
                }
            if (!found)
                newstr = str_concat("%s%s,", newstr, d2.get(1));

            newstr = str_concat("%s%s", newstr, d2.get(2));
            text->replaceText(i, newstr);

            if (found)
                trackRemoveAt(from, to, index, ind);
        }
        else if ((strcmp(op, "movi") == 0 || strcmp(op, "rsr") == 0 || strcmp(op, "wsr") == 0 ||
                  strcmp(op, "ssl") == 0) &&
                 d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            bool found = false;
            int ind = -1;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(0), from.get(mp)) == 0)
                {
                    found = true;
                    ind = mp;
                }
            if (found)
                trackRemoveAt(from, to, index, ind);
        }
        else if ((strcmp(op, "neg") == 0 || strcmp(op, "abs") == 0 || strcmp(op, "mov") == 0 ||
                  strcmp(op, "sll") == 0 || strcmp(op, "srl") == 0 || strcmp(op, "sra") == 0) &&
                 d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            char *newstr = string_format("%s %s,", op, d2.get(0));
            bool found = false;
            int ind = -1;
            char *finalSrc = d2.get(1);
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(1), from.get(mp)) == 0)
                {
                    finalSrc = to.get(mp);
                    newstr = str_concat("%s%s", newstr, to.get(mp));
                    blankCopyIfDead(text, index.get(mp), from.get(mp), i);
                    found = true;
                    ind = mp;
                }
            if (!found)
                newstr = str_concat("%s%s", newstr, d2.get(1));
            text->replaceText(i, newstr);

            found = false;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(0), from.get(mp)) == 0)
                {
                    found = true;
                    ind = mp;
                }
            if (found)
                trackRemoveAt(from, to, index, ind);

            // A plain "mov aY,aX" (unlike neg/abs/sll/srl, which compute
            // something rather than copy verbatim) is itself a fresh,
            // trackable "aY is a copy of aX" fact -- e.g.
            // _visitcallFunctionNode() (visitnode.cpp) unconditionally
            // copies a just-returned call result out of a10 into a
            // scratch register this way, even when that register's only
            // use is the very next instruction (fib()'s `mov a14,a10`
            // right before `add a2,a15,a14`, which could just read
            // `add a2,a15,a10` instead). Register it here, using
            // whatever source this rewrite just settled on (finalSrc),
            // so a later line reading aY can still be rewritten straight
            // to aX -- skipped when finalSrc == the destination (a
            // rewritten-down-to-self-move, already handled by Pass 5).
            //
            // Deliberately done here, at the tail of this branch,
            // instead of as a second independent trigger alongside
            // "movr"'s above: a `mov` line unavoidably reaches this
            // branch regardless (to consume/rewrite against *older*
            // facts, same as this comment's example needs), so adding a
            // second, separate trigger for the same line would have this
            // branch's own dest-invalidation check just above
            // immediately undo the fact that other trigger had only just
            // added -- confirmed the hard way, via a
            // `movr a15,a2 / mov a2,a15` return-value round-trip
            // (previously fully eliminated by this exact branch) surviving
            // intact once both triggers ran independently on the same line.
            if (strcmp(op, "mov") == 0 && strcmp(d2.get(0), finalSrc) != 0)
                trackAdd(from, to, index, d2.get(0), finalSrc, i);
        }
        else if ((strcmp(op, "round.s") == 0 || strcmp(op, "floor.s") == 0 || strcmp(op, "float.s") == 0 ||
                  strcmp(op, "l32i") == 0 || strcmp(op, "s32i") == 0 || strcmp(op, "l16i") == 0 ||
                  strcmp(op, "l16si") == 0 || strcmp(op, "l16ui") == 0 || strcmp(op, "l8ui") == 0 ||
                  strcmp(op, "l8si") == 0 || strcmp(op, "s8i") == 0 || strcmp(op, "s16i") == 0 || strcmp(op, "addi") == 0 ||
                  strcmp(op, "trunc.s") == 0) &&
                 d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            char *newstr = string_format("%s %s,", op, d2.get(0));
            bool found = false;
            int ind = -1;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(1), from.get(mp)) == 0)
                {
                    newstr = str_concat("%s%s,", newstr, to.get(mp));
                    blankCopyIfDead(text, index.get(mp), from.get(mp), i);
                    found = true;
                    ind = mp;
                }
            if (!found)
                newstr = str_concat("%s%s,", newstr, d2.get(1));
            newstr = str_concat("%s%s", newstr, d2.get(2));
            text->replaceText(i, newstr);

            found = false;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(0), from.get(mp)) == 0)
                {
                    found = true;
                    ind = mp;
                }
            if (found)
                trackRemoveAt(from, to, index, ind);
        }
        else if ((strcmp(op, "remu") == 0 || strcmp(op, "rems") == 0 || strcmp(op, "or") == 0 || strcmp(op, "and") == 0 ||
                  strcmp(op, "mull") == 0 || strcmp(op, "sub") == 0 || strcmp(op, "add") == 0 ||
                  strcmp(op, "quou") == 0 || strcmp(op, "quos") == 0 ||
                  strcmp(op, "addx2") == 0 || strcmp(op, "addx4") == 0 || strcmp(op, "addx8") == 0 ||
                  strcmp(op, "subx2") == 0 || strcmp(op, "subx4") == 0 || strcmp(op, "subx8") == 0) &&
                 d.size() > 1)
        {
            SplitResult d2(d.get(1), ",");
            char *newstr = string_format("%s %s,", op, d2.get(0));
            bool found = false;
            int ind = -1;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(1), from.get(mp)) == 0)
                {
                    newstr = str_concat("%s%s,", newstr, to.get(mp));
                    blankCopyIfDead(text, index.get(mp), from.get(mp), i);
                    found = true;
                    ind = mp;
                }
            if (!found)
                newstr = str_concat("%s%s,", newstr, d2.get(1));

            found = false;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(2), from.get(mp)) == 0)
                {
                    newstr = str_concat("%s%s", newstr, to.get(mp));
                    found = true;
                    ind = mp;
                    blankCopyIfDead(text, index.get(mp), from.get(mp), i);
                }
            if (!found)
                newstr = str_concat("%s%s", newstr, d2.get(2));

            found = false;
            for (int mp = 0; mp < index.size(); mp++)
                if (strcmp(d2.get(0), from.get(mp)) == 0)
                {
                    found = true;
                    ind = mp;
                }
            if (found)
                trackRemoveAt(from, to, index, ind);

            text->replaceText(i, newstr);
        }
        else if (strchr(op, ':') != NULL || strcmp(op, "call8") == 0 || strcmp(op, "callExt") == 0)
        {
            trackReset(from, to, index);
        }

        // A copy "aY is aX" stops being true as soon as either register
        // is written -- aY by an instruction none of the branches above
        // knows about, or aX at all.
        // a later read of aY must then not be rewritten to read aX. The
        // branches above only drop a fact when aY itself is written. Seen
        // with call arguments, `mov a14,a10` (keep a call's result) ...
        // `mov a10,a13` (next argument into a10) ... `mov a11,a14`: the
        // last line was rewritten to `mov a11,a10`, passing the other
        // argument twice. Checked after this line's own rewrite, which
        // may legitimately read aX before writing it.
        char *now = *text->getChildAtPos(i);
        char written[8];
        if (now != NULL && writtenRegister(now, written, sizeof(written)))
        {
            for (int mp = index.size() - 1; mp >= 0; mp--)
                if (strcmp(to.get(mp), written) == 0 ||
                    (strcmp(from.get(mp), written) == 0 && index.get(mp) != i))
                    trackRemoveAt(from, to, index, mp);
        }
    }
    trackReset(from, to, index);

    // Pass 5: "mov aX,aX" is always a no-op.
    for (int i = 0; i < text->size(); i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp == NULL || strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0)
            continue;

        SplitResult d(tmp, " ");
        if (d.size() > 1 && strcmp(d.get(0), "mov") == 0)
        {
            SplitResult d2(d.get(1), ",");
            if (d2.size() > 1 && strcmp(d2.get(0), d2.get(1)) == 0)
                text->replaceText(i, " ");
        }
    }

    // Pass 6: a load immediately following a store to the same address is
    // redundant -- the register the store just came from already holds the
    // value the load would fetch.
    for (int i = 1; i < text->size(); i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp == NULL || strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0)
            continue;

        SplitResult d(tmp, " ");
        if (d.size() < 2)
            continue;

        const char *loadOp = NULL;
        const char *storeOp = NULL;
        if (strcmp(d.get(0), "l32i") == 0)
        {
            loadOp = "l32i";
            storeOp = "s32i";
        }
        else if (strcmp(d.get(0), "l8ui") == 0)
        {
            loadOp = "l8ui";
            storeOp = "s8i";
        }
        else if (strcmp(d.get(0), "lsi") == 0)
        {
            loadOp = "lsi";
            storeOp = "ssi";
        }
        if (loadOp == NULL)
            continue;

        char *prev = *text->getChildAtPos(i - 1);
        if (prev == NULL || strcmp(prev, " ") == 0 || strcmp(prev, "") == 0)
            continue;

        SplitResult d2(prev, " ");
        if (d2.size() > 1 && strcmp(d2.get(0), storeOp) == 0 && strcmp(d2.get(1), d.get(1)) == 0)
            text->replaceText(i, " ");
    }
}

// See optimize.h's doc comment for why this is a separate pass from
// optimize()'s own Pass 1 rather than just widening that loop's bound:
// Pass 1's call8-only invalidation (`regnum >= 8`) is safe for a3..a10
// because only call8 (a windowed call, shifting the register file by 8)
// ever runs between two of its tracked reloads in practice at that
// range -- but a11..a15 is also exactly where callExt (an *unwindowed*
// call into arbitrary host C code, e.g. atan2/hypot/hsv in
// examples/MultiEffectController.ino-style scripts) passes outgoing
// arguments and receives its return value, so a callExt in between two
// otherwise-identical reloads has to invalidate them too, not just
// call8 -- confirmed load-bearing against a real script (verbatim from
// a user session): `movi a14,96` reloaded a few lines after an
// identical one, with a `callExt a8,@_hypot(num|num)` sitting in
// between, must NOT be treated as redundant, while the same reload
// pattern with no call in between (the common case: two array stores
// sharing one index sub-expression, e.g. rMapAngle[i]=...;
// rMapRadius[i]=...; from the same script) safely is.
void optimizeSpeed(Text *text)
{
    for (int regnum = 11; regnum < 16; regnum++)
    {
        char *registername = string_format("a%d", regnum);
        char *str = ownedCopy("__");
        char base[8] = "";

        for (int i = 0; i < text->size(); i++)
        {
            char *tmp = *text->getChildAtPos(i);
            if (tmp != NULL && strlen(tmp) > 0)
            {
                if (strncmp(tmp, "@_", 2) == 0 || strchr(tmp, ':') != NULL)
                {
                    free(str);
                    str = ownedCopy("__");
                }
                else
                {
                    SplitResult d(tmp, " ");
                    if (d.size() > 0 && (strcmp(d.get(0), "call8") == 0 || strcmp(d.get(0), "callExt") == 0))
                    {
                        free(str);
                        str = ownedCopy("_");
                    }
                    else if (d.size() > 1)
                    {
                        if (firstOperandIs(d.get(1), base) || storeMayClobber(tmp, str))
                        {
                            free(str);
                            str = ownedCopy("__");
                            base[0] = 0;
                        }
                        // Same prefix-match caveat as Pass 1: "a1" also
                        // matches "a10".."a15". Not an issue here since
                        // registername is always exactly 3 characters
                        // ("a11".."a15"), so it can only prefix-match
                        // itself.
                        if (strncmp(d.get(1), registername, strlen(registername)) == 0)
                        {
                            if (strcmp(str, tmp) == 0)
                            {
                                text->replaceText(i, " ");
                            }
                            else
                            {
                                char *op = d.get(0);
                                free(str);
                                // l32r is included here (unlike Pass 1)
                                // because its operand is always a label --
                                // a compile-time-constant address -- so a
                                // repeated `l32r aY,@_same_label` is always
                                // safe to treat as a redundant reload, not
                                // just the register-indirect loads Pass 1
                                // already trusts.
                                if (strcmp(op, "movi") == 0 || strcmp(op, "l32i") == 0 ||
                                    strcmp(op, "l16i") == 0 || strcmp(op, "l16ui") == 0 ||
                                    strcmp(op, "l8ui") == 0 || strcmp(op, "movExt") == 0 ||
                                    strcmp(op, "l32r") == 0)
                                    str = ownedCopy(tmp);
                                else
                                    str = ownedCopy("__");
                                if (!indirectLoadBase(op, d.get(1), base, sizeof(base)))
                                {
                                    free(str);
                                    str = ownedCopy("__");
                                }
                            }
                        }
                    }
                }
            }
        }

        free(str);
        free(registername);
    }

    // Pass 2: a `retw.n` immediately following another `retw.n` (nothing
    // but blanked-out lines in between -- no label, meaning nothing can
    // jump into it) is unreachable dead code. _visitdefFunctionNode()
    // (visitnode.cpp) always appends its own closing retw.n after
    // visiting a function's body, regardless of whether the body's last
    // statement was already a `return` (whose own retw.n comes from
    // _visitreturnNode) -- so *every* function ending in `return`, not
    // just this one, compiles with this exact dead instruction. Confirmed
    // against examples/FibonacciTiming.ino's fib(): its compiled
    // `@_fib(num)` ends in "add a2,a15,a14 / retw.n / retw.n", the second
    // one dead. A label resets `sawRetw` (not just the immediately-prior
    // line) since a blanked-out line in between must not hide an
    // intervening label this second retw.n could actually be a real
    // jump target for.
    bool sawRetw = false;
    for (int i = 0; i < text->size(); i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp == NULL || strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0)
            continue;

        if (strchr(tmp, ':') != NULL)
        {
            sawRetw = false;
            continue;
        }

        if (strcmp(tmp, "retw.n") == 0)
        {
            if (sawRetw)
                text->replaceText(i, " ");
            else
                sawRetw = true;
        }
        else
        {
            sawRetw = false;
        }
    }

    // Pass 3: an `ssai N` while SAR is already known to hold N is
    // redundant -- every ffloat multiply ends in "ssai 16 / src", so a
    // run of them sets SAR over and over. SAR is known from an ssai until
    // a label (a jump may come in with any SAR), a function start, a call
    // (the callee may shift), or any other instruction that writes SAR.
    int sar = -1;
    for (int i = 0; i < text->size(); i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp == NULL || strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0)
            continue;
        char line[64];
        trimmedLine(tmp, line, sizeof(line));
        if (strncmp(line, "@_", 2) == 0 || strchr(line, ':') != NULL || strncmp(line, "call", 4) == 0)
        {
            sar = -1;
            continue;
        }
        if (strncmp(line, "ssai ", 5) == 0)
        {
            int n = atoi(line + 5);
            if (n == sar)
                text->replaceText(i, " ");
            sar = n;
        }
        else if (strncmp(line, "ssl ", 4) == 0 || strncmp(line, "ssr ", 4) == 0 ||
                 strncmp(line, "ssa8", 4) == 0 || strncmp(line, "wsr", 3) == 0 ||
                 strncmp(line, "xsr", 3) == 0)
            sar = -1;
    }
}

// See optimize.h's own comment: physically deletes every line optimize()/
// optimizeSpeed() left blanked out (" " or "") instead of erasing in
// place, now that no pass still needs those slots to keep their original
// position. Walks backwards so each erase() (a memmove, see vect.h)
// never disturbs the indices of entries not yet visited.
// Frees the blank lines, then closes the gaps in one move: erasing them
// one by one moved every line after each (~400 MB of memmove for a 46 KB
// script, with the loop-register pass's eraseBlankLines()).
void removeBlankLines(Text *text)
{
    int n = text->size();
    for (int i = 0; i < n; i++)
    {
        char *tmp = *text->getChildAtPos(i);
        if (tmp != NULL && (strcmp(tmp, " ") == 0 || strcmp(tmp, "") == 0))
            text->releaseLine(i);
    }
    text->compactLines(0, n);
}

// ---------------------------------------------------------------------
// preserveAcrossCalls() -- see optimize.h.
// ---------------------------------------------------------------------

// Copies `src` into `dst` without leading/trailing blanks.
static void trimmedLine(const char *src, char *dst, size_t n)
{
    dst[0] = 0;
    if (src == NULL)
        return;
    while (*src == ' ')
        src++;
    size_t len = strlen(src);
    while (len > 0 && src[len - 1] == ' ')
        len--;
    if (len >= n)
        len = n - 1;
    memcpy(dst, src, len);
    dst[len] = 0;
}

// A line past its leading blanks ("" for none): what trimmedLine() starts
// with, for a test that only looks at a line's start.
static inline const char *pastBlanks(const char *line)
{
    if (line == NULL)
        return "";
    while (*line == ' ')
        line++;
    return line;
}

static bool isCallLine(const char *line)
{
    return strncmp(line, "callExt ", 8) == 0 || strncmp(line, "call8 ", 6) == 0;
}

static bool isFunctionLabel(const char *line)
{
    size_t len = strlen(line);
    return len > 2 && strncmp(line, "@_", 2) == 0 && line[len - 1] == ':';
}

// Instructions whose first operand is written without being read. For
// anything not listed here (stores, branches, maddn.s-style accumulating
// ops, anything unknown), a register named as first operand is assumed to
// be read -- the safe direction: it can only cause a save/restore pair
// that wasn't strictly needed.
static bool writesFirstOperandOnly(const char *op)
{
    return irWritesFirstOperandOnly(op, strlen(op)); // the list is in ir.cpp
}

// The register `line` writes, if any, into `out`. Every instruction this
// compiler emits that names a register first writes it, except stores,
// branches, jumps, calls and returns.
static bool writtenRegister(const char *line, char *out, size_t n)
{
    char buf[160];
    trimmedLine(line, buf, sizeof(buf));
    if (buf[0] == 0 || strchr(buf, ':') != NULL)
        return false;
    char *sp = strchr(buf, ' ');
    if (sp == NULL)
        return false;
    *sp = 0;
    const char *op = buf;
    if (op[0] == 'b' || op[0] == 'j' || strncmp(op, "call", 4) == 0 || strncmp(op, "retw", 4) == 0 ||
        strcmp(op, "s8i") == 0 || strcmp(op, "s16i") == 0 || strcmp(op, "s32i") == 0 || strcmp(op, "ssi") == 0 ||
        strcmp(op, "entry") == 0)
        return false;
    const char *reg = sp + 1;
    while (*reg == ' ')
        reg++;
    size_t len = strcspn(reg, ", ");
    if (len == 0 || len >= n || (reg[0] != 'a' && reg[0] != 'f'))
        return false;
    memcpy(out, reg, len);
    out[len] = 0;
    return true;
}

// True if `line` is an instruction that writes its first operand and that
// operand is `reg` -- whether or not it also reads `reg` as a source.
static bool lineWritesRegister(const char *line, const char *reg)
{
    const char *sp = strchr(line, ' ');
    if (sp == NULL || strchr(line, ':') != NULL)
        return false;
    char op[24];
    size_t opLen = (size_t)(sp - line);
    if (opLen >= sizeof(op))
        return false;
    memcpy(op, line, opLen);
    op[opLen] = 0;
    if (!writesFirstOperandOnly(op))
        return false;
    while (*sp == ' ')
        sp++;
    size_t len = strcspn(sp, ", ");
    return len == strlen(reg) && strncmp(sp, reg, len) == 0;
}

// What `line` does to `reg` (see the call case inside).
// Number of argument registers (a10..) a call line passes, from its
// label's signature: `call8 @_f(num|num)` -> 2, `callExt a8,@_g()` -> 0.
// A struct method (`@_Foo.bump()`) also gets `this` in a10. A variadic
// one (`@_printfln(char*|Args)`) may use all six: `allVarargs` counts
// them all, otherwise its signature's count stands (what the liveness
// scan of preserveAcrossCalls() has always used).
static int callArgumentCount(const char *line, bool allVarargs = false)
{
    const char *open = strchr(line, '(');
    if (open == NULL)
        return 0;
    if (allVarargs && strstr(open, "Args") != NULL)
        return 6;
    const char *label = strchr(line, '@');
    int n = label != NULL && memchr(label, '.', (size_t)(open - label)) != NULL ? 1 : 0;
    if (open[1] != ')')
    {
        n++;
        for (const char *p = open + 1; *p && *p != ')'; p++)
            if (*p == '|')
                n++;
    }
    return n > 6 ? 6 : n;
}

static RegRole regRoleText(const char *line, const char *reg, bool allVarargs)
{
    if (line[0] == 0 || strchr(line, ':') != NULL)
        return REG_UNTOUCHED;
    if (isCallLine(line))
    {
        // A call reads its argument registers a10..a(10+n-1) -- a value
        // set up as an argument, then kept there across another call made
        // for a later argument, is live across that other call. Anything
        // else the call changes is not a read; the caller sets arguments
        // with explicit instructions, so treating it as a write would hide
        // a value that has to survive two calls in a row (`a * (f() + g())`)
        // from the first one's scan.
        if (reg[0] == 'a')
        {
            int r = atoi(reg + 1);
            if (r >= 10 && r < 10 + callArgumentCount(line, allVarargs))
                return REG_READ;
        }
        return REG_UNTOUCHED;
    }
    const char *sp = strchr(line, ' ');
    if (sp == NULL)
        return REG_UNTOUCHED;
    char op[24];
    size_t opLen = (size_t)(sp - line);
    if (opLen >= sizeof(op))
        return REG_UNTOUCHED;
    memcpy(op, line, opLen);
    op[opLen] = 0;

    size_t regLen = strlen(reg);
    bool first = false, later = false;
    const char *p = sp;
    int index = 0;
    while (*p)
    {
        while (*p == ' ' || *p == ',')
            p++;
        size_t len = strcspn(p, ", ");
        if (len == 0)
            break;
        if (len == regLen && strncmp(p, reg, len) == 0)
        {
            if (index == 0)
                first = true;
            else
                later = true;
        }
        index++;
        p += len;
    }
    if (later)
        return REG_READ;
    if (first)
        return writesFirstOperandOnly(op) ? REG_WRITTEN : REG_READ;
    return REG_UNTOUCHED;
}

// regRole() from the decoded line (ir.h): the same answer, which a build
// with IR_VERIFY checks against the text's for every line it asks about.
static RegRole regRole(const IRLine &d, const char *line, const char *reg, bool allVarargs = false)
{
    uint32_t bit = irRegisterBit(reg);
    RegRole role = bit != 0 ? (RegRole)irRole(d, bit, allVarargs) : regRoleText(line, reg, allVarargs);
#ifdef IR_VERIFY
    if (role != regRoleText(line, reg, allVarargs))
    {
        fprintf(stderr, "IR_VERIFY: regRole(\"%s\", %s, %d) %d, the text says %d\n", line, reg, allVarargs, role,
                regRoleText(line, reg, allVarargs));
        abort();
    }
#endif
    return role;
}

static RegRole regRole(const char *line, const char *reg, bool allVarargs)
{
    IRLine d;
    irDecode(line, &d);
    return regRole(d, line, reg, allVarargs);
}

// a8 is the callExt scratch register and a10 carries the return value, so
// neither can hold anything across a call to begin with. f0 (the float
// division helper) and f2 (script functions) carry float return values,
// which a restore placed right after the call would overwrite, and f1/f2
// are float argument registers; expression temporaries start at f15.
static const char *const kCallClobbered[] = {
    "a9", "a11", "a12", "a13", "a14", "a15",
    "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", "f12", "f13", "f14", "f15"};
#define NUM_CALL_CLOBBERED ((int)(sizeof(kCallClobbered) / sizeof(kCallClobbered[0])))

// Registers from kCallClobbered whose value is read again after the call
// at `callPos` before being rewritten, scanning straight down to `end`
// (the end of the function). Following the text order rather than the
// real control flow can only add registers, never miss one that a
// forward path reads.
static int liveAcrossCall(Text *text, int callPos, int end, const char *live[])
{
    // each line read once, for every register still undecided: one is
    // live at its first read, dead at its first write
    uint32_t bits[NUM_CALL_CLOBBERED], open = 0, read = 0;
    for (int r = 0; r < NUM_CALL_CLOBBERED; r++)
    {
        bits[r] = irRegisterBit(kCallClobbered[r]);
        open |= bits[r];
    }
    char line[160];
    for (int j = callPos + 1; j < end && open != 0; j++)
    {
        const char *l = *text->getChildAtPos(j);
        IRLine scratch;
        IRLine d = irDecodeCached(l, scratch);
        // Nothing after an unconditional return is reached by falling
        // through from this call, so a later read is some other
        // path's business (a bounds check's `callExt ...; retw.n`
        // would otherwise have every temporary used after it saved).
        if (d.flags & IR_RETW_N)
            break;
        if (d.kind != IR_CALL && d.kind != IR_INSTR)
            continue;
#ifdef IR_VERIFY
        trimmedLine(l, line, sizeof(line));
#else
        line[0] = 0;
#endif
        for (int r = 0; r < NUM_CALL_CLOBBERED; r++)
        {
            if (!(open & bits[r]))
                continue;
#ifdef IR_VERIFY
            RegRole role = regRole(d, line, kCallClobbered[r]);
#else
            RegRole role = (RegRole)irRole(d, bits[r]); // (what regRole() gives for a register that has a bit)
#endif
            if (role == REG_READ)
                read |= bits[r];
            if (role != REG_UNTOUCHED)
                open &= ~bits[r];
        }
    }
    int n = 0;
    for (int r = 0; r < NUM_CALL_CLOBBERED; r++)
        if (read & bits[r])
            live[n++] = kCallClobbered[r];
    return n;
}

// liveAcrossCall() for every call between start and end at once, in one
// backward sweep instead of a scan to the end of the function per call:
// going up, a register is live from its read to the write above it, nothing
// past a retw.n counts, and at a call the live set is the call's answer.
// out[k] is the k-th call's (bit r: kCallClobbered[r]); returns how many.
static int liveAfterCalls(Text *text, int start, int end, uint32_t **out)
{
    char line[160];
    int calls = 0;
    // (isCallLine() looks at the line's start: past its blanks, no copy of it)
    for (int j = start; j < end; j++)
        if (isCallLine(pastBlanks(*text->getChildAtPos(j))))
            calls++;
    *out = (uint32_t *)malloc(sizeof(uint32_t) * (calls > 0 ? calls : 1));
    if (*out == NULL)
        return -1;
    uint32_t bits[NUM_CALL_CLOBBERED];
    for (int r = 0; r < NUM_CALL_CLOBBERED; r++)
        bits[r] = irRegisterBit(kCallClobbered[r]);
    uint32_t live = 0; // bit r: kCallClobbered[r]
    int k = calls;
    for (int j = end - 1; j >= start; j--)
    {
        const char *l = *text->getChildAtPos(j);
#ifdef IR_VERIFY
        trimmedLine(l, line, sizeof(line));
#endif
        if (isCallLine(pastBlanks(l)))
            (*out)[--k] = live;
        IRLine scratch;
        IRLine d = irDecodeCached(l, scratch);
        if (d.flags & IR_RETW_N)
        {
            live = 0;
            continue;
        }
        if (d.kind != IR_CALL && d.kind != IR_INSTR)
            continue;
#ifndef IR_VERIFY
        line[0] = 0;
#endif
        for (int r = 0; r < NUM_CALL_CLOBBERED; r++)
        {
#ifdef IR_VERIFY
            RegRole role = regRole(d, line, kCallClobbered[r]);
#else
            RegRole role = (RegRole)irRole(d, bits[r]);
#endif
            if (role == REG_READ)
                live |= 1u << r;
            else if (role == REG_WRITTEN)
                live &= ~(1u << r);
        }
    }
    return calls;
}

// liveAfterCalls()'s set as liveAcrossCall() lists it.
static int liveList(uint32_t set, const char *live[])
{
    int n = 0;
    for (int r = 0; r < NUM_CALL_CLOBBERED; r++)
        if (set & (1u << r))
            live[n++] = kCallClobbered[r];
    return n;
}

// Registers from a3..a7 that no line of the function between `start` and
// `end` names. The callee never sees the caller's a0..a7, so one of these
// keeps a value across a call without a frame slot. A register the
// function never names is not an argument it reads (arguments arrive in
// a2..a7) nor a promoted local (see promoteFrameSlots()).
static int unusedWindowRegisters(Text *text, int start, int end, const char *out[])
{
    static const char *const candidates[] = {"a3", "a4", "a5", "a6", "a7"};
    int n = 0;
    char line[160];
    // One reading of the function's lines for the five registers, ended
    // once all five are named (it was one reading for each register, to
    // the function's last line for one that is not named: most of this
    // pass's time in a script of long functions).
    bool used[5] = {false, false, false, false, false};
    int unused = 5;
    for (int j = start; j < end && unused > 0; j++)
    {
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        for (int r = 0; r < 5; r++)
        {
            if (used[r])
                continue;
            for (const char *p = strstr(line, candidates[r]); p != NULL && !used[r]; p = strstr(p + 1, candidates[r]))
            {
                bool startOk = p == line || p[-1] == ' ' || p[-1] == ',';
                bool endOk = !isalnum((unsigned char)p[2]);
                used[r] = startOk && endOk;
            }
            if (used[r])
                unused--;
        }
    }
    for (int r = 0; r < 5; r++)
        if (!used[r])
            out[n++] = candidates[r];
    return n;
}

// `line` with every operand naming `from` renamed to `to` -- all but the
// first one when `skipFirst`.
static char *renameRegister(const char *line, const char *from, const char *to, bool skipFirst = false)
{
    char out[200];
    size_t o = 0, fl = strlen(from), tl = strlen(to);
    const char *sp = strchr(line, ' ');
    const char *firstComma = sp != NULL ? strchr(sp, ',') : NULL;
    const char *from0 = skipFirst ? firstComma : sp;
    for (const char *p = line; *p && o + tl < sizeof(out) - 1;)
    {
        bool operand = from0 != NULL && p > from0 && (p[-1] == ' ' || p[-1] == ',');
        if (operand && strncmp(p, from, fl) == 0 && !isalnum((unsigned char)p[fl]) && p[fl] != '.')
        {
            memcpy(out + o, to, tl);
            o += tl;
            p += fl;
        }
        else
            out[o++] = *p++;
    }
    out[o] = 0;
    return string_format("%s", out);
}

static bool endsStraightLine(const char *line)
{
    return line[0] == 0 || strchr(line, ':') != NULL || line[0] == 'b' || line[0] == 'j' ||
           strncmp(line, "retw", 4) == 0;
}

// Moves the value `reg` holds across the call at `callPos` into `spare`
// for its whole life instead of copying it there and back: from the line
// that last wrote it before the call to its last read after. Only when
// that whole stretch is straight-line code (no label, branch or return
// before the last read) and `reg` is read-only in it, so nothing else can
// see `reg` while it is renamed. False when it does not apply.
static bool renameAcrossCall(Text *text, int callPos, int start, int end, const char *reg, const char *spare)
{
    char line[160];
    // An argument of the call itself is read there without being named
    // (`movi a11,6` for `ix(g2, 6)`, then a11 spilled after the call for
    // the next one): renaming it would leave the call reading a stale a11
    // (fuzz seed 12178 divided by it).
    trimmedLine(*text->getChildAtPos(callPos), line, sizeof(line));
    if (regRole(line, reg, true) == REG_READ)
        return false;
    int def = -1;
    for (int j = callPos - 1; j > start; j--)
    {
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        if (endsStraightLine(line) || isCallLine(line))
            return false;
        RegRole role = regRole(line, reg);
        if (role == REG_WRITTEN)
        {
            def = j;
            break;
        }
        if (role == REG_READ && lineWritesRegister(line, reg))
            return false;
    }
    if (def < 0)
        return false;
    int last = -1;
    for (int j = callPos + 1; j < end; j++)
    {
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        RegRole role = regRole(line, reg);
        if (role == REG_READ)
        {
            if (lineWritesRegister(line, reg))
            {
                last = j; // reads it one last time, then holds something new
                break;
            }
            last = j;
            continue;
        }
        if (role == REG_WRITTEN || strncmp(line, "retw", 4) == 0)
            break;
        if (endsStraightLine(line) || isCallLine(line))
            return false;
    }
    if (last < 0)
        return false;
    // The spare may already be in use there: the save/restore copies of
    // the previous call sit right before this value's first write.
    for (int j = def; j <= last; j++)
    {
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        if (regRole(line, spare) != REG_UNTOUCHED)
            return false;
    }
    for (int j = def; j <= last; j++)
    {
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        // the last line may also write reg: rename only its sources then
        char *renamed = renameRegister(line, reg, spare, j == last && lineWritesRegister(line, reg));
        text->replaceText(j, (const char *)renamed);
        free(renamed);
    }
    return true;
}

// A line of the text decoded as its trimmedLine() is: from the function's
// decoded lines (IRCache) when one is kept, decoded here otherwise. A line
// too long for trimmedLine()'s buffers is decoded as they cut it.
static const IRLine &decodedLine(const char *raw, IRLine &scratch)
{
    if (strlen(pastBlanks(raw)) >= 160)
    {
        char cut[160];
        trimmedLine(raw, cut, sizeof(cut));
        irDecode(cut, &scratch);
        return scratch;
    }
    return irDecodeCached(raw, scratch);
}

// The registers a (decoded) line reads, as regRole(line, reg, true) ==
// REG_READ says for each a0..a15 / f0..f15: a call's argument registers
// (all six of a variadic one), an instruction's operands after the first,
// and the first when the instruction does not only write it.
static uint32_t readBits(const IRLine &d)
{
    if (d.kind == IR_CALL)
        return ((1u << d.callArgsAll) - 1) << 10;
    if (d.kind == IR_INSTR)
        return d.later | ((d.flags & IR_WRITES_FIRST) ? 0 : d.first);
    return 0;
}

// Deletes, between `start` and `end`, register-to-itself copies and pure
// writes (see writesFirstOperandOnly()) to a3..a15 that no line of the
// function reads, a call reading its argument registers (see
// callArgumentCount()). a2 (the return value), a8 (callExt's scratch)
// and the float registers are left alone. Typically left behind once preserveAcrossCalls() has
// renamed a value out of the register it was first loaded into. Returns
// how many lines it removed.
static int removeUnreadWrites(Text *text, int start, int end)
{
    int removed = 0;
    bool changed = true;
    char line[160], reg[16];
    // A hand-written callx8/call4/... reads argument registers this
    // function cannot see; leave such a function as written.
    for (int j = start; j < end; j++)
    {
        const char *l = pastBlanks(*text->getChildAtPos(j));
        if (strncmp(l, "call", 4) == 0 && !isCallLine(l))
            return 0;
    }
    // How many lines of the function read each register (regRole() with
    // every argument register of a variadic call counted): a write is dead
    // when no line reads its register. Counted once and kept up to date as
    // lines go, where each written register used to cost a scan of the
    // whole function.
    int readers[32];
    memset(readers, 0, sizeof(readers));
    for (int k = start; k < end; k++)
    {
        IRLine scratch;
        uint32_t reads = readBits(decodedLine(*text->getChildAtPos(k), scratch));
        for (int r = 0; reads != 0; r++, reads >>= 1)
            if (reads & 1)
                readers[r]++;
    }
    // a3..a15 but a8: the registers a dead write is looked for in
    const uint32_t kCandidates = 0xFEF8;
    while (changed)
    {
        changed = false;
        for (int j = start; j < end; j++)
        {
            const char *raw = *text->getChildAtPos(j);
            char op[16], a[16], b[16];
            bool dead = false;
            // (only a line that starts with "mov" can pass the first test)
            if (strncmp(pastBlanks(raw), "mov", 3) == 0)
            {
                trimmedLine(raw, line, sizeof(line));
                if (sscanf(line, "%15s %15[^,],%15s", op, a, b) == 3 &&
                    (strcmp(op, "mov") == 0 || strcmp(op, "movr") == 0 || strcmp(op, "mov.s") == 0) && strcmp(a, b) == 0)
                    dead = true;
            }
            IRLine scratch;
            const IRLine d = decodedLine(raw, scratch);
            // The test below wants an instruction that only writes its first
            // operand, one of the candidates, and does not read it: seen in
            // the decoded line, most lines are neither copied nor split. (A
            // first operand the decoded line does not know, d.first == 0,
            // gets the whole test.)
            if (!dead && d.kind == IR_INSTR &&
                (d.first == 0 ||
                 ((d.flags & IR_WRITES_FIRST) != 0 && (d.later & d.first) == 0 && (d.first & kCandidates) != 0)))
            {
                trimmedLine(raw, line, sizeof(line));
                if (writtenRegister(line, reg, sizeof(reg)) && reg[0] == 'a' && atoi(reg + 1) >= 3 &&
                    strcmp(reg, "a8") != 0 && lineWritesRegister(line, reg) && regRole(d, line, reg) == REG_WRITTEN)
                {
                    const uint32_t bit = irRegisterBit(reg);
                    if (bit != 0)
                        dead = readers[__builtin_ctz(bit)] == 0;
                    else
                    {
                        // (a register the decoded lines do not know: the text's answer)
                        dead = true;
                        char other[160];
                        for (int k = start; k < end && dead; k++)
                        {
                            trimmedLine(*text->getChildAtPos(k), other, sizeof(other));
                            if (regRole(other, reg, true) == REG_READ)
                                dead = false;
                        }
                    }
                }
            }
            if (dead)
            {
                uint32_t reads = readBits(d);
                for (int r = 0; reads != 0; r++, reads >>= 1)
                    if (reads & 1)
                        readers[r]--;
                text->eraseLine(j);
                end--;
                j--;
                removed++;
                changed = true;
            }
        }
    }
    return removed;
}

// Folds `mov(r) aT,aS` into the instructions that read aT, between
// `start` and `end`: when every read of aT before its next write comes
// later in the same straight-line run (no label, branch, call or return
// first) and aS is not rewritten before the last of them, those reads
// are renamed to aS and the copy is deleted. Promoted locals leave
// these behind (`movr a14,a3; slli a15,a14,7`). Returns how many lines it
// removed.
static int foldCopies(Text *text, int start, int end)
{
    int removed = 0;
    char line[160], op[16], t[16], src[16];
    for (int j = start; j < end; j++)
    {
        // only mov/movr pass the test below (looked at in place: most lines
        // are not copied)
        if (strncmp(pastBlanks(*text->getChildAtPos(j)), "mov", 3) != 0)
            continue;
        trimmedLine(*text->getChildAtPos(j), line, sizeof(line));
        if (sscanf(line, "%15s %15[^,],%15s", op, t, src) != 3 ||
            (strcmp(op, "mov") != 0 && strcmp(op, "movr") != 0) || t[0] != 'a' || src[0] != 'a' ||
            strcmp(t, src) == 0 || strcmp(t, "a1") == 0 || strcmp(src, "a1") == 0)
            continue;
        int reads[32], nReads = 0;
        bool srcChanged = false, ok = false;
        int k;
        // With the two registers known to the decoded lines (always, but for
        // a name like a16), the lines after are looked at decoded, and one
        // is copied only where its text is needed: where it reads the copy,
        // or names the source first.
        const uint32_t tBit = irRegisterBit(t), srcBit = irRegisterBit(src);
        const bool byBits = tBit != 0 && srcBit != 0;
        for (k = j + 1; k < end; k++)
        {
            const char *raw = *text->getChildAtPos(k);
            IRLine scratch;
            IRLine decoded;
            bool copied = false; // `line` holds this line
            if (byBits)
            {
                const char *l = pastBlanks(raw);
                decoded = decodedLine(raw, scratch);
                // endsStraightLine(): nothing, a label, a branch, a jump, a return
                if (decoded.kind == IR_EMPTY || decoded.kind == IR_LABEL || l[0] == 'b' || l[0] == 'j' ||
                    strncmp(l, "retw", 4) == 0 || isCallLine(l))
                    break;
            }
            else
            {
                trimmedLine(raw, line, sizeof(line));
                copied = true;
                if (endsStraightLine(line) || isCallLine(line))
                    break;
                irDecode(line, &decoded);
            }
            RegRole role = byBits ? (RegRole)irRole(decoded, tBit, true) : regRole(decoded, line, t, true);
            if (role == REG_READ)
            {
                if (srcChanged || nReads == 32)
                    break;
                if (!copied)
                {
                    trimmedLine(raw, line, sizeof(line));
                    copied = true;
                }
                // As a first operand it is only safely a read for a store;
                // anything else may write it (renaming would move the
                // write to aS).
                char lop[16], first[16];
                if (sscanf(line, "%15s %15[^,]", lop, first) == 2 && strcmp(first, t) == 0 &&
                    strcmp(lop, "s8i") != 0 && strcmp(lop, "s16i") != 0 && strcmp(lop, "s32i") != 0)
                    break;
                reads[nReads++] = k;
                if (lineWritesRegister(line, t))
                {
                    ok = true; // read one last time, then rewritten
                    break;
                }
            }
            else if (role == REG_WRITTEN)
            {
                ok = true;
                break;
            }
            // (both tests want the source as the line's first operand)
            if (byBits && (decoded.first & srcBit) == 0)
                continue;
            if (!copied)
                trimmedLine(raw, line, sizeof(line));
            if (regRole(decoded, line, src, true) == REG_WRITTEN || lineWritesRegister(line, src))
                srcChanged = true;
        }
        if (!ok)
            continue;
        for (int r = 0; r < nReads; r++)
        {
            trimmedLine(*text->getChildAtPos(reads[r]), line, sizeof(line));
            char *renamed = renameRegister(line, t, src, lineWritesRegister(line, t));
            text->replaceText(reads[r], (const char *)renamed);
            free(renamed);
        }
        text->eraseLine(j);
        end--;
        j--;
        removed++;
    }
    return removed;
}

void preserveAcrossCalls(Text *text)
{
    char line[160];
    // One function at a time, the rest of the program parked at the end of
    // the line array's storage (vect::park(), as allocateLoopRegisters()
    // does): the saves and restores put round a call, and the lines taken
    // out, then move the lines of that function only. Each one used to move
    // every line of the program after it.
    vect<char *> &lines = text->_texts;
    lines.park(0);
    text->version++; // see Text::version
    while (lines.parked() > 0)
    {
        compileProgressStep(text->size(), text->size() + (int)lines.parked());
        trimmedLine(lines.parkedFront(), line, sizeof(line));
        lines.unpark(1);
        if (strncmp(line, "entry a1,", 9) != 0)
            continue;
        int entryPos = text->size() - 1;
        int frame = atoi(line + 9);
        // the function's lines: up to the next function's label
        while (lines.parked() > 0)
        {
            trimmedLine(lines.parkedFront(), line, sizeof(line));
            if (isFunctionLabel(line))
                break;
            lines.unpark(1);
        }
        text->version++;
        int end = text->size();

        // The save slots start where the frame's reserved top
        // _FRAME_RESERVED bytes currently are, and the frame grows by as
        // much as they take, so that reserved area moves up intact: the
        // window overflow handler stores the caller's a0..a3 in the top
        // 16 and this frame's own a4..a7 in the 16 below (see
        // _visitdefFunctionNode()). lsi/ssi/l32i/s32i can only reach
        // offset 1020.
        // The first live values of each call go to unused window
        // registers, the rest to frame slots.
        IRCache decoded; // this function's lines, decoded once
        const char *spare[5];
        int nSpare = unusedWindowRegisters(text, entryPos + 1, end, spare);
        const char *live[NUM_CALL_CLOBBERED];
        int maxSlots = 0;
        uint32_t *liveSets = NULL;
        int nCalls = liveAfterCalls(text, entryPos + 1, end, &liveSets);
        for (int k = 0; k < nCalls; k++)
        {
            int n = __builtin_popcount(liveSets[k]) - nSpare;
            if (n > maxSlots && frame - _FRAME_RESERVED + 4 * (n - 1) <= 1020)
                maxSlots = n;
        }
        free(liveSets);
        // spill/fill (temporaries saved around a call whose argument
        // registers overlap them) and push/pop (call arguments parked
        // while the others are evaluated) from the code generator nest
        // like the calls do: one stack of slots, after the ones above.
        // spill/push store a register into the next slot; fill/pop load
        // the most recent one -- fill into the register it came from, pop
        // into whichever register it names.
        int spillDepth = 0, maxSpill = 0;
        for (int c = entryPos + 1; c < end; c++)
        {
            trimmedLine(*text->getChildAtPos(c), line, sizeof(line));
            if ((strncmp(line, "spill ", 6) == 0 || strncmp(line, "push ", 5) == 0) && ++spillDepth > maxSpill)
                maxSpill = spillDepth;
            else if (strncmp(line, "fill ", 5) == 0 || strncmp(line, "pop ", 4) == 0)
                spillDepth--;
        }
        int growth = (((maxSlots + maxSpill) * 4 + 7) / 8) * 8;

        // Anything this function addresses at or above its old frame
        // size lives in the caller's frame (arguments past the sixth,
        // see _visitdefInputArgumentsNode()'s `stek`) and is now
        // `growth` bytes further away.
        for (int c = entryPos + 1; c < end; c++)
        {
            trimmedLine(*text->getChildAtPos(c), line, sizeof(line));
            char *base = strstr(line, ",a1,");
            if (base == NULL)
                continue;
            char *num = base + 4;
            char *endNum = NULL;
            long off = strtol(num, &endNum, 10);
            if (endNum == num || *endNum != 0 || off < frame)
                continue;
            *num = 0;
            char *moved = string_format("%s%d", line, (int)off + growth);
            text->replaceText(c, (const char *)moved);
            free(moved);
        }
        if (growth > 0)
        {
            char *newEntry = string_format("entry a1,%d", frame + growth);
            text->replaceText(entryPos, (const char *)newEntry);
            free(newEntry);
        }

        spillDepth = 0;
        for (int c = entryPos + 1; c < end; c++)
        {
            trimmedLine(*text->getChildAtPos(c), line, sizeof(line));
            int store = strncmp(line, "spill ", 6) == 0 ? 6 : strncmp(line, "push ", 5) == 0 ? 5 : 0;
            int load = strncmp(line, "fill ", 5) == 0 ? 5 : strncmp(line, "pop ", 4) == 0 ? 4 : 0;
            bool isSpill = store != 0;
            if (!store && !load)
                continue;
            if (load)
                spillDepth--;
            int off = frame - _FRAME_RESERVED + 4 * (maxSlots + spillDepth);
            char *converted = string_format(isSpill ? "s32i %s,a1,%d" : "l32i %s,a1,%d",
                                            line + (isSpill ? store : load), off);
            text->replaceText(c, (const char *)converted);
            free(converted);
            if (isSpill)
                spillDepth++;
        }

        // Each call's live registers, from one sweep: the saves inserted
        // below sit before the next call, and a rename (renameAcrossCall())
        // never reaches past it, so what follows a call stays as swept.
        nCalls = liveAfterCalls(text, entryPos + 1, end, &liveSets);
        int callNo = 0;
        for (int c = entryPos + 1; c < end; c++)
        {
            trimmedLine(*text->getChildAtPos(c), line, sizeof(line));
            if (!isCallLine(line))
                continue;
            int n = callNo < nCalls ? liveList(liveSets[callNo], live) : liveAcrossCall(text, c, end, live);
            callNo++;
#ifdef IR_VERIFY
            {
                const char *check[NUM_CALL_CLOBBERED];
                int m = liveAcrossCall(text, c, end, check);
                assert(m == n);
                for (int q = 0; q < n; q++)
                    assert(strcmp(check[q], live[q]) == 0);
            }
#endif
            if (n == 0 || n > maxSlots + nSpare)
                continue;
            // Integer values that fit in a spare register for their whole
            // life are renamed into it; the rest are saved and restored.
            int used = 0;
            for (int k = 0; k < n && used < nSpare;)
            {
                if (live[k][0] == 'a' && renameAcrossCall(text, c, entryPos, end, live[k], spare[used]))
                {
                    used++;
                    live[k] = live[--n];
                    continue;
                }
                k++;
            }
            if (n == 0)
                continue;
            int freeSpare = nSpare - used;
            for (int k = 0; k < n; k++)
            {
                bool isFloat = live[k][0] == 'f';
                if (k < freeSpare)
                    text->addAfter(c, isFloat ? string_format("wfr %s,%s", live[k], spare[used + k])
                                              : string_format("mov %s,%s", live[k], spare[used + k]));
                else
                    text->addAfter(c, string_format(isFloat ? "lsi %s,a1,%d" : "l32i %s,a1,%d", live[k],
                                                    frame - _FRAME_RESERVED + 4 * (k - freeSpare)));
            }
            for (int k = 0; k < n; k++)
            {
                bool isFloat = live[k][0] == 'f';
                if (k < freeSpare)
                    text->addAfter(c - 1, isFloat ? string_format("rfr %s,%s", spare[used + k], live[k])
                                                  : string_format("mov %s,%s", spare[used + k], live[k]));
                else
                    text->addAfter(c - 1, string_format(isFloat ? "ssi %s,a1,%d" : "s32i %s,a1,%d", live[k],
                                                        frame - _FRAME_RESERVED + 4 * (k - freeSpare)));
            }
            // the call is now at c + n, its restores at c + n + 1 .. c + 2n
            c += 2 * n;
            end += 2 * n;
        }
        free(liveSets);
        end -= removeUnreadWrites(text, entryPos + 1, end);
        end -= foldCopies(text, entryPos + 1, end);
    }
}

// ---------------------------------------------------------------------
// promoteFrameSlots() -- see optimize.h.
// ---------------------------------------------------------------------

#define PROMOTE_MAX_SLOTS 64

// Splits "op a,b,c" into op and up to 4 operands (in place in `buf`).
static int splitInstruction(char *buf, char **op, char **ops)
{
    *op = buf;
    char *sp = strchr(buf, ' ');
    if (sp == NULL)
        return 0;
    *sp = 0;
    int n = 0;
    char *p = sp + 1;
    while (n < 4 && p != NULL && *p)
    {
        ops[n++] = p;
        char *c = strchr(p, ',');
        if (c == NULL)
            break;
        *c = 0;
        p = c + 1;
    }
    return n;
}

static bool isLabelLine(const char *line)
{
    size_t len = strlen(line);
    return len > 1 && line[len - 1] == ':' && strncmp(line, "@_", 2) != 0;
}

// Whether `line` names register `reg` as one of its operands.
static bool mentionsRegister(const char *line, const char *reg)
{
    size_t n = strlen(reg);
    for (const char *p = line; (p = strstr(p, reg)) != NULL; p += n)
    {
        bool startOk = p == line || p[-1] == ' ' || p[-1] == ',';
        bool endOk = p[n] == 0 || p[n] == ',' || p[n] == ' ';
        if (startOk && endOk)
            return true;
    }
    return false;
}

static bool isBlockBoundary(const char *line)
{
    return strchr(line, ':') != NULL || line[0] == 'b' || strncmp(line, "j ", 2) == 0 ||
           strncmp(line, "call", 4) == 0 || strncmp(line, "ret", 3) == 0;
}

static bool isPromotedFloat(const char *reg, const char **promoted, int n)
{
    for (int k = 0; k < n; k++)
        if (strcmp(reg, promoted[k]) == 0)
            return true;
    return false;
}

// Rebuilds "op o0,o1,..." into `out`.
static void joinInstruction(char *out, size_t size, const char *op, char **ops, int n)
{
    snprintf(out, size, "%s", op);
    for (int k = 0; k < n; k++)
    {
        size_t l = strlen(out);
        snprintf(out + l, size - l, "%s%s", k == 0 ? " " : ",", ops[k]);
    }
}

// The copies promotion leaves around the float registers it hands out:
// `mov.s fT,fN` (a load) has its later reads of fT read fN instead, up to
// the first label, branch or call, and goes once fT is overwritten;
// `op fT,...` followed by `mov.s fN,fT` (a store) writes fN directly when
// fT is overwritten before being read again.
static void foldFloatCopies(Text *text, int start, int end, const char **promoted, int npf)
{
    char line[160], buf[160], other[160], out[160];
    char *op, *ops[4], *op2, *ops2[4];
    for (int i = start; i < end; i++)
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        strcpy(buf, line);
        if (splitInstruction(buf, &op, ops) != 2 || strcmp(op, "mov.s") != 0 ||
            isPromotedFloat(ops[0], promoted, npf) || !isPromotedFloat(ops[1], promoted, npf))
            continue;
        const char *ft = ops[0], *fn = ops[1];
        bool dead = false;
        for (int j = i + 1; j < end; j++)
        {
            trimmedLine(*text->getChildAtPos(j), other, sizeof(other));
            if (other[0] == 0)
                continue;
            if (isBlockBoundary(other) || lineWritesRegister(other, fn))
                break;
            RegRole role = regRole(other, ft);
            if (role == REG_UNTOUCHED)
                continue;
            char tmp[160];
            strcpy(tmp, other);
            int n = splitInstruction(tmp, &op2, ops2);
            bool writesFirst = writesFirstOperandOnly(op2);
            if (n > 0 && strcmp(ops2[0], ft) == 0 && !writesFirst)
                break; // reads and writes fT (madd.s...): leave it
            for (int k = writesFirst ? 1 : 0; k < n; k++)
                if (strcmp(ops2[k], ft) == 0)
                    ops2[k] = (char *)fn;
            joinInstruction(out, sizeof(out), op2, ops2, n);
            text->replaceText(j, string_format("%s", out));
            if (n > 0 && strcmp(ops2[0], ft) == 0 && writesFirst)
            {
                dead = true;
                break;
            }
        }
        if (dead)
            text->replaceText(i, " ");
    }

    for (int i = start + 1; i < end; i++)
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        strcpy(buf, line);
        if (splitInstruction(buf, &op, ops) != 2 || strcmp(op, "mov.s") != 0 ||
            !isPromotedFloat(ops[0], promoted, npf) || isPromotedFloat(ops[1], promoted, npf))
            continue;
        const char *fn = ops[0], *ft = ops[1];
        int p = i - 1;
        while (p >= start)
        {
            trimmedLine(*text->getChildAtPos(p), other, sizeof(other));
            if (other[0] != 0)
                break;
            p--;
        }
        if (p < start || isBlockBoundary(other))
            continue;
        int n = splitInstruction(other, &op2, ops2);
        if (n < 2 || strcmp(ops2[0], ft) != 0 || !writesFirstOperandOnly(op2) || strchr(op2, '.') == NULL)
            continue;
        bool dead = false;
        for (int j = i + 1; j < end; j++)
        {
            char next[160];
            trimmedLine(*text->getChildAtPos(j), next, sizeof(next));
            if (next[0] == 0)
                continue;
            if (isBlockBoundary(next))
                break;
            RegRole role = regRole(next, ft);
            if (role == REG_READ)
                break;
            if (role == REG_WRITTEN)
            {
                dead = true;
                break;
            }
        }
        if (!dead)
            continue;
        ops2[0] = (char *)fn;
        joinInstruction(out, sizeof(out), op2, ops2, n);
        text->replaceText(p, string_format("%s", out));
        text->replaceText(i, " ");
    }
}

// Returns how many lines it inserted (the float saves around calls).
static int promoteFunction(Text *text, int start, int end)
{
    char line[160], buf[160];
    char *op, *ops[4];
    int offsets[PROMOTE_MAX_SLOTS];
    int weights[PROMOTE_MAX_SLOTS];
    bool bad[PROMOTE_MAX_SLOTS];
    bool floatOnly[PROMOTE_MAX_SLOTS];
    int nslots = 0;
    int frame = 1 << 30;
    int badLo[PROMOTE_MAX_SLOTS], badHi[PROMOTE_MAX_SLOTS];
    int nbad = 0;

    // Loop weight of each line: x8 per enclosing backward jump.
    int len = end - start;
    int *weight = (int *)malloc(sizeof(int) * (len > 0 ? len : 1));
    if (weight == NULL)
        return 0;
    for (int i = 0; i < len; i++)
        weight[i] = 1;
    // (the labels met so far, in order: a branch looks for its target among
    // them, not among every line before it)
    int *labels = (int *)malloc(sizeof(int) * (len > 0 ? len : 1));
    int nlabels = 0;
    if (labels == NULL)
    {
        free(weight);
        return 0;
    }
    for (int i = start; i < end; i++)
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        if (isLabelLine(line))
        {
            labels[nlabels++] = i;
            // a label of an __ASM__ function can start with b too ("burst_loop:"),
            // and has no target: it crashed here (strchr() gave NULL)
            continue;
        }
        if (!(line[0] == 'b' || strncmp(line, "j ", 2) == 0))
            continue;
        const char *target = strrchr(line, ',');
        if (target == NULL)
            target = strchr(line, ' ');
        if (target == NULL)
            continue;
        target++;
        const size_t tl = strlen(target);
        for (int n = 0; n < nlabels; n++)
        {
            const int k = labels[n];
            trimmedLine(*text->getChildAtPos(k), buf, sizeof(buf));
            if (strncmp(buf, target, tl) == 0 && buf[tl] == ':')
            {
                for (int m = k; m <= i; m++)
                    if (weight[m - start] < (1 << 20))
                        weight[m - start] *= 8;
                break;
            }
        }
    }
    free(labels);

    for (int i = start; i < end; i++)
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        if (line[0] == 0 || !mentionsRegister(line, "a1"))
            continue;
        strcpy(buf, line);
        int n = splitInstruction(buf, &op, ops);
        if (strcmp(op, "entry") == 0)
        {
            frame = atoi(ops[1]);
            continue;
        }
        bool word = strcmp(op, "l32i") == 0 || strcmp(op, "s32i") == 0 || strcmp(op, "lsi") == 0 || strcmp(op, "ssi") == 0;
        bool narrow = strcmp(op, "l8ui") == 0 || strcmp(op, "s8i") == 0 || strcmp(op, "l16ui") == 0 ||
                      strcmp(op, "l16si") == 0 || strcmp(op, "s16i") == 0 || strcmp(op, "l8si") == 0;
        if (n != 3 || strcmp(ops[1], "a1") != 0 || strcmp(ops[0], "a1") == 0 || (!word && !narrow))
        {
            // the frame's address is used some other way: leave it alone
            free(weight);
            return 0;
        }
        int off = atoi(ops[2]);
        if (narrow)
        {
            if (nbad < PROMOTE_MAX_SLOTS)
            {
                badLo[nbad] = off;
                badHi[nbad++] = off + (op[1] == '8' || op[2] == '8' ? 1 : 2);
            }
            else
            {
                free(weight);
                return 0;
            }
            continue;
        }
        int s = 0;
        while (s < nslots && offsets[s] != off)
            s++;
        if (s == nslots)
        {
            if (nslots == PROMOTE_MAX_SLOTS)
            {
                free(weight);
                return 0;
            }
            offsets[s] = off;
            weights[s] = 0;
            // below _START_2: the arguments past the sixth of a call this
            // function makes, read there by the called function
            // from the frame's size up: this function's own arguments past
            // the sixth, in its caller's frame
            bad[s] = off < _START_2 || off >= frame;
            floatOnly[s] = true;
            nslots++;
        }
        weights[s] += weight[i - start];
        if (op[0] != 'l' || op[1] != 's') // not lsi
            floatOnly[s] = floatOnly[s] && strcmp(op, "ssi") == 0;
    }
    // What one float register costs at calls: a save and a restore each.
    int callWeight = 0;
    for (int i = start; i < end; i++)
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        if (strncmp(line, "call", 4) == 0)
            callWeight += weight[i - start];
    }
    free(weight);

    // Slots overlapping each other or a narrow access stay in memory.
    for (int s = 0; s < nslots; s++)
    {
        for (int t = 0; t < nslots; t++)
            if (t != s && offsets[t] > offsets[s] - 4 && offsets[t] < offsets[s] + 4)
                bad[s] = true;
        for (int b = 0; b < nbad; b++)
            if (badLo[b] < offsets[s] + 4 && badHi[b] > offsets[s])
                bad[s] = true;
    }

    // Float-only slots first: float registers the function never names
    // (f0..f2 carry ___div's arguments and result). Calls clobber them, so
    // each is stored back to its slot before every call and reloaded after:
    // only worth it for a slot used more than that costs.
    const char *promotedF[10];
    int promotedOff[10];
    int npf = 0;
    for (int r = 3; r <= 12; r++)
    {
        char reg[4];
        snprintf(reg, sizeof(reg), "f%d", r);
        bool used = false;
        for (int i = start; i < end && !used; i++)
        {
            trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
            used = mentionsRegister(line, reg);
        }
        if (used)
            continue;
        int best = -1;
        for (int t = 0; t < nslots; t++)
            if (!bad[t] && floatOnly[t] && weights[t] > 2 * callWeight && (best < 0 || weights[t] > weights[best]))
                best = t;
        if (best < 0)
            break;
        promotedF[npf] = r == 3 ? "f3" : r == 4 ? "f4" : r == 5 ? "f5" : r == 6 ? "f6" : r == 7 ? "f7" : r == 8 ? "f8" : r == 9 ? "f9" : r == 10 ? "f10" : r == 11 ? "f11" : "f12";
        promotedOff[npf++] = offsets[best];
        for (int i = start; i < end; i++)
        {
            trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
            if (!mentionsRegister(line, "a1"))
                continue;
            strcpy(buf, line);
            int n = splitInstruction(buf, &op, ops);
            if (n != 3 || strcmp(ops[1], "a1") != 0 || atoi(ops[2]) != offsets[best])
                continue;
            if (strcmp(op, "lsi") == 0)
                text->replaceText(i, string_format("mov.s %s,%s", ops[0], reg));
            else
                text->replaceText(i, string_format("mov.s %s,%s", reg, ops[0]));
        }
        weights[best] = 0;
    }

    // a4..a7 survive call8/callExt (the callee's window starts at a8);
    // only those the function never names are free.
    const char *candidates[] = {"a4", "a5", "a6", "a7"};
    const char *freeRegs[4];
    int nfree = 0;
    for (int r = 0; r < 4; r++)
    {
        bool used = false;
        for (int i = start; i < end && !used; i++)
        {
            trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
            used = mentionsRegister(line, candidates[r]);
        }
        if (!used)
            freeRegs[nfree++] = candidates[r];
    }

    for (int k = 0; k < nfree; k++)
    {
        int best = -1;
        for (int t = 0; t < nslots; t++)
            if (!bad[t] && weights[t] > 0 && (best < 0 || weights[t] > weights[best]))
                best = t;
        if (best < 0)
            break;
        const char *reg = freeRegs[k];
        for (int i = start; i < end; i++)
        {
            trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
            if (!mentionsRegister(line, "a1"))
                continue;
            strcpy(buf, line);
            int n = splitInstruction(buf, &op, ops);
            if (n != 3 || strcmp(ops[1], "a1") != 0 || atoi(ops[2]) != offsets[best])
                continue;
            if (strcmp(op, "l32i") == 0)
                text->replaceText(i, string_format("movr %s,%s", ops[0], reg));
            else if (strcmp(op, "s32i") == 0)
                text->replaceText(i, string_format("mov %s,%s", reg, ops[0]));
            else if (strcmp(op, "lsi") == 0)
                text->replaceText(i, string_format("wfr %s,%s", ops[0], reg));
            else if (strcmp(op, "ssi") == 0)
                text->replaceText(i, string_format("rfr %s,%s", reg, ops[0]));
        }
        weights[best] = 0;
    }

    int inserted = 0;
    if (npf == 0)
        return 0;
    foldFloatCopies(text, start, end, promotedF, npf);
    for (int i = end - 1; i >= start; i--)
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        if (strncmp(line, "call", 4) != 0)
            continue;
        for (int k = 0; k < npf; k++)
            text->addAfter(i, string_format("lsi %s,a1,%d", promotedF[k], promotedOff[k]));
        for (int k = 0; k < npf; k++)
            text->addAfter(i - 1, string_format("ssi %s,a1,%d", promotedF[k], promotedOff[k]));
        inserted += 2 * npf;
    }
    return inserted;
}

bool promoteFrameSlotsEnabled = true;

void promoteFrameSlots(Text *text)
{
    if (!promoteFrameSlotsEnabled)
        return;
    char line[160];
    int i = 0;
    while (i < text->size())
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        if (!isFunctionLabel(line))
        {
            i++;
            continue;
        }
        int end = i + 1;
        while (end < text->size())
        {
            trimmedLine(*text->getChildAtPos(end), line, sizeof(line));
            if (isFunctionLabel(line))
                break;
            end++;
        }
        i = end + promoteFunction(text, i + 1, end);
    }
}

// ---------------------------------------------------------------------
// allocateLoopRegisters() -- see optimize.h.
// ---------------------------------------------------------------------

#define LOOP_MAX_CANDIDATES 96

// Control flow and register liveness of one function, line by line (bit
// r of a mask is ar, bit 16 + r is fr).
struct LineFlow
{
    const char **line; // the text's own lines, leading blanks skipped
    int *target;       // line a branch or jump goes to, -1 if none
    bool *falls;       // whether control reaches the next line
    uint32_t *use, *def, *liveIn, *liveOut;
    int n;
};

// A flow's arrays are one block (at `line`): a function's flow is built
// thousands of times in a compile, and each array of its own was four
// allocations where one does.
static bool allocFlow(LineFlow *f, int n)
{
    const size_t m = (size_t)(n > 0 ? n : 1);
    const size_t bytes = m * (sizeof(char *) + sizeof(int) + 4 * sizeof(uint32_t) + sizeof(bool));
    char *block = (char *)malloc(bytes);
    f->n = n;
    if (block == NULL)
    {
        f->line = NULL;
        f->target = NULL;
        f->falls = NULL;
        f->use = NULL;
        return false;
    }
    f->line = (const char **)block;
    f->use = (uint32_t *)(block + m * sizeof(char *));
    f->def = f->use + n;
    f->liveIn = f->def + n;
    f->liveOut = f->liveIn + n;
    f->target = (int *)(f->use + 4 * m);
    f->falls = (bool *)(f->target + m);
    return true;
}

static void freeFlow(LineFlow *f)
{
    free(f->line);
    f->line = NULL;
    f->target = NULL;
    f->falls = NULL;
    f->use = NULL;
}

// The registers `line` reads and writes (a0..a15, then f0..f15). A call
// reads its argument registers (all six for a variadic one, f1/f2 for
// ___div) and is not counted as writing anything; retw reads a2 and the
// float return registers f0/f2. An instruction not known to write its
// first operand only (see writesFirstOperandOnly()) is taken to read it.
static void registerUseDefText(const char *line, uint32_t *use, uint32_t *def)
{
    *use = 0;
    *def = 0;
    if (line[0] == 0 || strchr(line, ':') != NULL)
        return;
    if (isCallLine(line))
    {
        int n = callArgumentCount(line, true);
        for (int k = 0; k < n; k++)
            *use |= (uint32_t)(1u << (10 + k));
        *use |= (1u << 17) | (1u << 18);
        return;
    }
    if (strncmp(line, "retw", 4) == 0)
    {
        *use = (1u << 2) | (1u << 16) | (1u << 18);
        return;
    }
    const char *sp = strchr(line, ' ');
    if (sp == NULL)
        return;
    char op[24];
    size_t opLen = (size_t)(sp - line);
    if (opLen >= sizeof(op))
        return;
    memcpy(op, line, opLen);
    op[opLen] = 0;
    bool writes = writesFirstOperandOnly(op);
    int index = 0;
    for (const char *p = sp; *p;)
    {
        while (*p == ' ' || *p == ',')
            p++;
        size_t len = strcspn(p, ", ");
        if (len == 0)
            break;
        if ((p[0] == 'a' || p[0] == 'f') && (len == 2 || len == 3) && isdigit((unsigned char)p[1]) &&
            (len == 2 || isdigit((unsigned char)p[2])))
        {
            int r = atoi(p + 1);
            if (r < 16)
            {
                uint32_t bit = 1u << (p[0] == 'f' ? 16 + r : r);
                if (index == 0 && writes)
                    *def |= bit;
                else
                    *use |= bit;
            }
        }
        index++;
        p += len;
    }
}

static void registerUseDef(const IRLine &d, const char *line, uint32_t *use, uint32_t *def)
{
    *use = d.use;
    *def = d.def;
#ifdef IR_VERIFY
    uint32_t u, w;
    registerUseDefText(line, &u, &w);
    if (u != *use || w != *def)
    {
        fprintf(stderr, "IR_VERIFY: registerUseDef(\"%s\") %x/%x, the text says %x/%x\n", line, *use, *def, u, w);
        abort();
    }
#endif
}

static void registerUseDef(const char *line, uint32_t *use, uint32_t *def)
{
    IRLine d;
    irDecode(line, &d);
    registerUseDef(d, line, use, def);
}

static const char *branchTarget(const char *line)
{
    if (strncmp(line, "j ", 2) == 0)
        return line + 2;
    if (line[0] != 'b')
        return NULL;
    const char *c = strrchr(line, ',');
    return c != NULL ? c + 1 : NULL;
}

// Fills `f` for the lines start..end-1. False (nothing allocated) when a
// branch leaves the function or the function jumps or calls through a
// register: its control flow is then not all in view.
static bool buildFlowFresh(Text *text, int start, int end, LineFlow *f)
{
    int n = end - start;
    if (!allocFlow(f, n))
        return false;
    for (int i = 0; i < n; i++)
    {
        const char *raw = *text->getChildAtPos(start + i);
        const char *l = raw != NULL ? raw : "";
        while (*l == ' ')
            l++;
        f->line[i] = l;
        IRLine scratch;
        const IRLine &d = irDecodeCached(raw, scratch); // keyed by the line's own address
        registerUseDef(d, l, &f->use[i], &f->def[i]);
        f->liveIn[i] = f->liveOut[i] = 0;
        f->falls[i] = strncmp(l, "j ", 2) != 0 && strncmp(l, "retw", 4) != 0;
        f->target[i] = -1;
        if (strncmp(l, "jx", 2) == 0 || (strncmp(l, "call", 4) == 0 && !isCallLine(l)))
        {
            freeFlow(f);
            return false;
        }
    }
    // the first line of each label name: looked up in a list while they
    // are few (most functions: no index to build and free each time), in
    // an index of names beyond
    const int fewLabels = 24;
    int few[fewLabels], nfew = 0;
    size_t fewLen[fewLabels];
    bool indexed = false;
    NameIndex labels(true); // (the names are in the function's lines, which stay)
    for (int k = 0; k < n; k++)
    {
        const char *colon = strchr(f->line[k], ':');
        if (colon == NULL)
            continue;
        if (!indexed && nfew < fewLabels)
        {
            few[nfew] = k;
            fewLen[nfew++] = (size_t)(colon - f->line[k]);
            continue;
        }
        if (!indexed)
        {
            // too many for the list: all of them into the index, in order
            indexed = true;
            for (int q = 0; q < nfew; q++)
                labels.put(f->line[few[q]], fewLen[q], few[q], true);
        }
        labels.put(f->line[k], (size_t)(colon - f->line[k]), k, true);
    }
    for (int i = 0; i < n; i++)
    {
        const char *name = branchTarget(f->line[i]);
        if (name == NULL)
            continue;
        size_t len = strcspn(name, " ");
        if (memchr(name, ':', len) == NULL)
        {
            if (indexed)
                f->target[i] = labels.get(name, len);
            else
                for (int q = 0; q < nfew; q++)
                    if (fewLen[q] == len && memcmp(f->line[few[q]], name, len) == 0)
                    {
                        f->target[i] = few[q];
                        break;
                    }
        }
        else
            for (int k = 0; k < n && f->target[i] < 0; k++)
                if (strncmp(f->line[k], name, len) == 0 && f->line[k][len] == ':')
                    f->target[i] = k;
        if (f->target[i] < 0)
        {
            freeFlow(f);
            return false;
        }
    }
    bool changed = true;
    while (changed)
    {
        changed = false;
        for (int i = n - 1; i >= 0; i--)
        {
            uint32_t out = 0;
            if (f->falls[i] && i + 1 < n)
                out |= f->liveIn[i + 1];
            if (f->target[i] >= 0)
                out |= f->liveIn[f->target[i]];
            uint32_t in = (uint32_t)(f->use[i] | (out & ~f->def[i]));
            if (in != f->liveIn[i] || out != f->liveOut[i])
            {
                f->liveIn[i] = in;
                f->liveOut[i] = out;
                changed = true;
            }
        }
    }
    return true;
}

// The last flow built, kept while its lines are unchanged: the passes ask
// for a function's flow again and again (GT 32: 3673 times for its 15343
// lines), most often of lines nothing changed since -- a tidy round that
// found nothing, then the hoisting's first look. Text::version says whether
// they changed. Each caller gets its own copy: some mark lines in theirs.
static struct
{
    Text *text = NULL;
    uint32_t version = 0;
    int start = 0, end = 0;
    bool ok = false;
    LineFlow f = {NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0};
} flowCache;

static bool copyFlow(const LineFlow *from, LineFlow *to)
{
    int n = from->n;
    if (!allocFlow(to, n))
        return false;
    memcpy(to->line, from->line, sizeof(char *) * n);
    memcpy(to->target, from->target, sizeof(int) * n);
    memcpy(to->falls, from->falls, sizeof(bool) * n);
    memcpy(to->use, from->use, sizeof(uint32_t) * 4 * n);
    return true;
}

void releaseFlowCache()
{
    if (flowCache.ok)
        freeFlow(&flowCache.f);
    flowCache.text = NULL;
    flowCache.ok = false;
}

static bool buildFlow(Text *text, int start, int end, LineFlow *f)
{
    if (flowCache.text == text && flowCache.version == text->version && flowCache.start == start &&
        flowCache.end == end)
    {
        if (!flowCache.ok)
            return false;
#ifdef IR_VERIFY
        LineFlow g;
        bool fresh = buildFlowFresh(text, start, end, &g);
        bool same = fresh && g.n == flowCache.f.n;
        for (int i = 0; same && i < g.n; i++)
            same = g.line[i] == flowCache.f.line[i] && g.target[i] == flowCache.f.target[i] &&
                   g.falls[i] == flowCache.f.falls[i] && g.use[i] == flowCache.f.use[i] &&
                   g.def[i] == flowCache.f.def[i] && g.liveIn[i] == flowCache.f.liveIn[i] &&
                   g.liveOut[i] == flowCache.f.liveOut[i];
        if (fresh)
            freeFlow(&g);
        if (!same)
        {
            fprintf(stderr, "IR_VERIFY: a kept flow differs from a fresh one\n");
            abort();
        }
#endif
        return copyFlow(&flowCache.f, f);
    }
    releaseFlowCache();
    bool ok = buildFlowFresh(text, start, end, f);
    flowCache.text = text;
    flowCache.version = text->version;
    flowCache.start = start;
    flowCache.end = end;
    flowCache.ok = ok && copyFlow(f, &flowCache.f);
    if (ok && !flowCache.ok)
        flowCache.text = NULL; // no copy kept: built again next time
    return ok;
}

// Whether `reg` (a3..a15) can hold a value of ours over lines lo..hi:
// no line there names it or needs what it holds, and a call there (which
// clobbers a8..a15) rules out a8 and up.
static bool registerFreeOver(LineFlow *f, int reg, int lo, int hi, bool hasCall)
{
    if (hasCall && reg >= 8)
        return false;
    uint32_t bit = (uint32_t)(1u << reg);
    for (int i = lo; i <= hi; i++)
        if ((f->use[i] | f->def[i] | f->liveIn[i] | f->liveOut[i]) & bit)
            return false;
    return true;
}

struct LoopCandidate
{
    bool hoist;
    int lo, hi;    // lines its register is busy over
    long weight;   // how often the lines it saves run
    int off;       // slot: frame offset
    int width;     // slot: 1, 2 or 4 bytes
    int loopStart; // hoist: the loop's label line
    char sym[48];  // hoist: the operands after the destination
    int kind;      // hoist: HOIST_L32R, HOIST_MOVI or HOIST_OP
    char op[12];   // hoist: the instruction
    bool fresult;  // hoist: it produces an f-register
    int reg;       // 0..15: a0..a15, 16..31: f0..f15
};

static int compareCandidates(const void *a, const void *b)
{
    const LoopCandidate *x = (const LoopCandidate *)a, *y = (const LoopCandidate *)b;
    if (x->weight != y->weight)
        return x->weight > y->weight ? -1 : 1;
    return (y->hi - y->lo) - (x->hi - x->lo);
}

// Frame slots (see promoteFunction()) still in memory after promotion,
// with the lines that use them, as candidates. False when the frame's
// address is used some other way.
static bool collectSlots(LineFlow *f, int frame, long *weight, LoopCandidate *cand, int *ncand)
{
    char buf[160];
    char *op, *ops[4];
    int badLo[PROMOTE_MAX_SLOTS], badHi[PROMOTE_MAX_SLOTS];
    int nbad = 0;
    int first = *ncand;
    for (int i = 1; i < f->n; i++)
    {
        if (((f->use[i] | f->def[i]) & 2) == 0)
            continue;
        copyLine(buf, sizeof(buf), f->line[i]);
        int n = splitInstruction(buf, &op, ops);
        int width = strcmp(op, "l32i") == 0 || strcmp(op, "s32i") == 0 || strcmp(op, "lsi") == 0 || strcmp(op, "ssi") == 0
                        ? 4
                    : strcmp(op, "l8ui") == 0 || strcmp(op, "s8i") == 0 ? 1
                    : strcmp(op, "l16ui") == 0 || strcmp(op, "s16i") == 0 ? 2
                    : strcmp(op, "l16si") == 0 ? -2
                    : strcmp(op, "l8si") == 0  ? -1
                                                : 0;
        if (n != 3 || strcmp(ops[1], "a1") != 0 || strcmp(ops[0], "a1") == 0 || width == 0)
            return false;
        int off = atoi(ops[2]);
        if (width < 0 || off < 0 || off + width > frame || off < _START_2)
        {
            // sign-extended, in the caller's frame (arguments past the
            // sixth), or below _START_2: the arguments past the sixth of a
            // call this function makes, read by the called function. Those
            // stores used to be promoted away as never read here, and
            // printfln("%d ... %d", seven values) got garbage for the 7th
            // on. Stays in memory.
            if (nbad == PROMOTE_MAX_SLOTS)
                return false;
            badLo[nbad] = off;
            badHi[nbad++] = off + (width < 0 ? -width : width);
            continue;
        }
        int s = first;
        while (s < *ncand && cand[s].off != off)
            s++;
        if (s == *ncand)
        {
            if (s == LOOP_MAX_CANDIDATES)
                return false;
            memset(&cand[s], 0, sizeof(cand[s]));
            cand[s].off = off;
            cand[s].width = width;
            cand[s].lo = i;
            (*ncand)++;
        }
        else if (cand[s].width != width)
        {
            cand[s].width = -1;
        }
        cand[s].hi = i;
        cand[s].weight += weight[i];
    }
    // Overlapping slots, and slots overlapping a sign-extended access,
    // stay in memory.
    int keep = first;
    for (int s = first; s < *ncand; s++)
    {
        bool bad = cand[s].width < 0;
        for (int t = first; t < *ncand && !bad; t++)
            if (t != s && cand[t].off < cand[s].off + (cand[s].width > 0 ? cand[s].width : 4) &&
                cand[s].off < cand[t].off + (cand[t].width > 0 ? cand[t].width : 4))
                bad = true;
        for (int b = 0; b < nbad && !bad; b++)
            if (badLo[b] < cand[s].off + cand[s].width && cand[s].off < badHi[b])
                bad = true;
        if (!bad)
            cand[keep++] = cand[s];
    }
    *ncand = keep;
    return true;
}

// Grows lo..hi over every loop (backward branch) overlapping it: a value
// read in a loop is live around the whole loop.
static void extendOverLoops(LineFlow *f, int *lo, int *hi)
{
    bool changed = true;
    while (changed)
    {
        changed = false;
        for (int b = 0; b < f->n; b++)
        {
            int t = f->target[b];
            if (t < 0 || t > b || t > *hi || b < *lo)
                continue;
            if (t < *lo)
            {
                *lo = t;
                changed = true;
            }
            if (b > *hi)
            {
                *hi = b;
                changed = true;
            }
        }
    }
}

// Where to load a value the loop starting at label line `k` and ending
// with the backward branch at `b` keeps in a register: before the line
// returned, which every way into the loop passes through. -1 when there
// is no such line (the loop is entered other than through its top or
// the jump to its test).
static int loopPreheader(LineFlow *f, int k, int b)
{
    int p = k - 1;
    while (p >= 0 && f->line[p][0] == 0)
        p--;
    if (p < 0)
        return -1;
    int at;
    if (strncmp(f->line[p], "j ", 2) == 0 && f->target[p] > k && f->target[p] <= b)
        at = p;
    else if (f->falls[p] && f->target[p] < 0)
        at = k;
    else
        return -1;
    for (int i = 0; i < f->n; i++)
        if ((i < k || i > b) && i != at && f->target[i] >= k && f->target[i] <= b)
            return -1;
    return at;
}

static bool rangeHasCall(LineFlow *f, int lo, int hi)
{
    for (int i = lo; i <= hi; i++)
        if (isCallLine(f->line[i]))
            return true;
    return false;
}

// The registers a call changes: a8..a15 (the callee's window, a10 its
// result) and the float registers. registerUseDef() counts a call as
// writing nothing, so a loop with a call must not take a value read from
// one of these as unchanged through it: `addx4 a5,a10,a10` after
// `call8 @_ix(...)` was moved before the loop, and every pass of the loop
// used the a10 of before it (fuzz seed 251).
#define CALL_CLOBBERED 0xFFFFFF00u

// Keeps frame slots and loop-invariant l32r/movi loads in registers of
// lines start..end-1 (one function). Returns how many lines it inserted.
// What an `l32r aX,@sym`, `movi aX,N` or pure computation (`slli aX,aY,k`,
// `float.s fX,aY,N`, see isHoistableOp()) line produces -- the operands
// after the destination, into `sym` -- and which kind of line it is
// (false for any other line, or operands too long for `sym`).
enum
{
    HOIST_L32R,
    HOIST_MOVI,
    HOIST_OP
};

// Pure computations a loop can do once before it when their sources do
// not change in it (allocateFunction() checks that).
static bool isHoistableOp(const char *op)
{
    static const char *ops[] = {"float.s", "slli", "srli", "srai", "addi", "add", "sub", "addx2", "addx4", "addx8", "neg"};
    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
        if (strcmp(op, ops[i]) == 0)
            return true;
    return false;
}

// A load of a literal's word: `lsi fX,aB,0` or `l32i aX,aB,0`. Invariant
// only when aB holds a literal's address, which constantBase() checks.
static bool isLiteralLoadOp(const char *op)
{
    return strcmp(op, "lsi") == 0 || strcmp(op, "l32i") == 0;
}

static bool loopInvariantLoad(const char *line, char *sym, size_t n, int *kind, char *opOut = NULL)
{
    char op[12];
    size_t opLen = strcspn(line, " ");
    if (opLen >= sizeof(op))
        return false;
    memcpy(op, line, opLen);
    op[opLen] = 0;
    *kind = strcmp(op, "movi") == 0 ? HOIST_MOVI : strcmp(op, "l32r") == 0 ? HOIST_L32R : HOIST_OP;
    if (*kind == HOIST_OP && !isHoistableOp(op) && !isLiteralLoadOp(op))
        return false;
    if (opOut != NULL)
        strcpy(opOut, op);
    const char *c = strchr(line, ',');
    if (c == NULL || strlen(c + 1) >= n || strchr(c + 1, ' ') != NULL)
        return false;
    strcpy(sym, c + 1);
    return true;
}

// Whether line i (a literal load, see isLiteralLoadOp()) reads offset 0
// of a number literal the codegen put in the header (@_local_var_N,
// never written): its base register set by `l32r aB,@_local_var_N` on
// the straight run of lines just before `at`, the loop's preheader.
// Such a load gives the same value wherever it runs: the 4.0 and 2.0 of
// `zr2 + zi2 <= 4.0` and `2.0 * zr * zi`, otherwise read from memory on
// every iteration.
static uint32_t regBitOf(const char *name);

static bool constantBase(LineFlow *f, int i, int at)
{
    char base[8];
    const char *c = strchr(f->line[i], ',');
    if (c == NULL)
        return false;
    size_t len = strcspn(c + 1, ",");
    if (len == 0 || len >= sizeof(base) || strcmp(c + 1 + len, ",0") != 0)
        return false;
    memcpy(base, c + 1, len);
    base[len] = 0;
    uint32_t bit = regBitOf(base);
    if (bit == 0)
        return false;
    for (int p = at - 1; p >= 0; p--)
    {
        const char *q = f->line[p];
        if (q[0] == 0)
            continue;
        if (strchr(q, ':') != NULL || !f->falls[p] || isCallLine(q))
            return false;
        if ((f->def[p] & bit) == 0)
            continue;
        char want[32];
        snprintf(want, sizeof(want), "l32r %s,@_local_var_", base);
        return strncmp(q, want, strlen(want)) == 0;
    }
    return false;
}

// For each line, the last line at or after it that branches to it (-1:
// none): where the loop that starts there ends. Filled in one pass; looked
// for line by line, a function of 14000 lines took 100 million steps, half
// a minute on a board. NULL without memory; free() it.
static int *loopEnds(const LineFlow *f)
{
    int *last = (int *)malloc(sizeof(int) * (f->n > 0 ? f->n : 1));
    if (last == NULL)
        return NULL;
    for (int k = 0; k < f->n; k++)
        last[k] = -1;
    for (int i = 0; i < f->n; i++)
        if (f->target[i] >= 0 && f->target[i] <= i)
            last[f->target[i]] = i;
    return last;
}

static int allocateFunction(Text *text, int start, int end)
{
    LineFlow f;
    if (!buildFlow(text, start, end, &f))
        return 0;
    int n = f.n;
    long *weight = (long *)malloc(sizeof(long) * (n > 0 ? n : 1));
    LoopCandidate *cand = (LoopCandidate *)malloc(sizeof(LoopCandidate) * LOOP_MAX_CANDIDATES);
    int *loopEnd = loopEnds(&f);
    if (weight == NULL || cand == NULL || loopEnd == NULL)
    {
        free(loopEnd);
        free(weight);
        free(cand);
        freeFlow(&f);
        return 0;
    }
    for (int i = 0; i < n; i++)
        weight[i] = 1;
    for (int b = 0; b < n; b++)
        if (f.target[b] >= 0 && f.target[b] <= b)
            for (int m = f.target[b]; m <= b; m++)
                if (weight[m] < (1 << 20))
                    weight[m] *= 8;

    int ncand = 0;
    int frame = 0;
    if (promoteFrameSlotsEnabled && n > 0 && sscanf(f.line[0], "entry a1,%d", &frame) == 1 &&
        !collectSlots(&f, frame, weight, cand, &ncand))
        ncand = 0;
    for (int s = 0; s < ncand; s++)
        extendOverLoops(&f, &cand[s].lo, &cand[s].hi);

    // One candidate per loop and symbol it loads with l32r.
    for (int k = 0; k < n; k++)
    {
        const int b = loopEnd[k];
        if (b < 0)
            continue;
        int at = loopPreheader(&f, k, b);
        if (at < 0)
            continue;
        uint32_t loopDef = 0;
        for (int i = k; i <= b; i++)
            loopDef |= f.def[i];
        for (int i = k; i <= b; i++)
        {
            char sym[48], opname[12];
            int kind;
            if (!loopInvariantLoad(f.line[i], sym, sizeof(sym), &kind, opname))
                continue;
            if (isLiteralLoadOp(opname) && !constantBase(&f, i, at))
                continue;
            if (kind == HOIST_OP)
            {
                // every source must hold the same value all through
                // (use[i] also has the destination when it is a source)
                uint32_t dst = f.def[i];
                if ((f.use[i] & loopDef) != 0 || (f.use[i] & dst) != 0 || dst == 0 ||
                    ((f.use[i] & CALL_CLOBBERED) != 0 && rangeHasCall(&f, k, b)))
                    continue;
            }
            int c = 0;
            while (c < ncand && !(cand[c].hoist && cand[c].loopStart == k && cand[c].kind == kind &&
                                  strcmp(cand[c].op, opname) == 0 && strcmp(cand[c].sym, sym) == 0))
                c++;
            if (c == ncand)
            {
                if (ncand == LOOP_MAX_CANDIDATES)
                    continue;
                memset(&cand[c], 0, sizeof(cand[c]));
                cand[c].hoist = true;
                cand[c].loopStart = k;
                cand[c].lo = at;
                cand[c].hi = b;
                cand[c].kind = kind;
                snprintf(cand[c].op, sizeof(cand[c].op), "%s", opname);
                cand[c].fresult = (f.def[i] >> 16) != 0;
                snprintf(cand[c].sym, sizeof(cand[c].sym), "%s", sym);
                ncand++;
            }
            cand[c].weight += weight[i];
        }
    }
    qsort(cand, ncand, sizeof(LoopCandidate), compareCandidates);

    // Highest weight first, each into a register free over its lines and
    // not given to an overlapping candidate already. Lines without a call
    // try a8..a15 first, keeping a3..a7 (which survive calls) for those
    // with one.
    // owner[i]: 1 + the hoist candidate that took line i's load
    int *owner = (int *)calloc(n > 0 ? n : 1, sizeof(int));
    int nchosen = 0;
    for (int c = 0; c < ncand && owner != NULL; c++)
    {
        LoopCandidate *x = &cand[c];
        x->reg = -1;
        if (x->hoist)
        {
            bool any = false;
            for (int i = x->loopStart; i <= x->hi && !any; i++)
            {
                char sym[48], opname[12];
                int kind;
                any = owner[i] == 0 && loopInvariantLoad(f.line[i], sym, sizeof(sym), &kind, opname) &&
                      kind == x->kind && strcmp(opname, x->op) == 0 &&
                      strcmp(sym, x->sym) == 0;
            }
            if (!any)
                continue;
        }
        bool hasCall = rangeHasCall(&f, x->lo, x->hi);
        static const int order[] = {8, 9, 10, 11, 12, 13, 14, 15, 3, 4, 5, 6, 7};
        // f0..f2 carry float arguments and results; every float register
        // is the callee's to change, so none across a call.
        static const int forder[] = {19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
        bool isFloat = x->hoist && x->fresult;
        if (isFloat && hasCall)
            continue;
        for (int o = 0; o < 13 && x->reg < 0; o++)
        {
            int r = isFloat ? forder[o] : order[o];
            if (!registerFreeOver(&f, r, x->lo, x->hi, hasCall))
                continue;
            bool clash = false;
            for (int d = 0; d < c && !clash; d++)
                clash = cand[d].reg == r && cand[d].lo <= x->hi && x->lo <= cand[d].hi;
            if (!clash)
                x->reg = r;
        }
        if (x->reg < 0)
            continue;
        nchosen++;
        if (x->hoist)
            for (int i = x->loopStart; i <= x->hi; i++)
            {
                char sym[48], opname[12];
                int kind;
                if (owner[i] == 0 && loopInvariantLoad(f.line[i], sym, sizeof(sym), &kind, opname) &&
                    kind == x->kind && strcmp(opname, x->op) == 0 &&
                    strcmp(sym, x->sym) == 0)
                    owner[i] = c + 1;
            }
    }

    // Rewrite: slot accesses become register moves, the loop's l32r a copy
    // of the register loaded once before it.
    char buf[160], out[160];
    char *op, *ops[4];
    for (int c = 0; c < ncand && nchosen > 0; c++)
    {
        LoopCandidate *x = &cand[c];
        if (x->reg < 0)
            continue;
        char reg[8];
        snprintf(reg, sizeof(reg), "%c%d", x->reg >= 16 ? 'f' : 'a', x->reg % 16);
        int from = x->hoist ? x->loopStart : 0;
        for (int i = from; i <= x->hi; i++)
        {
            copyLine(buf, sizeof(buf), f.line[i]);
            int m = splitInstruction(buf, &op, ops);
            out[0] = 0;
            if (x->hoist)
            {
                if (owner[i] == c + 1)
                    snprintf(out, sizeof(out), "%s %s,%s", x->fresult ? "mov.s" : "movr", ops[0], reg);
            }
            else if (m == 3 && strcmp(ops[1], "a1") == 0 && atoi(ops[2]) == x->off && i > 0)
            {
                if (strcmp(op, "l32i") == 0 || strcmp(op, "l8ui") == 0 || strcmp(op, "l16ui") == 0)
                    snprintf(out, sizeof(out), "movr %s,%s", ops[0], reg);
                else if (strcmp(op, "s32i") == 0)
                    snprintf(out, sizeof(out), "mov %s,%s", reg, ops[0]);
                else if (strcmp(op, "s8i") == 0 || strcmp(op, "s16i") == 0)
                    snprintf(out, sizeof(out), "extui %s,%s,0,%d", reg, ops[0], 8 * x->width);
                else if (strcmp(op, "lsi") == 0)
                    snprintf(out, sizeof(out), "wfr %s,%s", ops[0], reg);
                else if (strcmp(op, "ssi") == 0)
                    snprintf(out, sizeof(out), "rfr %s,%s", reg, ops[0]);
            }
            if (out[0] != 0)
            {
                text->replaceText(start + i, (const char *)out);
                f.line[i] = ""; // its old text may be freed
            }
        }
    }
    // f.line points into the text: done with it before inserting.
    int inserted = 0;
    for (int at = n - 1; at >= 0 && nchosen > 0; at--)
        for (int c = 0; c < ncand; c++)
            if (cand[c].hoist && cand[c].reg >= 0 && cand[c].lo == at)
            {
                text->addAfter(start + at - 1,
                               string_format("%s %c%d,%s", cand[c].op, cand[c].reg >= 16 ? 'f' : 'a',
                                             cand[c].reg % 16, cand[c].sym));
                inserted++;
            }
    free(owner);
    free(loopEnd);
    free(weight);
    free(cand);
    freeFlow(&f);
    return inserted;
}

static int eraseBlankLines(Text *text, int start, int end)
{
    // as removeBlankLines(): freed in place, then one move
    char line[160];
    for (int j = start; j < end; j++)
    {
        char *tmp = *text->getChildAtPos(j);
        trimmedLine(tmp, line, sizeof(line));
        if (line[0] == 0 && tmp != NULL)
            text->releaseLine(j);
    }
    return text->compactLines(start, end);
}

// "op o0,o1,..." with its first operand replaced by `reg`.
static char *withFirstOperand(const char *line, const char *reg)
{
    const char *sp = strchr(line, ' ');
    const char *rest = sp != NULL ? sp + 1 + strcspn(sp + 1, ",") : NULL;
    if (rest == NULL)
        return NULL;
    return string_format("%.*s %s%s", (int)(sp - line), line, reg, rest);
}

// One round of liveness-driven cleanups over lines start..end-1 (one
// function), each line blanked rather than erased: a copy into a register
// right after the line computing it is folded into that line when the
// source dies there (`add a15,a15,a14; mov a9,a15`), as is a copy out of a
// register read by just the next line (`movr a15,a9; bnei a15,3,L`); an
// extui of a value already zero-extended goes; `movi a,X; addi a,a,Y`
// becomes one movi; and pure computations (not loads, which may read a
// device register) whose result nothing reads go. Returns how many lines
// it changed.
// The liveness bit of register `name` (a0..a15, f0..f15), 0 for anything
// else.
static uint32_t regBitOf(const char *name)
{
    if ((name[0] != 'a' && name[0] != 'f') || !isdigit((unsigned char)name[1]))
        return 0;
    int r = atoi(name + 1);
    if (r > 15)
        return 0;
    return 1u << (name[0] == 'f' ? 16 + r : r);
}

// A register-to-register copy: `mov`/`movr` between a-registers or
// `mov.s` between f-registers, a1 left out.
static bool isRegisterCopy(const char *op, char **ops, int m)
{
    if (m != 2 || strcmp(ops[0], ops[1]) == 0 || strcmp(ops[0], "a1") == 0 || strcmp(ops[1], "a1") == 0)
        return false;
    if (strcmp(op, "mov.s") == 0)
        return ops[0][0] == 'f' && ops[1][0] == 'f' && regBitOf(ops[0]) && regBitOf(ops[1]);
    return (strcmp(op, "mov") == 0 || strcmp(op, "movr") == 0) && ops[0][0] == 'a' && ops[1][0] == 'a' &&
           regBitOf(ops[0]) && regBitOf(ops[1]);
}

// The frame slots a function loads from (`l.. x,a1,N`), for the rules that
// remove a store nothing reads. `ok` is false when the frame's address is
// used some other way: nothing is known about its slots then.
struct FrameLoads
{
    int *off = NULL, *line = NULL;
    int n = 0;
    bool ok = true;
};

static void frameLoadsOf(LineFlow *f, FrameLoads *out)
{
    char buf[160];
    char *op, *ops[4];
    int room = 0;
    for (int i = 1; i < f->n && out->ok; i++)
    {
        if (((f->use[i] | f->def[i]) & 2) == 0 || f->line[i][0] == 0)
            continue;
        copyLine(buf, sizeof(buf), f->line[i]);
        int m = splitInstruction(buf, &op, ops);
        if (m != 3 || strcmp(ops[1], "a1") != 0 || strcmp(ops[0], "a1") == 0 || (op[0] != 'l' && op[0] != 's'))
            out->ok = false;
        else if (op[0] == 'l')
        {
            if (out->n == room)
            {
                room = room == 0 ? 64 : room * 2;
                int *off = (int *)realloc(out->off, sizeof(int) * room);
                int *line = off != NULL ? (int *)realloc(out->line, sizeof(int) * room) : NULL;
                if (off != NULL)
                    out->off = off;
                if (line != NULL)
                    out->line = line;
                if (off == NULL || line == NULL)
                {
                    out->ok = false;
                    break;
                }
            }
            out->off[out->n] = atoi(ops[2]);
            out->line[out->n++] = i;
        }
    }
}

static void freeFrameLoads(FrameLoads *loads)
{
    free(loads->off);
    free(loads->line);
    loads->off = loads->line = NULL;
    loads->n = 0;
}

// Whether a line still there loads from the four bytes at `off` (true also
// when nothing is known about the frame).
static bool frameSlotLoaded(const FrameLoads *loads, LineFlow *f, int off)
{
    if (!loads->ok)
        return true;
    for (int k = 0; k < loads->n; k++)
        if (loads->off[k] > off - 4 && loads->off[k] < off + 4 && f->line[loads->line[k]][0] != 0)
            return true;
    return false;
}

// What each line of a function does to its frame, for frameSlotReadLater().
enum
{
    FRAME_NONE,  // nothing (or a store of one or two bytes: it neither reads the slot nor replaces it)
    FRAME_LOAD,  // `l.. x,a1,N`
    FRAME_STORE, // `ssi x,a1,N`, `s32i x,a1,N`: the four bytes replaced
    FRAME_OTHER  // the frame's address used some other way: from N on (`addi x,a1,N`), or anywhere (INT_MIN)
};

struct FrameLines
{
    uint8_t *kind = NULL, *seen = NULL;
    int *off = NULL, *stack = NULL;
    int n = 0;
};

static void freeFrameLines(FrameLines *fl)
{
    free(fl->kind);
    free(fl->seen);
    free(fl->off);
    free(fl->stack);
    *fl = FrameLines();
}

static bool frameLinesOf(LineFlow *f, FrameLines *fl)
{
    char buf[160];
    char *op, *ops[4];
    fl->n = f->n;
    fl->kind = (uint8_t *)calloc(f->n > 0 ? f->n : 1, 1);
    fl->seen = (uint8_t *)malloc(f->n > 0 ? f->n : 1);
    fl->off = (int *)calloc(f->n > 0 ? f->n : 1, sizeof(int));
    fl->stack = (int *)malloc(sizeof(int) * (f->n > 0 ? f->n : 1));
    if (fl->kind == NULL || fl->seen == NULL || fl->off == NULL || fl->stack == NULL)
    {
        freeFrameLines(fl);
        return false;
    }
    for (int i = 1; i < f->n; i++)
    {
        // (a call reads the frame only through an address the function
        // took, which is a line of its own)
        if (((f->use[i] | f->def[i]) & 2) == 0 || f->line[i][0] == 0 || isCallLine(f->line[i]) ||
            strncmp(f->line[i], "retw", 4) == 0)
            continue;
        copyLine(buf, sizeof(buf), f->line[i]);
        int m = splitInstruction(buf, &op, ops);
        bool slot = m == 3 && strcmp(ops[1], "a1") == 0 && strcmp(ops[0], "a1") != 0;
        if (slot && (strcmp(op, "lsi") == 0 || strcmp(op, "l32i") == 0 || strcmp(op, "l16ui") == 0 ||
                     strcmp(op, "l16si") == 0 || strcmp(op, "l8ui") == 0))
            fl->kind[i] = FRAME_LOAD;
        else if (slot && (strcmp(op, "ssi") == 0 || strcmp(op, "s32i") == 0))
            fl->kind[i] = FRAME_STORE;
        else if (slot && (strcmp(op, "s16i") == 0 || strcmp(op, "s8i") == 0))
            continue;
        else
            fl->kind[i] = FRAME_OTHER;
        if (fl->kind[i] != FRAME_OTHER || (slot && strcmp(op, "addi") == 0))
            fl->off[i] = atoi(ops[2]);
        else
            fl->off[i] = INT_MIN;
    }
    return true;
}

// Whether the four bytes at `off` of the frame, as the store at line
// `from` leaves them, are read on some way from there before a store
// replaces them. A line that takes the frame's address at or below the
// slot counts as a read of it (an array over it); one above it does not.
static bool frameSlotReadLater(LineFlow *f, FrameLines *fl, int from, int off)
{
    memset(fl->seen, 0, fl->n);
    int top = 0;
    int k = from;
    for (;;)
    {
        if (f->falls[k] && k + 1 < f->n && !fl->seen[k + 1])
        {
            fl->seen[k + 1] = 1;
            fl->stack[top++] = k + 1;
        }
        if (f->target[k] >= 0 && !fl->seen[f->target[k]])
        {
            fl->seen[f->target[k]] = 1;
            fl->stack[top++] = f->target[k];
        }
        for (;;)
        {
            if (top == 0)
                return false;
            k = fl->stack[--top];
            if (f->line[k][0] == 0) // (removed since)
                break;
            int kind = fl->kind[k];
            if (kind == FRAME_LOAD && fl->off[k] > off - 4 && fl->off[k] < off + 4)
                return true;
            if (kind == FRAME_OTHER && fl->off[k] <= off + 3)
                return true;
            if (kind == FRAME_STORE && fl->off[k] == off)
                continue; // replaced on this way: no further
            break;
        }
    }
}

// Float registers kept across a call are stored right before it
// (`ssi fN,a1,X`) and loaded right after (`lsi fN,a1,X`), by
// promoteFrameSlots() and preserveAcrossCalls(), whether or not the value
// is still needed. Removes a restore whose register is not read again
// before being rewritten, and a save that no line reads before the slot
// is stored again (the next call's save): a save and its restore are
// matched by their slot. A float variable that lives in the frame is
// stored before a call the same way (`float dt = ms * 0.001; int k =
// readKey();`) and read much later: it went as a save without a restore
// while only the lines right after the call were looked at. Returns how
// many lines it removed.
static int pruneCallSaves(Text *text, int start, LineFlow *f)
{
    int removed = 0;
    char buf[160], buf2[160];
    char *op, *ops[4], *op2, *ops2[4];
    FrameLines lines;
    bool linesAsked = false, linesKnown = false;
    for (int c = 0; c < f->n; c++)
    {
        if (!isCallLine(f->line[c]))
            continue;
        int s0 = c, r1 = c;
        while (s0 > 0 && (f->line[s0 - 1][0] == 0 || strncmp(f->line[s0 - 1], "ssi ", 4) == 0 ||
                          strncmp(f->line[s0 - 1], "s32i ", 5) == 0 || strncmp(f->line[s0 - 1], "rfr ", 4) == 0 ||
                          strncmp(f->line[s0 - 1], "mov ", 4) == 0))
            s0--;
        while (r1 + 1 < f->n && (f->line[r1 + 1][0] == 0 || strncmp(f->line[r1 + 1], "lsi ", 4) == 0 ||
                                 strncmp(f->line[r1 + 1], "l32i ", 5) == 0 || strncmp(f->line[r1 + 1], "wfr ", 4) == 0 ||
                                 strncmp(f->line[r1 + 1], "mov ", 4) == 0 || strncmp(f->line[r1 + 1], "movr ", 5) == 0))
            r1++;
        for (int sv = s0; sv < c; sv++)
        {
            copyLine(buf, sizeof(buf), f->line[sv]);
            if (splitInstruction(buf, &op, ops) != 3 || strcmp(op, "ssi") != 0 || strcmp(ops[1], "a1") != 0)
                continue;
            // Paired by slot, not register: the copy folds may have the
            // save store the value from the register it was copied from
            // (`ssi f0,a1,116` restored by `lsi f15,a1,116`).
            uint32_t bit = 0;
            int match = -1;
            for (int rs = c + 1; rs <= r1 && match < 0; rs++)
            {
                copyLine(buf2, sizeof(buf2), f->line[rs]);
                if (splitInstruction(buf2, &op2, ops2) == 3 && strcmp(op2, "lsi") == 0 && strcmp(ops2[1], "a1") == 0 &&
                    strcmp(ops2[2], ops[2]) == 0)
                {
                    match = rs;
                    bit = regBitOf(ops2[0]);
                }
            }
            if (match >= 0 && (bit == 0 || (f->liveOut[match] & bit) != 0))
                continue; // still needed
            if (match >= 0)
            {
                text->replaceText(start + match, " ");
                f->line[match] = "";
                removed++;
            }
            // the save itself: only when nothing reads the slot before it
            // is stored again (and not a call's argument past the sixth,
            // which the called function reads)
            if (!linesAsked)
            {
                linesKnown = frameLinesOf(f, &lines);
                linesAsked = true;
            }
            if (atoi(ops[2]) < _START_2 || !linesKnown || frameSlotReadLater(f, &lines, sv, atoi(ops[2])))
                continue;
            text->replaceText(start + sv, " ");
            f->line[sv] = "";
            removed++;
        }
    }
    freeFrameLines(&lines);
    return removed;
}

// Whether `line`'s instruction is one of `names` (a list ending in NULL):
// a look at its first word, before copying and splitting the line.
static bool opcodeIs(const char *line, const char *const *names)
{
    // (most lines are none of the names: told from the first letter,
    // before the word is measured)
    bool possible = false;
    for (const char *const *q = names; *q != NULL && !possible; q++)
        possible = (*q)[0] == line[0];
    if (!possible)
        return false;
    size_t len = strcspn(line, " ");
    if (line[len] != ' ')
        return false; // no operands: splitInstruction() gives none
    for (; *names != NULL; names++)
        if (strncmp(line, *names, len) == 0 && (*names)[len] == 0)
            return true;
    return false;
}

static const char *const copyOpcodes[] = {"mov", "movr", "mov.s", NULL};
static const char *const tidyOpcodes[] = {"mov", "movr", "mov.s", "extui", "mull", "addi", NULL};

static int tidyFunction(Text *text, int start, int end)
{
    LineFlow f;
    if (!buildFlow(text, start, end, &f))
        return 0;
    int changes = 0;
    char buf[160], buf2[160];
    char *op, *ops[4], *op2, *ops2[4];
    for (int i = 1; i < f.n; i++)
    {
        if (f.line[i][0] == 0 || f.line[i - 1][0] == 0)
            continue;
        // only these instructions are looked at below: the others are
        // neither copied nor split (most of a function's lines)
        if (!opcodeIs(f.line[i], tidyOpcodes))
            continue;
        copyLine(buf, sizeof(buf), f.line[i]);
        int m = splitInstruction(buf, &op, ops);
        copyLine(buf2, sizeof(buf2), f.line[i - 1]);
        int m2 = splitInstruction(buf2, &op2, ops2);
        char *rewritten = NULL;
        bool blankThis = false;
        if (isRegisterCopy(op, ops, m))
        {
            uint32_t t = regBitOf(ops[1]);
            // the line before computes the source, which dies here
            if (m2 >= 1 && strcmp(ops2[0], ops[1]) == 0 && writesFirstOperandOnly(op2) && strcmp(op2, "fill") != 0 &&
                strcmp(op2, "pop") != 0 && f.target[i - 1] < 0 && strchr(f.line[i - 1], ':') == NULL &&
                (f.liveOut[i] & t) == 0)
            {
                rewritten = withFirstOperand(f.line[i - 1], ops[0]);
                if (rewritten != NULL)
                {
                    text->replaceText(start + i - 1, (const char *)rewritten);
                    free(rewritten);
                    rewritten = NULL;
                    blankThis = true;
                }
            }
        }
        else if (m == 4 && strcmp(op, "extui") == 0 && strcmp(ops[2], "0") == 0 &&
                 (strcmp(ops[3], "8") == 0 || strcmp(ops[3], "16") == 0) && m2 >= 1 && ops[1][0] == 'a' &&
                 strcmp(ops2[0], ops[1]) == 0 && f.target[i - 1] < 0 && strchr(f.line[i - 1], ':') == NULL)
        {
            int bits = atoi(ops[3]);
            int t = atoi(ops[1] + 1);
            bool narrow = strcmp(op2, "l8ui") == 0 || (bits == 16 && strcmp(op2, "l16ui") == 0) ||
                          (strcmp(op2, "movi") == 0 && m2 == 2 && atoi(ops2[1]) >= 0 && atoi(ops2[1]) < (1 << bits)) ||
                          (strcmp(op2, "extui") == 0 && m2 == 4 && atoi(ops2[3]) <= bits);
            if (narrow && strcmp(ops[0], ops[1]) == 0)
                blankThis = true;
            else if (narrow && (f.liveOut[i] & (1u << t)) == 0)
            {
                rewritten = withFirstOperand(f.line[i - 1], ops[0]);
                if (rewritten != NULL)
                {
                    text->replaceText(start + i - 1, (const char *)rewritten);
                    free(rewritten);
                    rewritten = NULL;
                    blankThis = true;
                }
            }
        }
        else if (m == 3 && strcmp(op, "mull") == 0 && m2 == 2 && strcmp(op2, "movi") == 0 &&
                 (strcmp(ops[1], ops2[0]) == 0) != (strcmp(ops[2], ops2[0]) == 0) && f.target[i - 1] < 0)
        {
            // `movi aT,2^k; mull aD,aT,aX` -> `slli aD,aX,k` once aT dies
            // here (ffloat's `2 * x * y`)
            long v = atol(ops2[1]);
            uint32_t t = regBitOf(ops2[0]);
            int k = 0;
            while (k < 31 && (1L << k) < v)
                k++;
            if (v >= 1 && (1L << k) == v && t != 0 &&
                (strcmp(ops[0], ops2[0]) == 0 || (f.liveOut[i] & t) == 0))
            {
                const char *x = strcmp(ops[1], ops2[0]) == 0 ? ops[2] : ops[1];
                char *shifted = k == 0 ? string_format("mov %s,%s", ops[0], x) : string_format("slli %s,%s,%d", ops[0], x, k);
                text->replaceText(start + i, (const char *)shifted);
                free(shifted);
                text->replaceText(start + i - 1, " ");
                f.line[i - 1] = f.line[i] = "";
                changes++;
                continue;
            }
        }
        else if (m == 3 && strcmp(op, "addi") == 0 && m2 == 2 && strcmp(op2, "movi") == 0 &&
                 strcmp(ops[0], ops[1]) == 0 && strcmp(ops2[0], ops[0]) == 0)
        {
            long v = atol(ops2[1]) + atol(ops[2]);
            if (v >= -2048 && v <= 2047)
            {
                char *folded = string_format("movi %s,%ld", ops[0], v);
                text->replaceText(start + i, (const char *)folded);
                free(folded);
                text->replaceText(start + i - 1, " ");
                f.line[i - 1] = f.line[i] = ""; // their old text may be freed
                changes++;
                continue;
            }
        }
        if (blankThis)
        {
            text->replaceText(start + i, " ");
            f.line[i - 1] = f.line[i] = ""; // their old text may be freed
            changes++;
        }
    }
    if (changes > 0)
    {
        freeFlow(&f);
        return changes;
    }
    // (nothing changed: the flow built above is the text's still, as it was
    // built, and serves the second look: no copy of it freed and made again)
    for (int i = 0; i + 1 < f.n; i++)
    {
        if (!opcodeIs(f.line[i], copyOpcodes))
            continue;
        copyLine(buf, sizeof(buf), f.line[i]);
        int m = splitInstruction(buf, &op, ops);
        if (!isRegisterCopy(op, ops, m))
            continue;
        // Every read of the copy before it dies is in the straight run
        // after it -- the branch closing that run included -- and the
        // source holds still until the last: those lines read the source.
        uint32_t t = regBitOf(ops[0]), src = regBitOf(ops[1]);
        int reads[16], nr = 0;
        bool ok = false, srcChanged = false;
        for (int k = i + 1; k < f.n; k++)
        {
            const char *q = f.line[k];
            if (q[0] == 0)
                continue;
            if (strchr(q, ':') != NULL || isCallLine(q))
            {
                ok = (f.liveIn[k] & t) == 0;
                break;
            }
            if (f.use[k] & t)
            {
                // a read the line does not spell out (retw reading a2)
                // cannot be renamed
                if (srcChanged || nr == 16 || !mentionsRegister(q, ops[0]))
                    break;
                // as a first operand it is only surely a read for a store
                // or a branch (anything else may write it too)
                copyLine(buf2, sizeof(buf2), q);
                int m2 = splitInstruction(buf2, &op2, ops2);
                if (m2 >= 1 && strcmp(ops2[0], ops[0]) == 0 && (f.def[k] & t) == 0 && q[0] != 'b' &&
                    strcmp(op2, "s8i") != 0 && strcmp(op2, "s16i") != 0 && strcmp(op2, "s32i") != 0 &&
                    strcmp(op2, "ssi") != 0)
                    break;
                reads[nr++] = k;
            }
            if (f.def[k] & t)
            {
                ok = true;
                break;
            }
            if (f.target[k] >= 0 || !f.falls[k])
            {
                ok = (f.liveOut[k] & t) == 0;
                break;
            }
            if (f.def[k] & src)
                srcChanged = true;
        }
        if (!ok)
            continue;
        for (int r = 0; r < nr; r++)
        {
            char *renamed = renameRegister(f.line[reads[r]], ops[0], ops[1], (f.def[reads[r]] & t) != 0);
            text->replaceText(start + reads[r], (const char *)renamed);
            free(renamed);
        }
        text->replaceText(start + i, " ");
        changes++;
        // Only the facts of the lines up to the last read changed (no
        // label among them): carry on after it.
        if (nr > 0)
            i = reads[nr - 1];
    }
    freeFlow(&f);
    if (changes > 0)
        return changes;

    if (!buildFlow(text, start, end, &f))
        return 0;
    changes += pruneCallSaves(text, start, &f);
    if (changes > 0)
    {
        freeFlow(&f);
        return changes;
    }
    for (int i = 0; i < f.n; i++)
    {
        // removed below only when it writes one register, which is dead
        // after it: known from the flow before the line is split
        uint32_t d = f.def[i];
        if (d == 0 || (d & (d - 1)) != 0 || (f.liveOut[i] & d) != 0)
            continue;
        copyLine(buf, sizeof(buf), f.line[i]);
        int m = splitInstruction(buf, &op, ops);
        // a load from the frame is as pure as an add (a float restored
        // after a call nothing reads again)
        bool frameLoad = strcmp(op, "lsi") == 0 && m == 3 && strcmp(ops[1], "a1") == 0;
        if (m < 1 || (ops[0][0] != 'a' && ops[0][0] != 'f') || !writesFirstOperandOnly(op) ||
            (op[0] == 'l' && !frameLoad) || strcmp(op, "fill") == 0 || strcmp(op, "pop") == 0 ||
            strcmp(op, "movExt") == 0)
            continue;
        int t = atoi(ops[0] + 1);
        uint32_t bit = regBitOf(ops[0]);
        if (ops[0][0] == 'a' ? (t < 3 || t == 8 || t > 15) : (t < 3 || t > 15))
            continue;
        if (bit == 0 || f.def[i] != bit || (f.liveOut[i] & bit) != 0)
            continue;
        text->replaceText(start + i, " ");
        f.line[i] = ""; // its old text may be freed
        changes++;
    }
    // Float saves (`ssi fN,a1,X`) to a slot nothing loads any more -- their
    // restores went just above -- go too, unless the frame's address is
    // used some other way.
    FrameLoads loads;
    frameLoadsOf(&f, &loads);
    for (int i = 1; i < f.n && loads.ok; i++)
    {
        if (strncmp(f.line[i], "ssi ", 4) != 0)
            continue;
        copyLine(buf, sizeof(buf), f.line[i]);
        int m = splitInstruction(buf, &op, ops);
        if (m != 3 || strcmp(ops[1], "a1") != 0)
            continue;
        int off = atoi(ops[2]);
        if (off < _START_2)
            continue; // a call's argument past the sixth, read by the called function
        if (frameSlotLoaded(&loads, &f, off))
            continue;
        text->replaceText(start + i, " ");
        f.line[i] = "";
        changes++;
    }
    freeFrameLoads(&loads);
    // `bge a4,a14,skip; j label_4; skip:` -> `blt a4,a14,label_4` (the
    // assembler puts the jump back if the branch cannot reach).
    static const char *const inverse[][2] = {{"blt", "bge"}, {"bge", "blt"}, {"bltu", "bgeu"}, {"bgeu", "bltu"},
                                             {"beq", "bne"}, {"bne", "beq"}, {"blti", "bgei"}, {"bgei", "blti"},
                                             {"beqi", "bnei"}, {"bnei", "beqi"}, {"beqz", "bnez"}, {"bnez", "beqz"},
                                             {"bltz", "bgez"}, {"bgez", "bltz"}, {"bltui", "bgeui"},
                                             {"bgeui", "bltui"}};
    for (int i = 0; i + 2 < f.n && changes == 0; i++)
    {
        if (f.target[i] != i + 2 || strncmp(f.line[i + 1], "j ", 2) != 0 || f.line[i][0] != 'b')
            continue;
        size_t opLen = strcspn(f.line[i], " ");
        const char *inv = NULL;
        for (size_t k = 0; k < sizeof(inverse) / sizeof(inverse[0]) && inv == NULL; k++)
            if (strlen(inverse[k][0]) == opLen && strncmp(f.line[i], inverse[k][0], opLen) == 0)
                inv = inverse[k][1];
        const char *lastComma = strrchr(f.line[i], ',');
        if (inv == NULL || lastComma == NULL)
            continue;
        char *flipped = string_format("%s%.*s,%s", inv, (int)(lastComma - f.line[i] - opLen), f.line[i] + opLen,
                                      f.line[i + 1] + 2);
        text->replaceText(start + i, (const char *)flipped);
        free(flipped);
        text->replaceText(start + i + 1, " ");
        changes++;
    }
    freeFlow(&f);
    return changes;
}

// Moves a loop-invariant line (see loopInvariantLoad()) out of its loop,
// as it is, when its destination X is written nowhere else in the loop
// and holds nothing the loop or its entry still needs: `slli a14,a3,18`
// (ffloat's 4.0) with a3 set before the loop. No register is needed,
// unlike allocateFunction()'s hoisting. X in a8..a15 or a float register
// only if the loop makes no call (which would change it). Returns how
// many lines it moved.
static int hoistInvariantLines(Text *text, int start, int end)
{
    LineFlow f;
    if (!buildFlow(text, start, end, &f))
        return 0;
    int *loopEnd = loopEnds(&f);
    int moved = 0;
    for (int k = 0; loopEnd != NULL && k < f.n && moved == 0; k++)
    {
        const int b = loopEnd[k];
        if (b < 0)
            continue;
        int at = loopPreheader(&f, k, b);
        if (at < 0)
            continue;
        // what the loop writes and whether it calls: worked out for the
        // first line of it that could move, not for every loop (a long
        // function has hundreds of loops one inside the other, few with
        // such a line: reading each from end to end was this pass's time)
        bool loopKnown = false;
        uint32_t loopDef = 0;
        bool hasCall = false;
        for (int i = k; i <= b && moved == 0; i++)
        {
            char sym[48], opname[12];
            int kind;
            if (!loopInvariantLoad(f.line[i], sym, sizeof(sym), &kind, opname))
                continue;
            if (isLiteralLoadOp(opname) && !constantBase(&f, i, at))
                continue;
            if (!loopKnown)
            {
                for (int j = k; j <= b; j++)
                    loopDef |= f.def[j];
                hasCall = rangeHasCall(&f, k, b);
                loopKnown = true;
            }
            uint32_t x = f.def[i];
            if (x == 0 || (x & (x - 1)) != 0 || (f.use[i] & loopDef) != 0 || (f.use[i] & x) != 0 ||
                (hasCall && (f.use[i] & CALL_CLOBBERED) != 0))
                continue;
            int r = __builtin_ctz(x);
            bool clobberable = r >= 8; // a8..a15, f0..f15
            if ((f.liveIn[k] & x) != 0 || (f.liveIn[at] & x) != 0 || (hasCall && clobberable) || r < 3 ||
                (r >= 16 && r < 19))
                continue;
            // (counted last: the tests above are cheaper and say no more often)
            int defs = 0;
            for (int j = k; j <= b && defs < 2; j++)
                if (f.def[j] & x)
                    defs++;
            if (defs != 1)
                continue;
            char *copy = string_format("%s", f.line[i]);
            text->replaceText(start + i, " ");
            text->addAfter(start + at - 1, copy);
            moved++;
        }
    }
    free(loopEnd);
    freeFlow(&f);
    return moved;
}

// Renames short-lived values of a3..a7 inside loops -- one written and
// read up within a straight run of lines, like an element's address --
// into a13..a15 wherever one is free over that run, so that the loop
// stops naming the a3..a7 register and allocateFunction() can give it
// to a local or a hoisted load. Returns how many it renamed.
static int packTemporaries(Text *text, int start, int end)
{
    int renamed = 0;
    for (int round = 0; round < 8; round++)
    {
        LineFlow f;
        if (!buildFlow(text, start, end, &f))
            return renamed;
        int before = renamed;
        // the first line that this one or one after it branches back to
        // (f.n: none): a line at or after it is in a loop
        int *firstTarget = (int *)malloc(sizeof(int) * (f.n > 0 ? f.n : 1));
        for (int b = f.n - 1, first = f.n; b >= 0 && firstTarget != NULL; b--)
        {
            if (f.target[b] >= 0 && f.target[b] < first)
                first = f.target[b];
            firstTarget[b] = first;
        }
        for (int d = 0; firstTarget != NULL && d < f.n; d++)
        {
            bool done = false;
            uint32_t x = f.def[d];
            if (x == 0 || (x & (x - 1)) != 0 || (x & 0x00f8) == 0 || (f.use[d] & x) != 0)
                continue; // writes one of a3..a7, not reading it
            const bool inLoop = firstTarget[d] <= d;
            char op[24];
            size_t opLen = strcspn(f.line[d], " ");
            if (!inLoop || opLen >= sizeof(op))
                continue;
            memcpy(op, f.line[d], opLen);
            op[opLen] = 0;
            if (!writesFirstOperandOnly(op) || strcmp(op, "fill") == 0 || strcmp(op, "pop") == 0)
                continue;
            // the run of lines reading this value
            int u = -1;
            bool ok = false;
            for (int k = d + 1; k < f.n; k++)
            {
                const char *q = f.line[k];
                if (q[0] == 0)
                    continue;
                if (strchr(q, ':') != NULL || isCallLine(q))
                {
                    ok = (f.liveIn[k] & x) == 0;
                    break;
                }
                if (f.use[k] & x)
                    u = k;
                if (f.def[k] & x)
                {
                    ok = true;
                    break;
                }
                if (f.target[k] >= 0 || !f.falls[k])
                {
                    ok = (f.liveOut[k] & x) == 0;
                    break;
                }
            }
            if (!ok || u < 0)
                continue;
            for (int r = 15; r >= 13 && !done; r--)
            {
                uint32_t bit = (uint32_t)(1u << r);
                bool avail = (f.use[u] & bit) == 0;
                for (int k = d; k < u && avail; k++)
                    avail = (f.liveOut[k] & bit) == 0 && (k == d || ((f.use[k] | f.def[k]) & bit) == 0);
                if (!avail)
                    continue;
                char from[8], to[8];
                snprintf(from, sizeof(from), "a%d", __builtin_ctz(x));
                snprintf(to, sizeof(to), "a%d", r);
                char *line = withFirstOperand(f.line[d], to);
                if (line == NULL)
                    break;
                text->replaceText(start + d, (const char *)line);
                free(line);
                for (int k = d + 1; k <= u; k++)
                {
                    if (((f.use[k] | f.def[k]) & x) == 0)
                        continue;
                    line = renameRegister(f.line[k], from, to, (f.def[k] & x) != 0);
                    text->replaceText(start + k, (const char *)line);
                    free(line);
                }
                renamed++;
                done = true;
            }
            // Only the facts of lines d..u changed (no label among them):
            // carry on after u.
            if (done)
                d = u;
        }
        free(firstTarget);
        freeFlow(&f);
        if (renamed == before)
            break;
    }
    return renamed;
}

// ---- a loop's test at its end ----
//
// A while loop tests at its head and jumps back to it: two jumps taken a
// turn where one does. The test is said again in place of the jump back,
// its last branch turned round to go to the body:
//
//     label_6_while:                 label_6_while:
//       blt a4,a14,label_6_end         blt a4,a14,label_6_end
//       (the body)                   label_rot_0:
//       j label_6_while        ->      (the body)
//     label_6_end:                     bge a4,a14,label_rot_0
//                                    label_6_end:
//
// The test is the straight run from the head to its last branch, every
// branch of it going to a label that follows the jump back (so where the
// copy's branches go is where falling out of it goes too): `a && b` is two
// such branches, and a test of more than `maxTest` lines stays as it is
// (each line of it is there twice afterwards). The head keeps its labels:
// a `continue` still goes through the first copy. The assembler puts a
// jump back if the new branch cannot reach. Returns the lines added.
static int rotCount = 0;

static const char *inverseBranch(const char *line, size_t opLen)
{
    static const char *const inverse[][2] = {
        {"blt", "bge"},     {"bge", "blt"},   {"bltu", "bgeu"}, {"bgeu", "bltu"}, {"beq", "bne"},   {"bne", "beq"},
        {"blti", "bgei"},   {"bgei", "blti"}, {"beqi", "bnei"}, {"bnei", "beqi"}, {"beqz", "bnez"}, {"bnez", "beqz"},
        {"bltz", "bgez"},   {"bgez", "bltz"}, {"bltui", "bgeui"}, {"bgeui", "bltui"}, {"bt", "bf"}, {"bf", "bt"}};
    for (size_t k = 0; k < sizeof(inverse) / sizeof(inverse[0]); k++)
        if (strlen(inverse[k][0]) == opLen && strncmp(line, inverse[k][0], opLen) == 0)
            return inverse[k][1];
    return NULL;
}

static int rotateLoops(Text *text, int start, int end)
{
    const int maxTest = 8;
    int added = 0;
    for (int t = start; t < end; t++)
    {
        const char *lt = pastBlanks(*text->getChildAtPos(t));
        if (lt[0] != 'j' || lt[1] != ' ')
            continue;
        char target[64];
        trimmedLine(lt + 2, target, sizeof(target));
        const size_t tl = strlen(target);
        if (tl == 0)
            continue;
        // the loop's head, above
        int h = -1;
        for (int k = t - 1; k >= start && t - k < 400; k--)
        {
            const char *lk = pastBlanks(*text->getChildAtPos(k));
            if (lk[0] == target[0] && strncmp(lk, target, tl) == 0 && lk[tl] == ':')
            {
                h = k;
                break;
            }
        }
        if (h < 0)
            continue;
        // the labels after the jump back: where the test leaves to
        char leave[4][64];
        int nleave = 0;
        for (int k = t + 1; k < end; k++)
        {
            const char *lk = pastBlanks(*text->getChildAtPos(k));
            if (lk[0] == 0)
                continue;
            const char *colon = strchr(lk, ':');
            if (colon == NULL || nleave == 4 || (size_t)(colon - lk) >= sizeof(leave[0]) || lk[0] == '@')
                break;
            memcpy(leave[nleave], lk, colon - lk);
            leave[nleave][colon - lk] = 0;
            nleave++;
        }
        if (nleave == 0)
            continue;
        // the test: from the head's labels to the last branch that leaves
        int test[maxTest], ntest = 0, nlast = 0;
        for (int k = h + 1; k < t && ntest < maxTest; k++)
        {
            const char *lk = pastBlanks(*text->getChildAtPos(k));
            if (lk[0] == 0)
                continue;
            if (strchr(lk, ':') != NULL)
            {
                if (ntest == 0)
                    continue; // the head's other labels
                break;
            }
            if (lk[0] == 'j' || isCallLine(lk) || strncmp(lk, "ret", 3) == 0 || strncmp(lk, "loop", 4) == 0 ||
                strncmp(lk, "ee.", 3) == 0)
                break;
            test[ntest++] = k;
            if (lk[0] != 'b')
                continue;
            const char *to = branchTarget(lk);
            char name[64];
            trimmedLine(to, name, sizeof(name));
            bool leaves = false;
            for (int e = 0; e < nleave && !leaves; e++)
                leaves = strcmp(name, leave[e]) == 0;
            if (!leaves || inverseBranch(lk, strcspn(lk, " ")) == NULL)
                break;
            nlast = ntest;
        }
        if (nlast == 0)
            continue;
        ntest = nlast;
        // the copy, in place of the jump back
        char *body = string_format("label_rot_%d", rotCount++);
        char *copy[maxTest];
        for (int k = 0; k < ntest; k++)
        {
            const char *lk = pastBlanks(*text->getChildAtPos(test[k]));
            if (k < ntest - 1)
                copy[k] = strdup(lk);
            else
            {
                const size_t opLen = strcspn(lk, " ");
                const char *comma = strrchr(lk, ',');
                copy[k] = string_format("%s%.*s,%s", inverseBranch(lk, opLen), (int)(comma - lk - opLen), lk + opLen,
                                        body);
            }
        }
        text->replaceText(t, copy[0]);
        for (int k = 1; k < ntest; k++)
            text->addAfter(t + k - 1, copy[k]);
        text->addAfter(test[ntest - 1], string_format("%s:", body));
        free(body);
        added += ntest;
        end += ntest;
        t += ntest;
    }
    return added;
}

void allocateLoopRegisters(Text *text)
{
    char line[160];
    // One function at a time, the rest of the program parked at the end
    // of the line array's storage (vect::park()): the passes remove and
    // insert lines at the end of the live ones, so no line after the
    // function moves. Removing a line used to move the whole rest of the
    // program: 74 MB for GT 32, seconds in PSRAM.
    vect<char *> &lines = text->_texts;
    int total = text->size();
    lines.park(0);
    text->version++; // see Text::version
    while (lines.parked() > 0)
    {
        compileProgressStep(total - (int)lines.parked(), total);
        trimmedLine(lines.parkedFront(), line, sizeof(line));
        lines.unpark(1);
        if (!isFunctionLabel(line))
            continue;
        // ___ffdiv and the like are hand-written: left as they are
        bool handWritten = strncmp(line, "@___", 4) == 0;
        int i = text->size() - 1;
        while (lines.parked() > 0)
        {
            trimmedLine(lines.parkedFront(), line, sizeof(line));
            if (isFunctionLabel(line))
                break;
            lines.unpark(1);
        }
        text->version++;
        int end = text->size();
        if (!handWritten)
        {
            IRCache decoded; // this function's lines, decoded once
            // Twice: a float.s of a constant only becomes loop-invariant
            // once the first round has moved its movi out of the loop.
            for (int pass = 0; pass < 2; pass++)
            {
                // peepholes first, while a constant's movi still sits
                // next to the line using it
                for (int round = 0; round < 8; round++)
                {
                    compileIdle();
                    end -= eraseBlankLines(text, i + 1, end);
                    if (tidyFunction(text, i + 1, end) == 0)
                        break;
                }
                end -= eraseBlankLines(text, i + 1, end);
                for (int guard = 0; guard < 64; guard++)
                {
                    compileIdle();
                    int h = hoistInvariantLines(text, i + 1, end);
                    if (h == 0)
                        break;
                    end += h;
                    end -= eraseBlankLines(text, i + 1, end);
                }
                compileIdle();
                packTemporaries(text, i + 1, end);
                compileIdle();
                end += allocateFunction(text, i + 1, end);
                for (int round = 0; round < 8; round++)
                {
                    compileIdle();
                    end -= eraseBlankLines(text, i + 1, end);
                    end -= foldCopies(text, i + 1, end);
                    if (tidyFunction(text, i + 1, end) == 0)
                        break;
                }
            }
            end -= eraseBlankLines(text, i + 1, end);
        }
    }
}

// rotateLoops() for every function, one at a time with the rest of the
// program parked as allocateLoopRegisters() does: the lines it adds move
// no line after the function. After zeroOverheadLoops(), which takes the
// counted while loops as they are (nothing to jump back from is better
// still) and leaves the others here.
void rotateWhileLoops(Text *text)
{
    char line[160];
    vect<char *> &lines = text->_texts;
    lines.park(0);
    text->version++; // see Text::version
    while (lines.parked() > 0)
    {
        trimmedLine(lines.parkedFront(), line, sizeof(line));
        lines.unpark(1);
        if (!isFunctionLabel(line))
            continue;
        bool handWritten = strncmp(line, "@___", 4) == 0;
        int i = text->size() - 1;
        while (lines.parked() > 0)
        {
            const char *l = pastBlanks(lines.parkedFront());
            if (l[0] == '@')
            {
                trimmedLine(l, line, sizeof(line));
                if (isFunctionLabel(line))
                    break;
            }
            lines.unpark(1);
        }
        text->version++;
        if (!handWritten)
            rotateLoops(text, i + 1, text->size());
    }
}


// ---- scaled addressing: addx2/addx4/addx8 ----
//
// The codegen scales an array index by its element size with doublings
// (`*2` is add X,Y,Y; `*4` two of them) and then adds the base:
//
//     add a14,a2,a2            addx2 a14,a2,a8
//     add a14,a8,a14     ->
//
//     add a15,a2,a2
//     add a15,a15,a15          addx4 a15,a2,a10
//     add a15,a10,a15    ->
//
// addx2/addx4/addx8 do the scale and the add in one single-cycle
// instruction: 1-2 cycles back per indexed access of a 2/4/8-byte
// element, the inner-loop pattern of every display[]/map[] walk. slli
// X,Y,{1,2,3} before the base add folds the same way.
//
// The doubled temp X stops existing, so the fold only applies when X is
// dead afterwards: the scan ahead accepts a write to X before any read,
// and gives up at a label, branch, call or retw (conservative). X == Y
// is fine -- the doubling lines go away, so the addx reads the original
// value. Runs last (after allocateLoopRegisters), so hoisted bases fold
// too.

// "<op> aX,aY,aZ" (a third number, not a register, when thirdReg is
// false) without sscanf: on the ESP32 newlib's sscanf costs tens of
// microseconds per call even on a mismatch at the first character, and
// the fold looks at every line of the program.
static bool parseUnsigned(const char *&p, int *out)
{
    if (*p < '0' || *p > '9')
        return false;
    int v = 0;
    int digits = 0;
    while (*p >= '0' && *p <= '9' && digits < 5)
    {
        v = v * 10 + (*p - '0');
        p++;
        digits++;
    }
    *out = v;
    return true;
}

static bool parseAluLine(const char *l, const char *op, bool thirdReg, int *a, int *b, int *c)
{
    size_t n = strlen(op);
    if (strncmp(l, op, n) != 0 || l[n] != ' ' || l[n + 1] != 'a')
        return false;
    const char *p = l + n + 2;
    if (!parseUnsigned(p, a) || p[0] != ',' || p[1] != 'a')
        return false;
    p += 2;
    if (!parseUnsigned(p, b) || p[0] != ',')
        return false;
    p++;
    if (thirdReg)
    {
        if (*p != 'a')
            return false;
        p++;
    }
    return parseUnsigned(p, c) && *p == 0;
}

static bool readsBeforeWrites(Text *text, int from, int reg)
{
    for (int i = from; i < text->size(); i++)
    {
        const char *l = *text->getChildAtPos(i);
        if (l == NULL || l[0] == 0 || (l[0] == ' ' && l[1] == 0))
            continue;
        if (strchr(l, ':') != NULL || l[0] == 'b' || l[0] == 'j' || isCallLine(l) || strncmp(l, "retw", 4) == 0)
            return true;   // give up: treated as a read
        uint32_t use = 0, def = 0;
        registerUseDef(l, &use, &def);
        if (use & (1u << reg))
            return true;
        if (def & (1u << reg))
            return false;
    }
    return true;   // the end of the buffer: give up
}

// Whether register `reg` is dead after line `t`, from the liveness of the
// function `t` is in: asked when readsBeforeWrites() gave up at a label or
// a branch (a scaled index right after a loop's end). `*f` is the flow of
// the function starting after line `*fnLabel`, built at the first question
// and kept for the next ones in the same function: the folds made since
// only take reads of a register away before the line they rewrite, so
// what it says of a later line still holds (a register it calls live may
// have died: nothing folded, nothing wrong).
static bool deadAfterLine(Text *text, int t, int reg, int fnLabel, LineFlow *f, int *flowOf, bool *flowOk)
{
    if (fnLabel < 0)
        return false;
    if (*flowOf != fnLabel)
    {
        if (*flowOf >= 0 && *flowOk)
            freeFlow(f);
        int end = fnLabel + 1;
        while (end < text->size())
        {
            const char *l = *text->getChildAtPos(end);
            if (l != NULL && l[0] == '@' && isFunctionLabel(l))
                break;
            end++;
        }
        *flowOf = fnLabel;
        *flowOk = buildFlowFresh(text, fnLabel + 1, end, f);
    }
    if (!*flowOk)
        return false;
    int k = t - (fnLabel + 1);
    if (k < 0 || k >= f->n)
        return false;
    return (f->liveOut[k] & (1u << reg)) == 0;
}

void foldAddressScales(Text *text)
{
    int n = text->size();
    int fnLabel = -1; // the line of the label of the function being read
    LineFlow flow;
    int flowOf = -1;
    bool flowOk = false;
    // the significant (non-blank) lines, so the patterns read through
    // what earlier passes blanked
    for (int i = 0; i < n; i++)
    {
        const char *l0 = *text->getChildAtPos(i);
        if (l0 == NULL)
            continue;
        if (l0[0] == '@')
        {
            if (isFunctionLabel(l0))
                fnLabel = strncmp(l0, "@___", 4) == 0 ? -1 : i;
            continue;
        }
        int x, y, k = 0;
        int chain[3];
        int nchain = 0;
        int sl;
        if (parseAluLine(l0, "add", true, &x, &y, &sl) && y == sl && x < 16 && y < 16)
        {
            // a doubling, possibly followed by more of the same register
            k = 1;
            chain[nchain++] = i;
            int j = i;
            while (k < 3)
            {
                int j2 = j + 1;
                while (j2 < n)
                {
                    const char *lj = *text->getChildAtPos(j2);
                    if (lj != NULL && !(lj[0] == ' ' && lj[1] == 0) && lj[0] != 0)
                        break;
                    j2++;
                }
                if (j2 >= n)
                    break;
                const char *lj = *text->getChildAtPos(j2);
                int a, b, c;
                if (parseAluLine(lj, "add", true, &a, &b, &c) && a == x && b == x && c == x)
                {
                    chain[nchain++] = j2;
                    k++;
                    j = j2;
                }
                else
                    break;
            }
        }
        else if (parseAluLine(l0, "slli", false, &x, &y, &sl) && sl >= 1 && sl <= 3 && x < 16 && y < 16)
        {
            k = sl;
            chain[nchain++] = i;
        }
        else
            continue;
        // the line after the chain: the base add, reading x once
        int t = chain[nchain - 1] + 1;
        while (t < n)
        {
            const char *lt = *text->getChildAtPos(t);
            if (lt != NULL && !(lt[0] == ' ' && lt[1] == 0) && lt[0] != 0)
                break;
            t++;
        }
        if (t >= n)
            continue;
        const char *lt = *text->getChildAtPos(t);
        int z, p, q;
        if (!parseAluLine(lt, "add", true, &z, &p, &q) || z >= 16)
            continue;
        int base;
        if (p == x && q != x)
            base = q;
        else if (q == x && p != x)
            base = p;
        else
            continue;
        // z == x: the addx itself redefines x, so what follows reads the
        // new value and the old one needs no liveness check
        if (z != x && readsBeforeWrites(text, t + 1, x) &&
            !deadAfterLine(text, t, x, fnLabel, &flow, &flowOf, &flowOk))
            continue;
        for (int c = 0; c < nchain; c++)
            text->replaceText(chain[c], " ");
        text->replaceText(t, string_format("addx%d a%d,a%d,a%d", 1 << k, z, y, base));
    }
    if (flowOf >= 0 && flowOk)
        freeFlow(&flow);
}

// ---- a value worked out twice ----
//
// `a[i] = (a[i] >> 1) & m` works out the element's address for the store,
// then again for the load:
//
//     addx2 a13,a2,a7              addx2 a13,a2,a7
//     addx2 a15,a2,a7      ->      l16ui a15,a13,0
//     l16ui a15,a15,0
//
// The second of two identical sums in a straight run -- no label, branch
// or call between them, neither the first result nor the operands written
// -- becomes a copy of the first, which tidyFunction() then folds into
// the lines reading it (or leaves: a copy costs what the sum did). After
// foldAddressScales(), which makes the addx the two lines share.
static uint32_t mayWrite(const char *l);

void shareRepeatedValues(Text *text)
{
    static const char *const sums[] = {"addx2", "addx4", "addx8", "add", "sub"};
    const int window = 10; // lines looked at after a sum
    int i = 0;
    while (i < text->size())
    {
        const char *l = *text->getChildAtPos(i);
        if (l == NULL || l[0] != '@' || !isFunctionLabel(l) || strncmp(l, "@___", 4) == 0)
        {
            i++;
            continue;
        }
        int end = i + 1;
        while (end < text->size())
        {
            const char *e = *text->getChildAtPos(end);
            if (e != NULL && e[0] == '@' && isFunctionLabel(e))
                break;
            end++;
        }
        int copies = 0;
        for (int p = i + 1; p < end; p++)
        {
            const char *lp = *text->getChildAtPos(p);
            if (lp == NULL || (lp[0] != 'a' && lp[0] != 's'))
                continue;
            const char *op = NULL;
            int d = 0, s1 = 0, s2 = 0;
            for (size_t k = 0; k < sizeof(sums) / sizeof(sums[0]) && op == NULL; k++)
                if (parseAluLine(lp, sums[k], true, &d, &s1, &s2))
                    op = sums[k];
            if (op == NULL || d == s1 || d == s2 || d > 15 || s1 > 15 || s2 > 15 || d < 2)
                continue;
            const uint32_t held = (1u << d) | (1u << s1) | (1u << s2);
            int seen = 0;
            for (int q = p + 1; q < end && seen < window; q++)
            {
                const char *lq = *text->getChildAtPos(q);
                if (lq == NULL || lq[0] == 0 || (lq[0] == ' ' && lq[1] == 0))
                    continue;
                seen++;
                if (strchr(lq, ':') != NULL || lq[0] == 'b' || lq[0] == 'j' || isCallLine(lq) ||
                    strncmp(lq, "ret", 3) == 0 || strncmp(lq, "loop", 4) == 0)
                    break;
                int e, t1, t2;
                if (parseAluLine(lq, op, true, &e, &t1, &t2) && t1 == s1 && t2 == s2 && e > 1 && e <= 15)
                {
                    if (e == d)
                    {
                        text->replaceText(q, " "); // the value is there already
                        continue;
                    }
                    text->replaceText(q, string_format("mov a%d,a%d", e, d));
                    copies++;
                    if (e == s1 || e == s2)
                        break;
                    continue;
                }
                // (every register an instruction this pass does not know
                // names counts as written: a vector load moves its address)
                if (mayWrite(lq) & held)
                    break;
            }
        }
        for (int round = 0; copies > 0 && round < 4; round++)
            if (tidyFunction(text, i + 1, end) == 0)
                break;
        i = end;
    }
}


// ---- load-use scheduling ----
//
// The LX6/LX7 stall a cycle when a load's result feeds the very next
// instruction. When the instruction after that one is independent ALU
// work, sliding it between the load and its user hides the stall:
//
//     l16ui a14,a15,0              l16ui a14,a15,0
//     add   a4,a4,a14      ->      addi  a2,a2,1
//     addi  a2,a2,1                add   a4,a4,a14
//
// The slid line must not touch what the user reads or writes (and the
// user must not read what it writes), must be plain ALU (reordering two
// memory accesses, anything with sar, a branch or a call is out), and
// must not itself read the loaded register, or the stall only moves.
// The swap exchanges the two slots' strings, so the pool's use counts
// are untouched. One cycle per catch, in the loops where the loads are.

static bool isLoadLine(const char *l)
{
    return strncmp(l, "l32i ", 5) == 0 || strncmp(l, "l16ui ", 6) == 0 || strncmp(l, "l16si ", 6) == 0 ||
           strncmp(l, "l8ui ", 5) == 0;
}

static bool isPlainAlu(const char *l)
{
    static const char *ops[] = {"add ",  "addi ", "sub ",  "addx2 ", "addx4 ", "addx8 ", "subx2 ", "subx4 ",
                                "subx8 ", "and ",  "or ",   "xor ",   "movi ",  "mov ",   "movr ",  "slli ",
                                "srli ",  "srai ", "extui ", "neg ",  "abs ",   "mull "};
    for (size_t k = 0; k < sizeof(ops) / sizeof(ops[0]); k++)
        if (strncmp(l, ops[k], strlen(ops[k])) == 0)
            return true;
    return false;
}

static int nextSignificant(Text *text, int from)
{
    for (int i = from; i < text->size(); i++)
    {
        const char *l = *text->getChildAtPos(i);
        if (l != NULL && l[0] != 0 && !(l[0] == ' ' && l[1] == 0))
            return i;
    }
    return -1;
}

void scheduleLoadUse(Text *text)
{
    for (int i = 0; i < text->size(); i++)
    {
        const char *l0 = *text->getChildAtPos(i);
        if (l0 == NULL || !isLoadLine(l0))
            continue;
        uint32_t use0 = 0, def0 = 0;
        registerUseDef(l0, &use0, &def0);
        uint32_t loaded = def0 & 0xFFFF;
        if (loaded == 0)
            continue;
        int i1 = nextSignificant(text, i + 1);
        if (i1 < 0)
            continue;
        const char *l1 = *text->getChildAtPos(i1);
        if (strchr(l1, ':') != NULL || l1[0] == 'b' || l1[0] == 'j' || isCallLine(l1) || strncmp(l1, "retw", 4) == 0)
            continue;
        uint32_t use1 = 0, def1 = 0;
        registerUseDef(l1, &use1, &def1);
        if ((use1 & loaded) == 0)
            continue;   // no stall to hide
        int i2 = nextSignificant(text, i1 + 1);
        if (i2 < 0)
            continue;
        const char *l2 = *text->getChildAtPos(i2);
        if (!isPlainAlu(l2))
            continue;
        uint32_t use2 = 0, def2 = 0;
        registerUseDef(l2, &use2, &def2);
        if (use2 & loaded)
            continue;   // it would stall in the user's place
        if ((def2 & (use1 | def1)) != 0 || (use2 & def1) != 0)
            continue;   // they depend on each other
        char **p1 = text->getChildAtPos(i1);
        char **p2 = text->getChildAtPos(i2);
        char *tmp = *p1;
        *p1 = *p2;
        *p2 = tmp;
        i = i1;   // the user sits at i1 now as ALU; carry on after the load
    }
}

// ---- zero-overhead loops: loop ----
//
// An innermost counted loop as the codegen leaves it,
//
//         j test_L                     <limit lines>
//     L:                               bge a4,a14,L_zol
//         <body>                       sub a14,a14,a4
//     L_continue:                      loop a14,L_zol
//         addi a4,a4,1         ->  L:
//     test_L:                          <body>
//         <limit lines>            L_continue:
//         blt a4,a14,L                 addi a4,a4,1
//                                  L_zol:
//
// becomes an Xtensa zero-overhead loop: the hardware counts the
// iterations (LCOUNT) and jumps back from the end of the body (LEND) to
// its start (LBEG) for nothing, so the limit's reload and the taken
// branch -- 3 to 6 cycles an iteration -- are gone. The counter is still
// incremented: the body and the code after the loop read it as before.
//
// Only where that is exactly the same program:
// - no call in the body: a callee may run a loop of its own, and
//   LBEG/LEND/LCOUNT are not saved across calls;
// - no loop inside it (one LCOUNT), nothing jumps into it from outside
//   but the entry, and nothing inside goes to the test lines;
// - the counter is written by the last addi only, and the limit is the
//   same on every test: its lines read nothing the loop writes, and a
//   load among them (a bound global's value) is a 32-bit one where the
//   loop stores only 8 or 16 bits or none -- the limit lines then run
//   once, before the loop;
// - the registers the limit lines write are not read by the body before
//   it writes them, nor after the loop;
// - the body is short enough for loop's 8-bit offset, counted the way
//   the assembler bounds lines (relaxation included).
// A break (a branch out of the body) leaves LCOUNT as it is: harmless,
// since only the body's own last instruction ends at LEND.

static int zolCount = 0;

// Whether `op` is a store (writes memory, no register).
static bool isStoreOp(const char *op)
{
    return strcmp(op, "s8i") == 0 || strcmp(op, "s16i") == 0 || strcmp(op, "s32i") == 0 || strcmp(op, "ssi") == 0 ||
           strcmp(op, "s32i.n") == 0;
}

// The registers line `l` may write: its first operand for the known
// one-result instructions, none for stores and branches, and every
// register it names for anything else (nothing missed).
static uint32_t mayWrite(const char *l)
{
    char op[16];
    size_t len = strcspn(l, " ");
    if (len == 0 || len >= sizeof(op))
        return 0;
    memcpy(op, l, len);
    op[len] = 0;
    uint32_t use = 0, def = 0;
    registerUseDef(l, &use, &def);
    if (writesFirstOperandOnly(op))
        return def;
    if (isStoreOp(op) || op[0] == 'b' || strcmp(op, "j") == 0 || strcmp(op, "nop") == 0)
        return 0;
    return use | def;
}

// A limit line: something the test can compute once.
static bool isLimitOp(const char *op)
{
    static const char *ops[] = {"movi", "l32r", "movExt", "l32i", "addi", "add", "sub", "mov", "movr", "slli", "srli", "srai", "neg", "mull"};
    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
        if (strcmp(op, ops[i]) == 0)
            return true;
    return false;
}

// Bytes line `l` assembles to at most, counting the 16-bit forms the
// assembler surely picks (asm_parser.cpp's parseOperandesNarrow()): add,
// mov and movr always, addi of -1 or 1..15, movi of -32..95, l32i/s32i
// at 0..60. A label: the nop.n it may get.
static int bodyLineBytes(const char *l)
{
    if (l[0] == 0)
        return 0;
    if (strchr(l, ':') != NULL)
        return 2;
    char buf[160];
    copyLine(buf, sizeof(buf), l);
    char *op, *ops[4];
    int m = splitInstruction(buf, &op, ops);
    if (strcmp(op, "add") == 0 || strcmp(op, "mov") == 0 || strcmp(op, "movr") == 0)
        return 2;
    if (strcmp(op, "addi") == 0 && m == 3)
    {
        int v = atoi(ops[2]);
        return v == -1 || (v >= 1 && v <= 15) ? 2 : 3;
    }
    if (strcmp(op, "movi") == 0 && m == 2)
    {
        int v = atoi(ops[1]);
        return v >= -32 && v <= 95 ? 2 : 3;
    }
    if ((strcmp(op, "l32i") == 0 || strcmp(op, "s32i") == 0) && m == 3)
    {
        int v = atoi(ops[2]);
        return v >= 0 && v <= 60 && v % 4 == 0 ? 2 : 3;
    }
    return 3;
}

// The assembler's upper bound of a line (asm_parser.cpp's
// maxLineBytes()), which decides which branches it relaxes.
static int relaxLineBytes(const char *l)
{
    if (l[0] == 0)
        return 0;
    if (strchr(l, ':') != NULL)
        return 2;
    if (strncmp(l, "callExt", 7) == 0)
        return 6;
    return strncmp(l, "loop", 4) == 0 ? 5 : 3;
}

static void lineOp(const char *l, char *op, size_t n)
{
    size_t len = strcspn(l, " ");
    if (len >= n)
        len = 0;
    memcpy(op, l, len);
    op[len] = 0;
}

// The two shapes zeroOverheadLoop() converts, as found in a function.
struct ZolShape
{
    int k;          // the body's first label (L, or the while's head)
    int entry;      // a `for`: the `j test_L` before L; a `while`: -1
    int lim0, lim1; // the limit lines: lim0..lim1-1
    int test;       // the test branch
    int c;          // the counter's addi, the body's last line
    int b;          // the last line that goes (the branch back, or the j)
    int exitLine;   // the first line after the loop
    bool exitWhen;  // the test exits (bge...: a while) or loops (blt...: a for)
    bool inclusive; // a for's `i <= lim`: bge lim,i,L (the limit first)
};

// `for`: j test_L / L: body / addi / test_L: limit lines / blt aI,aLim,L
// (or bge aLim,aI,L for `i <= lim`)
static bool zolFor(LineFlow *f, int b, ZolShape *z)
{
    int k = f->target[b];
    char bop[8];
    lineOp(f->line[b], bop, sizeof(bop));
    bool inclusive = strcmp(bop, "bge") == 0 || strcmp(bop, "bgeu") == 0;
    if (k < 0 || k >= b ||
        (strcmp(bop, "blt") != 0 && strcmp(bop, "bltu") != 0 && strcmp(bop, "blti") != 0 &&
         strcmp(bop, "bltui") != 0 && !inclusive))
        return false;
    int p = k - 1;
    while (p >= 0 && f->line[p][0] == 0)
        p--;
    if (p < 0 || strncmp(f->line[p], "j ", 2) != 0)
        return false;
    int t = f->target[p];
    if (t <= k || t >= b || strchr(f->line[t], ':') == NULL)
        return false;
    int c = t - 1;
    while (c > k && (f->line[c][0] == 0 || strchr(f->line[c], ':') != NULL))
        c--;
    z->k = k;
    z->entry = p;
    z->lim0 = t + 1;
    z->lim1 = b;
    z->test = b;
    z->c = c;
    z->b = b;
    z->exitLine = b + 1;
    z->exitWhen = false;
    z->inclusive = inclusive;
    return c > k;
}

// `while`: H: limit lines / bge aI,aLim,E / body / addi / j H / E:
static bool zolWhile(LineFlow *f, int b, ZolShape *z)
{
    int k = f->target[b];
    if (k < 0 || k >= b || strncmp(f->line[b], "j ", 2) != 0)
        return false;
    // entered by falling in only
    int p = k - 1;
    while (p >= 0 && (f->line[p][0] == 0 || strchr(f->line[p], ':') != NULL))
        p--;
    if (p < 0 || !f->falls[p] || f->target[p] >= 0)
        return false;
    int h = k;
    while (h < b && (f->line[h][0] == 0 || strchr(f->line[h], ':') != NULL))
        h++;
    int tb = h;
    while (tb < b && f->line[tb][0] != 'b')
        tb++;
    char bop[8];
    lineOp(f->line[tb], bop, sizeof(bop));
    if (tb >= b || (strcmp(bop, "bge") != 0 && strcmp(bop, "bgeu") != 0 && strcmp(bop, "bgei") != 0 &&
                    strcmp(bop, "bgeui") != 0))
        return false;
    // the test leaves to just after the j
    int e = b + 1;
    while (e < f->n && f->line[e][0] == 0)
        e++;
    if (f->target[tb] < e)
        return false;
    for (int q = e; q < f->target[tb]; q++)
        if (f->line[q][0] != 0 && strchr(f->line[q], ':') == NULL)
            return false;
    int c = b - 1;
    while (c > tb && (f->line[c][0] == 0 || strchr(f->line[c], ':') != NULL))
        c--;
    z->k = k;
    z->entry = -1;
    z->lim0 = h;
    z->lim1 = tb;
    z->test = tb;
    z->c = c;
    z->b = b;
    z->exitLine = b + 1;
    z->exitWhen = true;
    z->inclusive = false;
    return c > tb;
}

// Converts at most one loop of the function at lines start..end-1;
// returns the number of lines it added (0: none converted).
static int zeroOverheadLoop(Text *text, int start, int end)
{
    LineFlow f;
    if (!buildFlow(text, start, end, &f))
        return 0;
    int n = f.n;
    for (int b = 0; b < n; b++)
    {
        ZolShape z;
        if (!zolFor(&f, b, &z) && !zolWhile(&f, b, &z))
            continue;
        int k = z.k, c = z.c;
        char tl[160];
        copyLine(tl, sizeof(tl), f.line[z.test]);
        char *ops[4];
        char *op;
        if (splitInstruction(tl, &op, ops) != 3)
            continue;
        if (z.inclusive)
        {
            // bge aLim,aI: the counter second
            char *x = ops[0];
            ops[0] = ops[1];
            ops[1] = x;
        }
        uint32_t counter = regBitOf(ops[0]);
        if (counter == 0 || counter >= (1u << 16) || counter <= 2)
            continue; // a0..a1 never
        char inc[48];
        snprintf(inc, sizeof(inc), "addi %s,%s,1", ops[0], ops[0]);
        if (strcmp(f.line[c], inc) != 0)
            continue;
        bool imm = op[strlen(op) - 1] == 'i';
        bool isUnsigned = op[strlen(op) - 1] == 'u';
        bool ok = true;
        // the limit lines
        uint32_t limDef = 0, limUse = 0;
        bool limLoad = false;
        for (int i = z.lim0; i < z.lim1 && ok; i++)
        {
            if (f.line[i][0] == 0)
                continue;
            char o[16];
            lineOp(f.line[i], o, sizeof(o));
            if (!isLimitOp(o) || strchr(f.line[i], ':') != NULL)
                ok = false;
            if (strcmp(o, "l32i") == 0)
                limLoad = true;
            limUse |= f.use[i] & ~limDef;
            limDef |= f.def[i];
        }
        if (!ok || (limUse & counter) != 0 || (limDef & counter) != 0)
            continue;
        // the body: from the first line after the test (a while) or after
        // L (a for) up to the counter's addi at c
        int body0 = z.exitWhen ? z.test + 1 : k + 1;
        uint32_t bodyWrites = 0;
        int bytes = 0;
        bool stores32 = false;
        for (int i = body0; i <= c && ok; i++)
        {
            const char *l = f.line[i];
            if (l[0] == 0)
                continue;
            if (strchr(l, ':') != NULL)
            {
                bytes += 2;
                continue;
            }
            char o[16];
            lineOp(l, o, sizeof(o));
            if (isCallLine(l) || strncmp(l, "call", 4) == 0 || strncmp(l, "loop", 4) == 0 ||
                strncmp(l, "retw", 4) == 0 || strncmp(l, "entry", 5) == 0)
                ok = false;
            // no loop inside, and nothing goes back to the head or the
            // test (a `continue` of a while), or to the test lines of a for
            if (f.target[i] >= 0 && f.target[i] <= i)
                ok = false;
            if (f.target[i] > c && f.target[i] <= z.b)
                ok = false;
            // (the frame, through a1, holds no global)
            if ((strcmp(o, "s32i") == 0 || strcmp(o, "s32i.n") == 0 || strcmp(o, "ssi") == 0) &&
                strstr(l, ",a1,") == NULL)
                stores32 = true;
            if (i < c)
                bodyWrites |= mayWrite(l);
            bytes += bodyLineBytes(l);
            // a branch the assembler may relax gains a j and a label
            if (o[0] == 'b' && f.target[i] >= 0)
            {
                int lo = i < f.target[i] ? i : f.target[i], hi = i < f.target[i] ? f.target[i] : i, d = 0;
                for (int q = lo; q < hi; q++)
                    d += relaxLineBytes(f.line[q]);
                if (d + 12 + 40 >= 128) // with room for other relaxations
                    bytes += 5;
            }
        }
        if (!ok || (bodyWrites & counter) != 0 || (limUse & (bodyWrites | counter)) != 0 || bytes > 240 ||
            (limLoad && stores32))
            continue;
        // nothing else enters the loop
        for (int i = 0; i < n && ok; i++)
            if ((i < k || i > z.b) && i != z.entry && f.target[i] > k && f.target[i] <= z.b)
                ok = false;
        for (int i = 0; i < n && ok; i++)
            if ((i < k || i > z.b) && i != z.entry && f.target[i] == k)
                ok = false;
        if (!ok)
            continue;
        // the limit lines' registers: not read by the body before it
        // writes them, nor after the loop
        if (limDef != 0 && ((f.liveIn[body0] & limDef) != 0 ||
                            (z.exitLine < n && (f.liveIn[z.exitLine] & limDef) != 0) ||
                            (z.exitWhen && (f.liveIn[f.target[z.test]] & limDef) != 0)))
            continue;
        // the count: into the limit register when it is the limit lines'
        // own (dead in the body), else a register free where the body starts
        int cnt = -1;
        uint32_t limBit = imm ? 0 : regBitOf(ops[1]);
        if (limBit != 0 && (limDef & limBit) != 0)
            cnt = __builtin_ctz(limBit);
        else
            for (int r = 15; r >= 2 && cnt < 0; r--)
            {
                uint32_t bit = 1u << r;
                if (bit == counter || bit == limBit || (f.liveIn[body0] & bit) != 0 || (limUse & bit) != 0)
                    continue;
                cnt = r;
            }
        if (cnt < 0)
            continue;
        char label[32];
        snprintf(label, sizeof(label), "label_zol_%d", zolCount++);
        char guard[96], count1[64], count2[64], count3[64], loopLine[64];
        count1[0] = 0;
        count3[0] = 0;
        if (imm)
        {
            static const int b4const[16] = {-1, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 16, 32, 64, 128, 256};
            int idx = atoi(ops[1]);
            if (idx < 0 || idx > 15)
                continue;
            snprintf(guard, sizeof(guard), "%s %s,%s,%s", strchr(op, 'u') != NULL ? "bgeui" : "bgei", ops[0], ops[1], label);
            snprintf(count1, sizeof(count1), "movi a%d,%d", cnt, b4const[idx]);
            snprintf(count2, sizeof(count2), "sub a%d,a%d,%s", cnt, cnt, ops[0]);
        }
        else if (z.inclusive)
        {
            // i <= lim: none when lim < i, else lim - i + 1 (2^32 for the
            // whole range, which loop's 0 is; C's would never end)
            snprintf(guard, sizeof(guard), "%s %s,%s,%s", isUnsigned ? "bltu" : "blt", ops[1], ops[0], label);
            snprintf(count2, sizeof(count2), "sub a%d,%s,%s", cnt, ops[1], ops[0]);
            snprintf(count3, sizeof(count3), "addi a%d,a%d,1", cnt, cnt);
        }
        else
        {
            snprintf(guard, sizeof(guard), "%s %s,%s,%s", isUnsigned ? "bgeu" : "bge", ops[0], ops[1], label);
            snprintf(count2, sizeof(count2), "sub a%d,%s,%s", cnt, ops[1], ops[0]);
        }
        snprintf(loopLine, sizeof(loopLine), "loop a%d,%s", cnt, label);
        // f.line points into the text: copies of the limit lines first
        int nlim = 0;
        char *lim[32];
        for (int i = z.lim0; i < z.lim1 && nlim < 32; i++)
            if (f.line[i][0] != 0)
                lim[nlim++] = strdup(f.line[i]);
        if (nlim == 32)
        {
            for (int i = 0; i < nlim; i++)
                free(lim[i]);
            continue;
        }
        int entry = z.entry, lim0 = z.lim0, test = z.test, zb = z.b;
        bool isWhile = z.exitWhen;
        freeFlow(&f);
        char labelLine[40];
        snprintf(labelLine, sizeof(labelLine), "%s:", label);
        int at;
        if (!isWhile)
        {
            // the test label, the limit lines and the branch go; the
            // loop's end takes the test label's place
            int t = lim0 - 1;
            for (int i = t + 1; i <= zb; i++)
                text->replaceText(start + i, " ");
            text->replaceText(start + t, (const char *)labelLine);
            at = start + entry; // the entry jump: replaced below
        }
        else
        {
            // the limit lines and the test go from the head, the j back
            // becomes the loop's end
            for (int i = lim0; i <= test; i++)
                text->replaceText(start + i, " ");
            text->replaceText(start + zb, (const char *)labelLine);
            // before the head: a line to replace (blank)
            text->addAfter(start + k - 1, strdup(" "));
            at = start + k;
        }
        // that line becomes the limit lines, the guard, the count and the
        // loop (the Text takes the strings over)
        int added = isWhile ? 1 : 0;
        if (nlim > 0)
        {
            text->replaceText(at, lim[0]);
            for (int i = 1; i < nlim; i++)
            {
                text->addAfter(at++, lim[i]);
                added++;
            }
            text->addAfter(at++, strdup(guard));
            added++;
        }
        else
            text->replaceText(at, (const char *)guard);
        if (count1[0] != 0)
        {
            text->addAfter(at++, strdup(count1));
            added++;
        }
        text->addAfter(at++, strdup(count2));
        if (count3[0] != 0)
        {
            text->addAfter(at++, strdup(count3));
            added++;
        }
        text->addAfter(at++, strdup(loopLine));
        added += 2;
        return added;
    }
    freeFlow(&f);
    return 0;
}

void zeroOverheadLoops(Text *text)
{
    char line[160];
    int i = 0;
    while (i < text->size())
    {
        trimmedLine(*text->getChildAtPos(i), line, sizeof(line));
        if (!isFunctionLabel(line) || strncmp(line, "@___", 4) == 0)
        {
            i++;
            continue;
        }
        int end = i + 1;
        while (end < text->size())
        {
            trimmedLine(*text->getChildAtPos(end), line, sizeof(line));
            if (isFunctionLabel(line))
                break;
            end++;
        }
        for (int guard = 0; guard < 64; guard++)
        {
            int added = zeroOverheadLoop(text, i + 1, end);
            if (added == 0)
                break;
            end += added;
        }
        i = end;
    }
}

// `l8si aD,aS,n` (an int8_t load): the chip has no such instruction, it is
// `l8ui aD,aS,n` and `sext aD,aD,7`.
void lowerSignedByteLoads(Text *text)
{
    for (int i = 0; i < text->size(); i++)
    {
        const char *l = *text->getChildAtPos(i);
        while (*l == ' ')
            l++;
        if (strncmp(l, "l8si ", 5) != 0)
            continue;
        int reg = atoi(l + 6);
        char *load = string_format("l8ui %s", l + 5);
        text->replaceText(i, (const char *)load);
        free(load);
        text->addAfter(i, string_format("sext a%d,a%d,7", reg, reg));
        i++;
    }
    text->end();
}
