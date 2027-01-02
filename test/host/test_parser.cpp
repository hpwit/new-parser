// Host-side test harness for the ESPLiveScript2 parser/compiler.
//
// Compiles the parser sources directly (no Arduino/ESP-IDF dependency) and
// feeds them script strings, checking the resulting error code. Each test
// runs in its own forked process so a compiler crash on one script doesn't
// take down the rest of the suite -- it's reported as CRASH instead.
//
// Build/run with `make run` in this directory.
#include "script_net.h"
#include "runtime_functions.h"
#include "script_ui.h"
#include "shader.h"
#include "vector_builtins.h"
#include <string>
#include <array>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <sys/wait.h>
#include <unistd.h>

#include "parser.h"
#include "compiler_error.h"
#include "binding.h"
#include "optimize.h"
#include "mini_xtensa.h"
#include "asm_parser.h"
#include "asm_execute.h"
#include "asm_serialize.h"
#include "arguments.h"
#include "json_binding.h"
#include "script_executable.h"
#include "vectorize.h"

struct TestCase
{
    const char *name;
    const char *script;
    int expectedError;          // noError (0) if the script should parse cleanly
    const char *mustContainAsm; // optional substring expected in generated code, or NULL
    bool knownCrash;            // documents a known compiler crash (see comment at call site)
};

static int passed = 0;
static int failed = 0;
static int knownCrashes = 0;

static bool textContains(Text &t, const char *needle)
{
    for (int i = 0; i < t.size(); i++)
    {
        if (strstr(t.getText(i), needle) != NULL)
            return true;
    }
    return false;
}

// Runs in the child process. Never returns.
static void runInChild(const TestCase &tc)
{
    Parser p;
    p.clean();
    content.clear();
    header.clear();
    footer.clear();

    Script s;
    char *buf = strdup(tc.script);
    s.addContent(buf);
    s.init();

    p.parse(&s, &__allTokens);

    bool ok = (Error.error == tc.expectedError);
    if (ok && tc.mustContainAsm != NULL)
    {
        ok = textContains(content, tc.mustContainAsm) ||
             textContains(header, tc.mustContainAsm) ||
             textContains(footer, tc.mustContainAsm);
        if (!ok)
            printf("       expected generated asm to contain \"%s\"\n", tc.mustContainAsm);
    }

    if (!ok && Error.error)
        display_error(&Error);

    _exit(ok ? 0 : 1);
}

static void runTest(const TestCase &tc)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
        runInChild(tc);

    int status = 0;
    waitpid(pid, &status, 0);

    if (WIFSIGNALED(status))
    {
        if (tc.knownCrash)
        {
            knownCrashes++;
            printf("[XFAIL] %s (known crash, signal %d - see comment at test site)\n",
                   tc.name, WTERMSIG(status));
        }
        else
        {
            failed++;
            printf("[CRASH] %s (signal %d)\n", tc.name, WTERMSIG(status));
        }
        return;
    }

    bool childOk = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (tc.knownCrash && childOk)
    {
        // The bug this test documents seems to be fixed - flip knownCrash to
        // false and let the test assert normally.
        failed++;
        printf("[FAIL] %s (marked knownCrash but it now parses cleanly - update the test)\n", tc.name);
        return;
    }

    if (childOk)
    {
        passed++;
        printf("[PASS] %s\n", tc.name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s (expected error %d: \"%s\")\n",
               tc.name, tc.expectedError, error_messages[tc.expectedError]);
    }
}

// Registers the host bindings used by the "bouncing balls" effect script
// below. Bindings live in the global binded_assets vect and are visible to
// every test that runs after this, so it only needs to happen once.
static void registerBallEffectBindings()
{
    bindFunction((char *)"uint32_t", (char *)"rand", (char *)"uint32_t", NULL);
    bindFunction((char *)"void", (char *)"setPixel", (char *)"int,int,int", NULL);
    bindFunction((char *)"void", (char *)"clear", NULL, NULL);
    bindFunction((char *)"void", (char *)"show", NULL, NULL);
    bindFunction((char *)"void", (char *)"printfln", (char *)"char*,Args", NULL);
}

// A realistic effect script: struct with a constructor and two member
// functions, nested for loops, +=, the ^ (power) operator, an array of
// structs, and five host-bound calls (rand/setPixel/clear/show/printfln)
// used with no `external` declaration in the script -- they're resolved
// purely from registerBallEffectBindings() above.
//
// Note: `true` is not a language keyword here -- like the original
// examples/test.ino, the script must #define it itself.
static const char *ballEffectScript = R"SCRIPT(
#define max_nb_balls 20
#define rmax 8
#define rmin 8
#define width 384
#define height 168
#define true 1

struct ball
{
   float vx, vy, xc, yc, r;
   int color;
   void drawBall()
   {
      int startx = xc - r;
      int r2 = r * r;
      int starty = yc - r;
      int _xc = xc;
      int _yc = yc;
      for (int i = startx; i <= _xc; i++)
         for (int j = starty; j <= _yc; j++)
         {
            int distance = (i - xc) ^ 2 + (j - yc) ^ 2;
            if (distance <= r2)
            {
               setPixel(i,j,1);
               setPixel((int)(2 * xc - i),j,1);
               setPixel((int)(2 * xc - i),(int)(2 * yc - j),1);
               setPixel(i,(int)(2 * yc - j),1);
            }
         }
   }
   void updateBall()
   {
      xc += vx;
      yc += vy;
      if (xc >= (width - r - 1))
      {
         xc = width - r - 1;
         vx = -vx;
      }
      if (xc < (r + 1))
      {
         xc = r + 1;
         vx = -vx;
      }
      if (yc >= height - r - 1)
      {
         yc = height - r - 1;
         vy = -vy;
      }
      if (yc < r + 1)
      {
         yc = r + 1;
         vy = -vy;
      }
      drawBall();
   }
   ball()
   {
      vx = rand(300) / 255 + 0.7;
      vy = rand(280) / 255 + 0.5;
      r = (rmax - rmin) * (rand(280) / 180) + rmin;
      xc = width / 2 * (rand(280) / 255 + 0.3) + 15;
      yc = height / 2 * (rand(280) / 255 + 0.3) + 15;
      color = rand(255);
   }
};

ball Balls[max_nb_balls];

void main()
{
   int num = 8;
   if (num > max_nb_balls)
   {
      num = max_nb_balls;
   }
   if (num <= 0)
   {
      num = 1;
   }
   printfln("numberof balls:%d",num);
   uint32_t h;
   while (true)
   {
      clear();
      for (int i = 0; i < num; i++)
         Balls[i].updateBall();
      h++;
      show();
   }
}
)SCRIPT";

// Exercises optimize() directly on a hand-built instruction stream, rather
// than through Parser::parse(), so the three peephole patterns it's
// supposed to catch are checked precisely and independent of whatever the
// codegen happens to emit for a given script.
static void runOptimizeUnitTest()
{
    printf("RUNNING: optimize() peephole patterns\n");
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Text t;
        t.addAfter("movi a3,10");    // 0: kept (first load into a3)
        t.addAfter("movi a3,10");    // 1: redundant reload of a3 -> blanked
        t.addAfter("movi a5,20");    // 2: different register -> kept
        t.addAfter("mov a4,a4");     // 3: no-op self move -> blanked
        t.addAfter("s32i a3,a1,32"); // 4: store -> kept
        t.addAfter("l32i a3,a1,32"); // 5: reload of the register just stored -> blanked
        t.addAfter("l32i a6,a1,32"); // 6: different destination register -> kept

        optimize(&t);

        bool ok = true;
        const char *expected[] = {
            "movi a3,10",
            " ",
            "movi a5,20",
            " ",
            "s32i a3,a1,32",
            " ",
            "l32i a6,a1,32",
        };
        for (int i = 0; i < 7; i++)
        {
            char *got = *t.getChildAtPos(i);
            if (got == NULL || strcmp(got, expected[i]) != 0)
            {
                printf("       line %d: expected \"%s\", got \"%s\"\n", i, expected[i], got ? got : "(null)");
                ok = false;
            }
        }

        // A reload is only redundant while its base register still holds
        // the same address. Reduced from examples/GameOfLife's
        // `line1[i + 1] + line1[i]`: both loads are the same text, but a5
        // is re-derived in between. Checked for both reload passes
        // (optimize() tracks a3..a10, optimizeSpeed() a11..a15).
        Text r;
        r.addAfter("l8ui a14,a5,0"); // 0: kept
        r.addAfter("l8ui a14,a5,0"); // 1: same base value -> blanked
        r.addAfter("add a5,a5,a4");  // 2: base rewritten
        r.addAfter("l8ui a14,a5,0"); // 3: different address -> kept
        r.addAfter("l8ui a6,a5,0");  // 4: kept
        r.addAfter("addi a5,a5,1");  // 5: base rewritten
        r.addAfter("l8ui a6,a5,0");  // 6: different address -> kept
        r.addAfter("l32i a7,a7,0");  // 7: kept
        r.addAfter("l32i a7,a7,0");  // 8: second dereference -> kept

        optimize(&r);
        optimizeSpeed(&r);

        const char *expectedReload[] = {
            "l8ui a14,a5,0",
            " ",
            "add a5,a5,a4",
            "l8ui a14,a5,0",
            "l8ui a6,a5,0",
            "addi a5,a5,1",
            "l8ui a6,a5,0",
            "l32i a7,a7,0",
            "l32i a7,a7,0",
        };
        for (int i = 0; i < 9; i++)
        {
            char *got = *r.getChildAtPos(i);
            if (got == NULL || strcmp(got, expectedReload[i]) != 0)
            {
                printf("       reload line %d: expected \"%s\", got \"%s\"\n", i, expectedReload[i], got ? got : "(null)");
                ok = false;
            }
        }

        // Copy propagation must keep a copy that is read again after the
        // use it rewrote. Shape of a safe_mode check: the index copied
        // into a15 is compared (that use is rewritten to read a2), then
        // read again on both paths after it. The `movr` has to stay.
        Text k;
        k.addAfter("movr a15,a2");
        k.addAfter("bltu a15,a6,__test_safe_1");
        k.addAfter("mov a12,a15");
        k.addAfter("callExt a8,@_safeModeError(char*|num|num|num)");
        k.addAfter("retw.n");
        k.addAfter("__test_safe_1:");
        k.addAfter("add a15,a15,a15");
        optimize(&k);
        if (strcmp(*k.getChildAtPos(0), "movr a15,a2") != 0)
        {
            printf("       copy line 0: expected \"movr a15,a2\" to be kept, got \"%s\"\n", *k.getChildAtPos(0));
            ok = false;
        }

        // preserveAcrossCalls(): a15 holds a value across the first call
        // (read by the `add` after it) and has to survive it; around the
        // second call nothing is live (a15 is rewritten before being
        // read, a10 is the return register).
        //
        // In @_f a3..a7 all appear, so there is no spare window register
        // and a15 is saved to a frame slot. The slot goes where the
        // frame's reserved top 32 bytes start (96 - 32 = 64) and the frame
        // grows by 8 so that area stays intact. The read at offset 100 is
        // past the old frame size (an argument in the caller's frame) and
        // has to move with it.
        //
        // In @_h nothing names a3, so a15's whole life (movi .. add) is
        // renamed into a3 instead: no slot, no frame growth, no copies.
        Text c;
        c.addAfter("@_f():");
        c.addAfter("entry a1,96");
        c.addAfter("l32i a14,a1,100");
        c.addAfter("s32i a14,a1,60");
        c.addAfter("s32i a3,a1,0");
        c.addAfter("s32i a4,a1,4");
        c.addAfter("s32i a5,a1,8");
        c.addAfter("s32i a6,a1,12");
        c.addAfter("s32i a7,a1,16");
        c.addAfter("movi a15,20");
        c.addAfter("movi a10,200");
        c.addAfter("callExt a8,@_rand(num)");
        c.addAfter("add a15,a15,a10");
        c.addAfter("s32i a15,a1,56");
        c.addAfter("callExt a8,@_show()");
        c.addAfter("mov a15,a10");
        c.addAfter("retw.n");
        c.addAfter("@_h():");
        c.addAfter("entry a1,96");
        c.addAfter("movi a15,20");
        c.addAfter("movi a10,200");
        c.addAfter("callExt a8,@_rand(num)");
        c.addAfter("add a15,a15,a10");
        c.addAfter("s32i a15,a1,56");
        c.addAfter("callExt a8,@_show()");
        c.addAfter("mov a2,a10");
        c.addAfter("retw.n");
        c.addAfter("@_g():");
        c.addAfter("entry a1,80");
        c.addAfter("callExt a8,@_show()");
        c.addAfter("retw.n");

        preserveAcrossCalls(&c);

        const char *expectedCalls[] = {
            "@_f():",
            "entry a1,104",
            "l32i a14,a1,108",
            "s32i a14,a1,60",
            "s32i a3,a1,0",
            "s32i a4,a1,4",
            "s32i a5,a1,8",
            "s32i a6,a1,12",
            "s32i a7,a1,16",
            "movi a15,20",
            "movi a10,200",
            "s32i a15,a1,64",
            "callExt a8,@_rand(num)",
            "l32i a15,a1,64",
            "add a15,a15,a10",
            "s32i a15,a1,56",
            "callExt a8,@_show()",
            "mov a15,a10",
            "retw.n",
            "@_h():",
            "entry a1,96",
            "movi a3,20",
            "movi a10,200",
            "callExt a8,@_rand(num)",
            "add a15,a3,a10",
            "s32i a15,a1,56",
            "callExt a8,@_show()",
            "mov a2,a10",
            "retw.n",
            "@_g():",
            "entry a1,80",
            "callExt a8,@_show()",
            "retw.n",
        };
        const int nExpected = (int)(sizeof(expectedCalls) / sizeof(expectedCalls[0]));
        if (c.size() != nExpected)
        {
            printf("       preserveAcrossCalls: expected %d lines, got %d\n", nExpected, c.size());
            ok = false;
        }
        for (int i = 0; i < nExpected && i < c.size(); i++)
        {
            char *got = *c.getChildAtPos(i);
            if (got == NULL || strcmp(got, expectedCalls[i]) != 0)
            {
                printf("       call line %d: expected \"%s\", got \"%s\"\n", i, expectedCalls[i], got ? got : "(null)");
                ok = false;
            }
        }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] optimize() peephole patterns (signal %d)\n", WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] optimize() peephole patterns\n");
    }
    else
    {
        failed++;
        printf("[FAIL] optimize() peephole patterns\n");
    }
}

static vect<char *> snapshotText(Text &t)
{
    vect<char *> snap;
    for (int i = 0; i < t.size(); i++)
        snap.push_back(string_format("%s", t.getText(i)));
    return snap;
}

// Compiles `script` up through codegen, snapshots the *unoptimized* content
// buffer, runs optimize() on the live buffer to get the optimized version,
// then interprets both with MiniXtensa (see mini_xtensa.h) and checks they
// leave identical final memory state -- i.e. optimize() didn't change what
// the program computes. Restricted to single-function, call-free, float-
// free scripts (see mini_xtensa.h for why); MiniXtensa itself refuses to
// "guess" on anything outside its supported subset, so a script this
// doesn't apply to fails loudly (as an interpretation error) rather than
// silently reporting a false pass.
static void runEquivalenceTest(const char *name, const char *script)
{
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(script);
        s.addContent(buf);
        s.init();

        p._tks = &__allTokens;
        p._tks->tokenize(&s, true, true, 1);
        p.parseProgram();
        if (Error.error)
        {
            printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
            _exit(1);
        }
        buildParents(&program);
        program.visitNode();

        vect<char *> before = snapshotText(content);
        optimize(&content);
        vect<char *> after = snapshotText(content);

        const char *err1 = NULL, *err2 = NULL;
        MiniXtensa vmBefore, vmAfter;
        bool ok1 = vmBefore.run(before, &err1);
        bool ok2 = vmAfter.run(after, &err2);

        bool ok = true;
        if (!ok1)
        {
            printf("       could not interpret unoptimized output (unsupported: %s)\n", err1 ? err1 : "?");
            ok = false;
        }
        if (!ok2)
        {
            printf("       could not interpret optimized output (unsupported: %s)\n", err2 ? err2 : "?");
            ok = false;
        }
        if (ok1 && ok2 && memcmp(vmBefore.mem, vmAfter.mem, MiniXtensa::kMemSize) != 0)
        {
            printf("       final memory state differs between unoptimized and optimized runs\n");
            ok = false;
        }

        before.empty();
        after.empty();
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Compiles `script` through the normal pipeline (parse -> codegen ->
// optimize, same as Parser::parse()), interprets the result with
// MiniXtensa, and checks the 32-bit value at `memOffset` (an a1-relative
// stack offset, found by inspecting the generated assembly -- see the
// script's own comment for how) equals `expected`. Unlike
// runEquivalenceTest (which only checks optimized == unoptimized without
// knowing what either should compute), this checks the compiler produced
// the mathematically correct answer.
static void runCorrectnessTest(const char *name, const char *script, int memOffset, int32_t expected)
{
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();
        promoteFrameSlotsEnabled = false; // the result is read from its frame slot

        Script s;
        char *buf = strdup(script);
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        bool ok = true;
        if (Error.error)
        {
            printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
            ok = false;
        }
        else
        {
            vect<char *> lines = snapshotText(content);
            const char *err = NULL;
            MiniXtensa vm;
            if (!vm.run(lines, &err))
            {
                printf("       could not interpret (unsupported: %s)\n", err ? err : "?");
                ok = false;
            }
            else
            {
                int32_t got = *(int32_t *)(vm.mem + memOffset);
                if (got != expected)
                {
                    printf("       expected %d at offset %d, got %d\n", expected, memOffset, got);
                    ok = false;
                }
            }
            lines.empty();
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Compiles a script all the way through to real Xtensa machine code via
// createBinary() (src/asm_parser.cpp) and checks it actually produced
// something real. Every script starts with a jump table -- reserved,
// zeroed 4-byte slots for the runtime loader to patch (at minimum the 3
// built-in handle/execaddr/sync slots, plus one per declared function and
// one per external reference) -- followed by the first function's
// "entry a1,N" (see visitnode.cpp). bin_entry's low byte is always 0x36
// regardless of the frame size N, so this looks for the first 0x36 byte,
// confirms everything before it is a zeroed reservation slot (proving
// addInstr's jump-table bookkeeping is consistent), and confirms it lands
// on a 4-byte boundary at or past the mandatory 3-slot prefix.
static void runGenerateBinaryTest(const char *name, const char *script)
{
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(script);
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        if (Error.error)
        {
            printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
            _exit(1);
        }

        Binary bin = createBinary(&footer, &header, &content, false);

        bool ok = true;
        if (bin.error.error)
        {
            printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
            ok = false;
        }
        else if (bin.binary_data == NULL || bin.instruction_size == 0)
        {
            printf("       no binary data produced\n");
            ok = false;
        }
        else
        {
            int entryOffset = -1;
            for (int i = 0; i < bin.instruction_size && i < 128; i++)
            {
                if (bin.binary_data[i] == 0x36)
                {
                    entryOffset = i;
                    break;
                }
            }
            if (entryOffset < 4 || entryOffset % 4 != 0)
            {
                printf("       no plausible entry opcode found in the jump-table-prefixed instruction stream\n");
                ok = false;
            }
            else
            {
                for (int i = 0; i < entryOffset; i++)
                {
                    if (bin.binary_data[i] != 0x00)
                    {
                        printf("       reserved jump-table slot at offset %d is not zeroed (0x%02x)\n", i, bin.binary_data[i]);
                        ok = false;
                        break;
                    }
                }
            }
            if (ok)
                printf("       entry at offset %d, %d bytes of instructions, %d bytes of relocation header\n",
                       entryOffset, bin.instruction_size, bin.function_size);
        }

        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

#include "fixtures/pie_vectors.h"

// The S3's PIE instructions (src/asm_pie.h): every line of pieVectors in
// one __ASM__ function, compiled the whole way, must come out as GNU as
// encoded it, in that order -- the encodings, and also nothing in between
// (the optimizer never sees an __ASM__ body) touching the ee.* lines.
// Then the operand checks: out of range, misaligned, wrong register kind.
static void runPieTest()
{
    const char *name = "PIE instructions: ee.* encodings match GNU as";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        int n = sizeof(pieVectors) / sizeof(pieVectors[0]);
        std::string script = "__ASM__ void vec(){\"entry a1,32\"";
        for (int i = 0; i < n; i++)
            script += std::string("\"") + pieVectors[i].line + "\"";
        script += "\"retw.n\"} void main(){}";
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();
        Script s;
        s.addContent(strdup(script.c_str()));
        s.init();
        p.parse(&s, &__allTokens);
        if (Error.error)
        {
            printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
            fflush(stdout), _exit(1);
        }
        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error)
        {
            printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
            fflush(stdout), _exit(1);
        }
        // (an instruction is 3 bytes, or 4: the FFT's that compute and load or store at once)
        std::string want;
        int fours = 0;
        for (int i = 0; i < n; i++)
        {
            for (int b = 0; b < pieVectors[i].size; b++)
                want += (char)(pieVectors[i].code >> (8 * b) & 0xff);
            fours += pieVectors[i].size == 4;
        }
        std::string got((const char *)bin.binary_data, bin.instruction_size);
        size_t at = got.find(want);
        if (at == std::string::npos)
        {
            // where the first line is, then the first difference
            std::string first = want.substr(0, pieVectors[0].size);
            size_t f = got.find(first);
            size_t done = 0;
            for (int i = 0; f != std::string::npos && i < n; i++)
            {
                const int size = pieVectors[i].size;
                if (got.compare(f + done, size, want, done, size) != 0)
                {
                    uint32_t code = 0;
                    for (int b = 0; b < size && f + done + b < got.size(); b++)
                        code |= (uint32_t)(uint8_t)got[f + done + b] << (8 * b);
                    printf("       %s: got %0*x, GNU as %0*x\n", pieVectors[i].line, size * 2, code, size * 2,
                           pieVectors[i].code);
                    break;
                }
                done += size;
            }
            if (f == std::string::npos)
                printf("       the first line's encoding is not in the binary\n");
            fflush(stdout), _exit(1);
        }
        printf("       %d ee.* lines (%d of 4 bytes), %d bytes, as GNU as encodes them\n", n, fours, (int)want.size());
        // refused: each must fail to assemble
        static const char *bad[] = {"ee.vld.128.ip q8,a2,16", "ee.vld.128.ip q0,a2,8", "ee.vld.128.ip q0,a2,2048",
                                    "ee.vadds.s16 q0,q1,a2", "ee.vzip.8 q1,q1", "ee.vldbc.16.ip q0,a2,3",
                                    "ee.vadds.s16 q0,q1", "ee.nosuch q0",
                                    // the FFT's: a selector out of range, two results in one register, an operand missing
                                    "ee.cmul.s16 q1,q2,q3,4", "ee.fft.r2bf.s16 q1,q1,q2,q3,0",
                                    "ee.cmul.s16.ld.incp q4,a3,q4,q2,q3,0", "ee.fft.cmul.s16.st.xp q1,q2,q3,a3,a4,8,1,1",
                                    "ee.fft.ams.s16.ld.incp q1,a3,q2,q2,q4,q5,q6,1", "ee.fft.vst.r32.decp q1,a3"};
        for (unsigned k = 0; k < sizeof(bad) / sizeof(bad[0]); k++)
        {
            Parser p2;
            p2.clean();
            content.clear();
            header.clear();
            footer.clear();
            Script s2;
            std::string sc = std::string("__ASM__ void f(){\"entry a1,32\" \"") + bad[k] + "\" \"retw.n\"} void main(){}";
            s2.addContent(strdup(sc.c_str()));
            s2.init();
            p2.parse(&s2, &__allTokens);
            Binary b2 = createBinary(&footer, &header, &content, false);
            if (!b2.error.error)
            {
                printf("       %s was accepted\n", bad[k]);
                fflush(stdout), _exit(1);
            }
        }
        printf("       %d invalid lines refused\n", (int)(sizeof(bad) / sizeof(bad[0])));
        fflush(stdout), _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// The S3 loop vectorizer (src/vectorize.cpp): which loops it takes. What
// the vector code computes is checked on QEMU's esp32s3 (test/qemu_s3).
static int vectorizedLoops(const char *script, bool *assembled)
{
    Parser p;
    p.clean();
    content.clear();
    header.clear();
    footer.clear();
    Script s;
    s.addContent(strdup(script));
    s.init();
    p.parse(&s, &__allTokens);
    *assembled = false;
    if (Error.error)
        return -1;
    int n = 0;
    for (int i = 0; i < content.size(); i++)
    {
        const char *l = *content.getChildAtPos(i);
        if (l != NULL && (strncmp(l, "call8 @____vec", 14) == 0 || strncmp(l, "call8 @____copy", 15) == 0 ||
                          strncmp(l, "call8 @____fill", 15) == 0))
            n++;
    }
    Binary bin = createBinary(&footer, &header, &content, false);
    *assembled = !bin.error.error;
    return n;
}

static void runVectorizeTest()
{
    const char *name = "S3 loop vectorizer: the loops it takes";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        setLoopVectorize(true);
        const char *gol =
            "uint8_t copy[128, 128]; uint8_t hs[3, 128];"
            "void sumRow(int j, int s){ for (int i = 1; i < 128 - 1; i++) {"
            "  hs[s, i] = copy[j, i - 1] + copy[j, i] + copy[j, i + 1]; } }"
            "void ruleRow(int j, int a, int c, int b){ for (int i = 1; i < 128 - 1; i++) {"
            "  uint8_t n = hs[a, i] + hs[c, i] + hs[b, i];"
            "  copy[j, i] = (n == 3) | ((n == 4) & copy[j, i]); } }"
            "void main(){ sumRow(1, 0); ruleRow(1, 0, 1, 2); }";
        bool ok;
        int n = vectorizedLoops(gol, &ok);
        if (n != 2 || !ok)
        {
            printf("       game of life: %d loops vectorized (2 expected), assembled %d\n", n, ok);
            fflush(stdout), _exit(1);
        }
        // taken too: bounds that are variables, a body without braces, a
        // 16-bit copy
        static const char *yes[] = {
            "uint8_t a[64]; void f(int n){ for (int i = 0; i < n; i++) { a[i] = 1; } } void main(){ f(3); }",
            "uint8_t a[64]; uint8_t b[64]; void f(int x0, int x1){ for (int i = x0 + 1; i < x1 - 1; i++) a[i] = b[i - 1] > 3; } void main(){ f(3, 9); }",
            "uint8_t a[4, 64]; void f(int y, int n){ for (int i = 0; i < n; i++) a[y, i] = a[y, i] + 1; } void main(){ f(1, 9); }",
            "uint16_t a[64]; s_int b[64]; void f(int o, int x0, int x1){ for (int x = x0; x < x1; x++) a[o + x] = b[x + 2]; } void main(){ f(1, 2, 9); }",
            "uint16_t a[64]; uint16_t *pa; void f(int x0, int x1){ uint16_t *src = a; for (int x = x0; x < x1; x++) pa[x] = src[x + 1]; } void main(){ pa = a; f(1, 9); }"};
        for (unsigned k = 0; k < sizeof(yes) / sizeof(yes[0]); k++)
        {
            int m = vectorizedLoops(yes[k], &ok);
            if (m != 1 || !ok)
            {
                printf("       not vectorized (%d) or not assembled (%d): %s\n", m, ok, yes[k]);
                fflush(stdout), _exit(1);
            }
        }
        // not taken: a multiplication, an int array, two stores, the array
        // written read elsewhere, i read as a value, a bound that is not a
        // variable plus a number, a copy within one array
        static const char *no[] = {
            "uint8_t a[64]; uint8_t b[64]; void main(){ for (int i = 0; i < 60; i++) { a[i] = b[i] * 3; } }",
            "int a[64]; uint8_t b[64]; void main(){ for (int i = 0; i < 60; i++) { a[i] = b[i] + 1; } }",
            "uint8_t a[64]; uint8_t b[64]; void main(){ for (int i = 0; i < 60; i++) { a[i] = 1; b[i] = 2; } }",
            "uint8_t a[64]; void main(){ for (int i = 1; i < 60; i++) { a[i] = a[i - 1] + 1; } }",
            "uint8_t a[64]; void main(){ for (int i = 0; i < 60; i++) { a[i] = i; } }",
            "uint8_t a[64]; void f(int n){ for (int i = 0; i < n * 2; i++) { a[i] = 1; } } void main(){ f(3); }",
            "uint16_t a[64]; void f(int n){ for (int x = 0; x < n; x++) a[x] = a[x + 1]; } void main(){ f(3); }",
            "safe_mode\nuint16_t a[64]; uint16_t b[64]; uint8_t e[64]; void f(int n){ for (int x = 0; x < n; x++) a[x] = 5;"
            " for (int x = 0; x < n; x++) b[x] = a[x]; for (int i = 0; i < n; i++) e[i] = 1; } void main(){ f(3); }",
            "safe_mode\nuint16_t b[64]; void f(int n){ for (int x = 0; x < n; x++) b[x] = 5; } void main(){ f(3); }"};
        for (unsigned k = 0; k < sizeof(no) / sizeof(no[0]); k++)
        {
            int m = vectorizedLoops(no[k], &ok);
            if (m != 0 || !ok)
            {
                printf("       vectorized (%d) or not assembled (%d): %s\n", m, ok, no[k]);
                fflush(stdout), _exit(1);
            }
        }
        printf("       2 game of life loops and %d other shapes taken, %d left alone\n", (int)(sizeof(yes) / sizeof(yes[0])),
               (int)(sizeof(no) / sizeof(no[0])));
        fflush(stdout), _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Regression test for the auto-declare/codegen-tree bug described at the
// "bouncing balls effect (struct + host bindings, no external decls)" test
// case above: a call/variable reference resolved only through
// bindFunction()/bindVariable() (no `external` line in the script) used to
// parse fine but silently drop its jump-table header reservation, so
// createBinary() either produced a corrupt binary or createExecutableFromBinary()
// failed to relocate it. Runs the full script (struct with constructor +
// methods, array of structs, 5 host-bound calls, all auto-declared) all the
// way through parse -> createBinary -> createExecutableFromBinary and checks
// every step succeeds -- before the fix this failed 0/1 (createBinary()
// either errored or produced a binary the loader rejected); the underlying
// bug was in src/parser.cpp's parseFunctionCall()/getVariable(), which
// parsed the synthesized declaration into a throwaway scratch NodeToken
// (extra_parser) instead of `program`.
static void runAutoDeclareBinaryTest()
{
    const char *name = "auto-declared (bindFunction()/bindVariable()-only) calls survive createBinary()+createExecutableFromBinary()";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(ballEffectScript);
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        bool ok = true;
        if (Error.error)
        {
            printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
            ok = false;
        }
        else
        {
            Binary bin = createBinary(&footer, &header, &content, false);
            if (bin.error.error)
            {
                printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                ok = false;
            }
            else
            {
                executable exe = createExecutableFromBinary(&bin);
                if (exe.error.error)
                {
                    printf("       loader error: %s\n", exe.error.error_message ? exe.error.error_message : "?");
                    ok = false;
                }
                else if (exe.functions.size() == 0 || exe.start_program == NULL)
                {
                    printf("       loader produced no callable function\n");
                    ok = false;
                }
                else
                {
                    printf("       loaded %d function(s)\n", exe.functions.size());
                }
                freeExecutable(&exe);
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// safe_mode code generation. What the checks *do* at runtime (stop the
// script, report, unwind across script functions) can only be seen by
// running them -- test/qemu_full/SafeModeTest does that on an emulated
// ESP32. This checks the compile-time half: which stores get a check,
// what the header declares, that the result assembles and the error
// handler's slot relocates, and that safe_mode does not leak from one
// compiled script into the next.
static int countLinesContaining(Text &t, const char *needle)
{
    int n = 0;
    for (int i = 0; i < t.size(); i++)
        if (strstr(t.getText(i), needle) != NULL)
            n++;
    return n;
}

// The two lines after `label` in the header, joined, e.g.
// "@_size_buf: .bytes 4 0a 00 00 00".
static bool headerEntryIs(const char *label, const char *bytesLine)
{
    for (int i = 0; i + 1 < header.size(); i++)
        if (strcmp(header.getText(i), label) == 0)
            return strcmp(header.getText(i + 1), bytesLine) == 0;
    return false;
}

static bool compileForTest(const char *script)
{
    Parser p;
    p.clean();
    content.clear();
    header.clear();
    footer.clear();
    Script s;
    s.addContent(strdup(script));
    s.init();
    p.parse(&s, &__allTokens);
    if (Error.error)
    {
        printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
        return false;
    }
    return true;
}

static void runSafeModeTest()
{
    const char *name = "safe_mode: bounds checks on sized arrays only, assembles, relocates, does not leak";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        static uint8_t hostExt[6];
        static uint8_t hostRaw[4];
        bindVariable((char *)"uint8_t", (char *)"ext", (char *)"[]", (void *)hostExt);
        bindVariable((char *)"uint8_t", (char *)"raw", (char *)"[]", (void *)hostRaw);

        bool ok = true;
        const char *safeScript =
            "uint32_t _handle_;\n"
            "safe_mode\n"
            "external uint8_t ext[6];\n"
            "external uint8_t raw[];\n"
            "int buf[10];\n"
            "uint8_t grid[3, 4];\n"
            "uint8_t *p;\n"
            "void main()\n"
            "{\n"
            "   for (int i = 0; i < 10; i++)\n"
            "      buf[i] = i;\n"
            "   grid[2, 3] = 1;\n"
            "   ext[5] = 2;\n"
            "   raw[1] = 3;\n"
            "   p[1] = 4;\n"
            "}\n";
        if (!compileForTest(safeScript))
            ok = false;
        else
        {
            // One check per store into buf, grid and ext; none for the
            // unsized external `raw[]` or the pointer `p`.
            int checks = countLinesContaining(content, "bltu ");
            if (checks != 3)
            {
                printf("       expected 3 bounds checks, found %d\n", checks);
                ok = false;
            }
            // (buf's check is in a loop: its name may be loaded once
            // before it, into a register other than a10)
            const char *expectedChecks[] = {",@_name_buf", "l32r a10,@_name_grid", "l32r a10,@_name_ext",
                                            "callExt a8,@_safeModeError(char*|num|num|num)", "l32r a13,@__handle_"};
            for (int i = 0; i < 5; i++)
                if (!textContains(content, expectedChecks[i]))
                {
                    printf("       missing \"%s\" in the code\n", expectedChecks[i]);
                    ok = false;
                }
            if (!headerEntryIs("@_size_buf:", ".bytes 4 0a 00 00 00") ||
                !headerEntryIs("@_size_grid:", ".bytes 4 0c 00 00 00") ||
                !headerEntryIs("@_size_ext:", ".bytes 4 06 00 00 00") ||
                !headerEntryIs("@_name_buf:", ".bytes 4 62 75 66 00"))
            {
                printf("       size/name header entries missing or wrong\n");
                ok = false;
            }
            if (textContains(header, "@_size_raw:") || textContains(header, "@_size_p:"))
            {
                printf("       a pointer or unsized array got a size entry\n");
                ok = false;
            }
            if (countLinesContaining(header, "@_safeModeError(") != 1)
            {
                printf("       expected exactly one safeModeError slot in the header\n");
                ok = false;
            }

            Binary bin = createBinary(&footer, &header, &content, false);
            if (bin.error.error)
            {
                printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                ok = false;
            }
            else
            {
                executable exe = createExecutableFromBinary(&bin);
                if (exe.error.error)
                {
                    printf("       loader error: %s\n", exe.error.error_message ? exe.error.error_message : "?");
                    ok = false;
                }
                freeExecutable(&exe);
            }
        }

        // Same kind of script without the keyword, compiled right after:
        // no checks, no size entries, no error-handler slot.
        const char *plainScript =
            "uint32_t _handle_;\n"
            "int buf[10];\n"
            "void main()\n"
            "{\n"
            "   buf[3] = 1;\n"
            "}\n";
        if (!compileForTest(plainScript))
            ok = false;
        else if (textContains(content, "bltu ") || textContains(header, "@_size_buf:") ||
                 textContains(header, "@_safeModeError("))
        {
            printf("       safe_mode carried over into the next compiled script\n");
            ok = false;
        }

        // A script without the usual `uint32_t _handle_;` prelude still
        // gets a _handle_ word (the compiler always declares it), so the
        // check can always pass the handler its executable.
        const char *noPreludeScript =
            "safe_mode\n"
            "int buf[4];\n"
            "void main()\n"
            "{\n"
            "   buf[2] = 1;\n"
            "}\n";
        if (!compileForTest(noPreludeScript))
            ok = false;
        else
        {
            if (!textContains(content, "l32r a13,@__handle_"))
            {
                printf("       expected the check to load _handle_ without the prelude too\n");
                ok = false;
            }
            Binary bin = createBinary(&footer, &header, &content, false);
            if (bin.error.error)
            {
                printf("       assembler error without the prelude: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                ok = false;
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// printfln's arguments after the format are varargs (Args). Calls with an
// Args parameter used to skip the argument ordering every other call gets,
// so `printfln("%d %d", busy(1), x)` loaded x into a12 before calling
// busy(), whose a4 -- busy's inner loop counter here -- is our a12: x
// printed as 3 (checked under QEMU). Same with a char* returned by a
// script function. Each of the call's argument registers a11..lastArgReg
// must be written after the last call nested in the arguments.
static bool argsLoadedAfterNestedCalls(const char *call, int lastArgReg)
{
    int callAt = -1;
    for (int i = 0; i < content.size(); i++)
        if (strstr(content.getText(i), call) != NULL)
            callAt = i;
    if (callAt < 0)
    {
        printf("       no %s in the generated code\n", call);
        return false;
    }
    // Only the function the call is in: from its label on.
    int start = 0;
    for (int i = 0; i < callAt; i++)
        if (strncmp(content.getText(i), "@_", 2) == 0)
            start = i;
    int lastNested = -1;
    for (int i = start; i < callAt; i++)
        if (strstr(content.getText(i), "call8 ") != NULL || strstr(content.getText(i), "callExt ") != NULL)
            lastNested = i;
    bool ok = true;
    for (int i = start; i <= lastNested; i++)
    {
        char line[64];
        strncpy(line, content.getText(i), sizeof(line) - 1);
        line[sizeof(line) - 1] = 0;
        char *t = line;
        while (*t == ' ' || *t == '\t')
            t++;
        // "op aR,..." writes aR (stores don't: their first operand is
        // read).
        char *sp = strchr(t, ' ');
        if (sp == NULL || strncmp(t, "s32i", 4) == 0 || strncmp(t, "s8i", 3) == 0 || strncmp(t, "s16i", 4) == 0)
            continue;
        int r = -1;
        if (sscanf(sp + 1, "a%d,", &r) == 1 && r >= 11 && r <= lastArgReg)
        {
            // Fine if no nested call follows it (it is then that call's
            // own argument, or the value the outer call gets), or if the
            // register is written again once the nested calls are done.
            bool callAfter = false;
            for (int k = i + 1; k <= lastNested; k++)
                if (strstr(content.getText(k), "call8 ") != NULL || strstr(content.getText(k), "callExt ") != NULL)
                    callAfter = true;
            bool reloadedLater = false;
            for (int k = lastNested + 1; k < callAt; k++)
            {
                char want[8];
                snprintf(want, sizeof(want), "a%d,", r);
                const char *u = content.getText(k);
                while (*u == ' ' || *u == '\t')
                    u++;
                const char *usp = strchr(u, ' ');
                if (usp != NULL && strncmp(usp + 1, want, strlen(want)) == 0 && strncmp(u, "s32i", 4) != 0)
                    reloadedLater = true;
            }
            if (callAfter && !reloadedLater)
            {
                printf("       a%d set up before a later nested call: %s\n", r, content.getText(i));
                ok = false;
            }
        }
    }
    return ok;
}

// A char * variable, parameter or array, or a call returning char *, as a
// call argument: its type (char) never reached the call's signature, which
// said "none*", so no function taking a char * matched -- only a string
// literal, which sets its type itself, did ("Function not found").
static void runCharPointerArgumentsTest()
{
    const char *name = "char * variables, parameters, arrays and results as arguments";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        const char *scripts[] = {
            "void show(char *t)\n{\n}\nvoid main()\n{\n   char *s = \"hi\";\n   show(s);\n}\n",
            "char str[6];\nvoid show(char *t)\n{\n}\nvoid main()\n{\n   show(str);\n}\n",
            "char *g;\nvoid show(char *t)\n{\n}\nvoid main()\n{\n   show(g);\n}\n",
            "void inner(char *t)\n{\n}\nvoid outer(char *t)\n{\n   inner(t);\n}\nvoid main()\n{\n   outer(\"x\");\n}\n",
            "external void showText(char *t);\nchar *name(int i)\n{\n   return \"x\";\n}\nvoid main()\n{\n   showText(name(1));\n}\n",
        };
        bool ok = true;
        for (int i = 0; i < (int)(sizeof(scripts) / sizeof(scripts[0])); i++)
            if (!compileForTest(scripts[i]))
            {
                printf("       case %d does not compile\n", i);
                ok = false;
            }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// bindFunction() parameters may be named ("int x,int y"), or not, or both
// ("int ,int h"): the names go, the types are as before.
static void runNamedBindingParametersTest()
{
    const char *name = "bindFunction() parameters with names (int d,int k), without, or mixed";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        static int dummy;
        bindStruct("struct NamedPt { int x; int y; };");
        bindFunction((char *)"int", (char *)"namedAdd", (char *)"int a,int b", (void *)&dummy);
        bindFunction((char *)"void", (char *)"namedMixed", (char *)"int ,int h", (void *)&dummy);
        bindFunction((char *)"void", (char *)"namedText", (char *)"char *print", (void *)&dummy);
        bindFunction((char *)"void", (char *)"namedFill", (char *)"uint8_t *buf, int len", (void *)&dummy);
        bindFunction((char *)"void", (char *)"namedMove", (char *)"NamedPt *p,int dx", (void *)&dummy);
        bindFunction((char *)"void", (char *)"namedSay", (char *)"char *fmt,Args", (void *)&dummy);
        bindFunction((char *)"float", (char *)"namedHalf", (char *)"float value", (void *)&dummy);
        bindFunction((char *)"int", (char *)"plainAdd", (char *)"int,int", (void *)&dummy);
        const char *script =
            "uint8_t data[8];\n"
            "NamedPt pt;\n"
            "void main()\n"
            "{\n"
            "   int s = namedAdd(1, 2) + plainAdd(3, 4);\n"
            "   namedMixed(s, 5);\n"
            "   namedText(\"hello\");\n"
            "   namedFill(data, 8);\n"
            "   namedMove(&pt, 3);\n"
            "   namedSay(\"%d\", s);\n"
            "   float h = namedHalf(2.5);\n"
            "}\n";
        const bool ok = compileForTest(script);
        if (!ok)
            printf("       the script calling them does not compile\n");
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// A comment after a #define's value is not part of it, as in C: before,
// "#define W 10 // cells" made W "10 // cells", and a line using W lost its
// end to the comment (a ")" missing, the error on a line that looked right).
// An expression nested too deep on the right for the registers: a clear
// error at its line, where it used to give a wrong value or crash the
// script (a store through a6, the address of `t[k] = `, from 10 levels;
// x0, kept in a2, overwritten from 14; a1 and a0 from 15) or stop on
// "Unknown register a-1" (17). One level less still compiles.
static void runDeepExpressionTest()
{
    const char *name = "an expression too deep for the registers: an error at its line";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = true;
        struct
        {
            const char *script;
            bool compiles;
        } cases[] = {
            {"int t[4];\n"
            "void main()\n"
            "{\n"
            "   int x0 = 3; int x1 = 7; int x2 = 11; int x3 = 13; int x4 = 17; int x5 = 19;\n"
            "   int k = 1;\n"
            "   t[k] = (x0 + (x1 * (x2 - (x3 + (x4 - (x5 & (x0 | (x1 + (x2 + x3)))))))));\n"
            "}\n", false},
            {"int t[4];\n"
            "void main()\n"
            "{\n"
            "   int x0 = 3; int x1 = 7; int x2 = 11; int x3 = 13; int x4 = 17; int x5 = 19;\n"
            "   int k = 1;\n"
            "   t[k] = (x0 * (x1 - (x2 + (x3 - (x4 & (x5 | (x0 + (x1 + x2))))))));\n"
            "}\n", true},
            {"int t[4];\n"
            "void main()\n"
            "{\n"
            "   int x0 = 3; int x1 = 7; int x2 = 11; int x3 = 13; int x4 = 17; int x5 = 19;\n"
            "   int k = 1;\n"
            "   int r = (x0 - (x1 & (x2 | (x3 + (x4 + (x5 * (x0 - (x1 + (x2 - (x3 & (x4 | (x5 + (x0 + x1)))))))))))));\n"
            "}\n", false},
            {"int t[4];\n"
            "void main()\n"
            "{\n"
            "   int x0 = 3; int x1 = 7; int x2 = 11; int x3 = 13; int x4 = 17; int x5 = 19;\n"
            "   int k = 1;\n"
            "   int r = (x0 & (x1 | (x2 + (x3 + (x4 * (x5 - (x0 + (x1 - (x2 & (x3 | (x4 + (x5 + x0))))))))))));\n"
            "}\n", true},
        };
        for (int i = 0; i < 4; i++)
        {
            ScriptExecutable exe = parseScript(cases[i].script);
            const CompileError &e = lastCompileError();
            if (cases[i].compiles)
            {
                if (!exe.isExeExists())
                {
                    printf("       case %d does not compile: %s\n", i, e.message);
                    ok = false;
                }
            }
            else if (exe.isExeExists() || !e.failed || e.line != 6 ||
                     strncmp(e.message, "Expression too deep", 19) != 0)
            {
                printf("       case %d: %s, line %d (expected the error at line 6)\n", i,
                       e.failed ? e.message : "compiled", e.failed ? e.line : -1);
                ok = false;
            }
            exe.free();
        }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// `define` as a name (a keyword only after #), and the 257th structure
// refused at its definition (its index is a byte: it wrapped to the first).
static void runNamesAndStructLimitTest()
{
    const char *name = "define is a name outside #define; the 257th structure is an error";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = true;
        if (!compileForTest("#define W 4\nint define = 3;\nint f(int define)\n{\n   return define + W;\n}\n"
                            "void main()\n{\n   int x = define + f(2);\n}\n"))
        {
            printf("       define as a name refused\n");
            ok = false;
        }
        for (int n = 256; n <= 257; n++)
        {
            size_t cap = 64 * (size_t)n + 256;
            char *script = (char *)malloc(cap);
            size_t w = 0;
            for (int i = 0; i < n; i++)
                w += snprintf(script + w, cap - w, "struct S%d\n{\n   int a;\n};\n", i);
            snprintf(script + w, cap - w, "S0 first;\nvoid main()\n{\n   first.a = 1;\n}\n");
            ScriptExecutable exe = parseScript(script);
            const CompileError &e = lastCompileError();
            bool compiled = exe.isExeExists();
            if (n == 256 && !compiled)
            {
                printf("       256 structures refused: %s\n", e.message);
                ok = false;
            }
            if (n == 257 && (compiled || strncmp(e.message, "Too many structures", 19) != 0))
            {
                printf("       257 structures: %s\n", compiled ? "compiled" : e.message);
                ok = false;
            }
            exe.free();
            free(script);
        }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// The # lines, the macros with parameters and sizeof (preprocessor.cpp,
// Parser::sizeofValue()): what is wrong is said, at its place; the values
// are in test/fuzz/regressions (preprocessor, sizeof_values).
static void runPreprocessorTest()
{
    const char *name = "# lines, macros with parameters and sizeof: errors at their place, shaders as written by hand";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = true;
        struct
        {
            const char *script;
            const char *message; // a part of it; NULL: it compiles
            int line;
        } cases[] = {
            {"#define SQ(x) ((x) * (x))\nvoid main()\n{\n   int a = SQ(3);\n}\n", NULL, 0},
            {"#define SQ(x) ((x) * (x))\nvoid main()\n{\n   int a = SQ(1, 2);\n}\n", "SQ takes 1 argument, 2 given", 4},
            {"#define SQ(x) ((x) * (x))\nvoid main()\n{\n   int a = SQ(1;\n}\n", "the ) of the macro SQ is missing", 4},
            {"#define SQ(x) \\\n   ((x) * \\\n   (x))\nvoid main()\n{\n   int a = SQ(\n      2);\n   a = nope;\n}\n", "find variable", 8},
            {"#define SQ(x) ((x) * (x))\nvoid main()\n{\n   int a = SQ(nope);\n}\n", "find variable", 4},
            {"#define A B\n#define B A\nvoid main()\n{\n   int a = A;\n}\n", "find variable", 5},
            {"#ifdef A\nnot a script {\n\"\n#endif\nvoid main()\n{\n   int a = nope;\n}\n", "find variable", 7},
            // (the first use of a bound function reads its declaration, another text)
            {"#define A\nvoid main()\n{\n#ifdef A\n   printfln(\"%d\", 1);\n#endif\n}\n", NULL, 0},
            {"#define P(x) printfln(\"%d\", x)\nvoid main()\n{\n   P(1); P(nope);\n}\n", "find variable", 4},
            {"#if 1\nvoid main()\n{\n}\n", "#endif of this #if is missing", 1},
            {"void main()\n{\n}\n#endif\n", "#endif without its #if", 4},
            {"#if 1\n#else\n#elif 1\n#endif\nvoid main()\n{\n}\n", "#elif after the #else", 3},
            {"#if 1 / 0\n#endif\nvoid main()\n{\n}\n", "can't be computed", 1},
            {"#ifndef BOARD\n#error give BOARD\n#endif\nvoid main()\n{\n}\n", "#error give BOARD", 2},
            {"#include <stdio.h>\nvoid main()\n{\n}\n", "#include \"stdio.h\"", 1},
            {"void main()\n{\n}\n#define LAST 3", NULL, 0},
            {"void main()\n{\n}\n#if 0\n}", "#endif of this #if is missing", 4},
            {"int a[4];\nint b[sizeof(a) / 2];\nvoid main()\n{\n   b[7] = sizeof(b);\n}\n", NULL, 0},
            {"void main()\n{\n   int a = 1;\n   a = sizeof(a + 1);\n}\n", "sizeof takes a type or a variable", 4},
            {"void main()\n{\n   int a = sizeof(nope);\n}\n", "sizeof takes a type or a variable", 3},
        };
        for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
        {
            ScriptExecutable exe = parseScript(cases[i].script);
            const CompileError &e = lastCompileError();
            const bool compiled = exe.isExeExists();
            if (compiled != (cases[i].message == NULL) ||
                (!compiled && (strstr(e.message, cases[i].message) == NULL || e.line != cases[i].line)))
            {
                printf("       %s       gave: %s, line %d\n", cases[i].script, compiled ? "compiled" : e.message, compiled ? 0 : e.line);
                ok = false;
            }
            exe.free();
        }
        // a shader with macros is the one written without them
        const char *with = "external uint16_t display[1024];\n#define HALF(x) ((x) >> 1)\n#define FAST 1\n"
                           "shader uint16_t plasma(vint16 x, int y)\n{\n#if FAST\n   vint16 r = HALF(x) + HALF(\n      y);\n"
                           "#else\n   vint16 r = nothere(x);\n#endif\n   return rgb565(rgb(r, x, r));\n}\n"
                           "void main()\n{\n   shade(display, 32, 32, plasma);\n}\n";
        const char *without = "external uint16_t display[1024];\n"
                              "shader uint16_t plasma(vint16 x, int y)\n{\n   vint16 r = ((x) >> 1) + ((y) >> 1);\n"
                              "   return rgb565(rgb(r, x, r));\n}\n"
                              "void main()\n{\n   shade(display, 32, 32, plasma);\n}\n";
        uint32_t sizes[2] = {0, 0};
        uint8_t *binaries[2] = {parseScriptToBinary(with, &sizes[0]), parseScriptToBinary(without, &sizes[1])};
        if (binaries[0] == NULL || binaries[1] == NULL || sizes[0] != sizes[1] || memcmp(binaries[0], binaries[1], sizes[0]) != 0)
        {
            printf("       the shader with macros: %d bytes, without: %d\n", (int)sizes[0], (int)sizes[1]);
            ok = false;
        }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Headers: what the sketch binds between scriptHeaderBegin() and
// scriptHeaderEnd() is there for the scripts with the #include line only.
static int headerLedCount() { return 64; }
static int headerLedLevel = 7;
static void runHeaderTest()
{
    const char *name = "#include \"net.h\": a sketch's header gives its functions to the scripts that include it only";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = true;
        registerBuiltinRuntimeFunctions();
        // before any header: the messages of a sketch without one
        const char *none[][2] = {{"#include \"net.h\"\nvoid main()\n{\n}\n", "#define USE_SCRIPT_NET"},
                                 {"#include \"leds.h\"\nvoid main()\n{\n}\n", "has no header"},
                                 {"void main()\n{\n   netReady();\n}\n", "no function has that name"}};
        for (int i = 0; i < 3; i++)
        {
            ScriptExecutable exe = parseScript(none[i][0]);
            if (exe.isExeExists() || strstr(lastCompileError().message, none[i][1]) == NULL)
            {
                printf("       without a header: %s       gave: %s\n", none[i][0],
                       exe.isExeExists() ? "compiled" : lastCompileError().message);
                ok = false;
            }
            exe.free();
        }
        scriptHeaderBegin("leds.h");
        bindFunction((char *)"int", (char *)"ledCount", NULL, (void *)headerLedCount);
        bindVariable((char *)"int", (char *)"ledLevel", NULL, &headerLedLevel);
        scriptHeaderEnd();
        bindFunction((char *)"int", (char *)"always", NULL, (void *)headerLedCount);
        registerNetworkHeader();
        struct
        {
            const char *script;
            const char *message; // a part of it; NULL: it compiles
            int line;
        } cases[] = {
            {"#include \"leds.h\"\nint main()\n{\n   return ledCount() + ledLevel;\n}\n", NULL, 0},
            {"#include <leds.h>\nint main()\n{\n   return ledCount();\n}\n", NULL, 0},
            {"   #  include   \"leds.h\"   // the lights\nint main()\n{\n   return ledCount();\n}\n", NULL, 0},
            {"int main()\n{\n   return ledCount();\n}\n", "add the line #include \"leds.h\"", 3},
            {"int main()\n{\n   return ledLevel;\n}\n", "add the line #include \"leds.h\"", 3},
            // what is bound outside a header is there as before
            {"int main()\n{\n   return always();\n}\n", NULL, 0},
            // a header is for the script that includes it: the next one starts without
            {"int main()\n{\n   return ledCount();\n}\n", "add the line #include \"leds.h\"", 3},
            // without the line the names are free
            {"int ledCount()\n{\n   return 3;\n}\nint ledLevel;\nint main()\n{\n   return ledCount() + ledLevel;\n}\n", NULL, 0},
            {"int netConnect(int a)\n{\n   return a;\n}\nint main()\n{\n   return netConnect(4);\n}\n", NULL, 0},
            // the network
            {"#include \"net.h\"\nint main()\n{\n   int c = netConnect(\"example.com\", 80);\n   netClose(c);\n   return netReady();\n}\n", NULL, 0},
            {"int main()\n{\n   return netConnect(\"example.com\", 80);\n}\n", "add the line #include \"net.h\"", 3},
            {"int main()\n{\n   return netReady();\n}\n", "add the line #include \"net.h\"", 3},
            // one header does not give the other's
            {"#include \"leds.h\"\nint main()\n{\n   return netReady();\n}\n", "add the line #include \"net.h\"", 4},
            {"#include \"leds.h\"\n#include \"net.h\"\nint main()\n{\n   return netReady() + ledCount();\n}\n", NULL, 0},
            // left out by an #if: not included
            {"#if 0\n#include \"net.h\"\n#endif\nint main()\n{\n   return netReady();\n}\n", "add the line #include \"net.h\"", 6},
            // not the sketch's
            {"#include <stdio.h>\nint main()\n{\n   return 0;\n}\n", "it has \"leds.h\", \"net.h\"", 1},
            {"#include net.h\nint main()\n{\n   return 0;\n}\n", "followed by a header's name", 1},
            {"#include \"\"\nint main()\n{\n   return 0;\n}\n", "followed by a header's name", 1},
        };
        for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
        {
            ScriptExecutable exe = parseScript(cases[i].script);
            const CompileError &e = lastCompileError();
            const bool compiled = exe.isExeExists();
            if (compiled != (cases[i].message == NULL) ||
                (!compiled && (strstr(e.message, cases[i].message) == NULL || e.line != cases[i].line)))
            {
                printf("       %s       gave: %s, line %d\n", cases[i].script, compiled ? "compiled" : e.message, compiled ? 0 : e.line);
                ok = false;
            }
            exe.free();
        }
        // registerNetworkBuiltins() after it: every script has the network, and the line still compiles
        registerNetworkBuiltins();
        const char *after[] = {"int main()\n{\n   return netReady();\n}\n", "#include \"net.h\"\nint main()\n{\n   return netReady();\n}\n",
                               "int main()\n{\n   return netConnect(\"example.com\", 80);\n}\n"};
        for (int i = 0; i < 3; i++)
        {
            ScriptExecutable exe = parseScript(after[i]);
            if (!exe.isExeExists())
            {
                printf("       after registerNetworkBuiltins(): %s       gave: %s\n", after[i], lastCompileError().message);
                ok = false;
            }
            exe.free();
        }
        // the header's own are still for the scripts with the line
        {
            ScriptExecutable exe = parseScript("int main()\n{\n   return ledCount();\n}\n");
            if (exe.isExeExists())
            {
                printf("       after registerNetworkBuiltins(): ledCount() without its line compiled\n");
                ok = false;
            }
            exe.free();
        }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static void runDefineCommentTest()
{
    const char *name = "#define with a // or /* */ comment after its value";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        const char *script =
            "#define BW 10        // the board, in cells\n"
            "#define BH 20 /* rows */\n"
            "#define URL \"a//b\"\n"
            "int board[200];\n"
            "int fits(int x, int y)\n"
            "{\n"
            "   if (x < 0 || x >= BW || y >= BH)\n"
            "      return 0;\n"
            "   return board[y * BW + x] == 0;\n"
            "}\n"
            "void main()\n"
            "{\n"
            "   int k = fits(3, 4);\n"
            "}\n";
        const bool ok = compileForTest(script);
        if (!ok)
            printf("       the script does not compile\n");
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Shaders (shader.cpp): a script with one compiles; the errors of a shader
// say what is wrong, at its line; what is written in the shader's place
// does not move the lines that follow, nor the lines of the shader's own
// plain statements; `shader` and `shade` stay ordinary names elsewhere.
static void runShaderTest()
{
    const char *name = "shaders: compile, errors at their own line, the script's lines unmoved";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    const char *head =
        "#define W 64\n"                             // 1
        "uint16_t screen[W * 4];\n"                  // 2
        "s_int tab[256];\n"                          // 3
        "int k;\n"                                   // 4
        "shader uint16_t test(vint16 x, int y)\n"    // 5
        "{\n";                                       // 6
    const char *tail =
        "}\n"
        "void main()\n"
        "{\n"
        "   shade(screen, W, 4, test);\n"
        "   shadeRows(screen, W, 1, 3, test);\n"
        "}\n";
    struct
    {
        const char *body, *after, *message;
        int line;
    } cases[] = {
        // a good one: ints per row, a table, a colour, a row leaving early
        {"   int a = y * 2 + k;\n   vint16 v = lut(tab, (x + a) & 255);\n   if (y == 2)\n   {\n      return v;\n   }\n"
         "   return rgb565(lerp(rgb(0x204060), rgb(v, a, x), x * 4));\n",
         "", NULL, 0},
        {"   int a = y * 2;\n   vint16 v = x + ;\n   return v;\n", "", "Shader: a value is expected here", 8},
        {"   vint16 v = x * 2;\n   if (v > 3)\n   {\n      v = 0;\n   }\n   return v;\n", "", "Shader: if is for plain ints", 8},
        {"   vint16 v = x ^ y;\n   return v;\n", "", "Shader: ^ is the power", 7},
        {"   vint16 v = 100 / x;\n   return v;\n", "", "Shader: / is for plain ints", 7},
        {"   int a = x + 1;\n   return x;\n", "", "Shader: a is a plain int", 7},
        {"   vint16 v = x;\n", "", "Shader: the shader must end with", 8},
        {"   return rgb(x, x, x);\n", "", "Shader: return a pixel", 7},
        {"   vint16 v = tab[x];\n   return v;\n", "", "Shader: an array is indexed by a plain int", 7},
        // in the shader's plain statements: the compiler's own error, at the statement's line
        {"   int a = y * 2;\n\n   int b = nowhere + a;\n   return x + b;\n", "", "Impossible to find variable declaration", 9},
        // after the shader: the line is the script's, whatever was written in the shader's place
        {"   int a = y * 2;\n   return x + a;\n", "void later()\n{\n   int q = nowhere + 1;\n}\n", "Impossible to find variable declaration", 17},
    };
    for (unsigned c = 0; c < sizeof(cases) / sizeof(cases[0]); c++)
    {
        std::string script = std::string(head) + cases[c].body + tail + cases[c].after;
        for (int round = 0; round < 2; round++)
        {
            uint32_t size = 0;
            uint8_t *bin = parseScriptToBinary(script.c_str(), &size);
            const CompileError &e = lastCompileError();
            if (cases[c].message == NULL)
            {
                if (bin == NULL || size == 0)
                {
                    printf("       case %u does not compile: %s (line %d)\n", c, e.message, e.line);
                    ok = false;
                }
            }
            else if (bin != NULL || !e.failed || strncmp(e.message, cases[c].message, strlen(cases[c].message)) != 0 ||
                     e.line != cases[c].line || strchr(e.sourceLine, SHADER_LINE_MARK) != NULL)
            {
                printf("       case %u: \"%s\" at line %d (\"%s\"), expected \"%s\" at line %d\n", c,
                       e.failed ? e.message : "compiled", e.line, e.sourceLine, cases[c].message, cases[c].line);
                ok = false;
            }
            free(bin);
        }
    }
    // the words elsewhere
    const char *names =
        "int shader;\n"
        "void shade(int a, int b)\n{\n   shader = a + b;\n}\n"
        "void main()\n{\n   shader = 4;\n   int shadeRows = shader + 1;\n   shade(shadeRows, 2);\n}\n";
    uint32_t size = 0;
    uint8_t *bin = parseScriptToBinary(names, &size);
    if (bin == NULL)
    {
        printf("       shader and shade as ordinary names: %s (line %d)\n", lastCompileError().message, lastCompileError().line);
        ok = false;
    }
    free(bin);
    // what is written in a shader's place, on request
    shaderKeepGenerated(true);
    std::string good = std::string(head) + "   return rgb565(rgb(x, y * 8, (x * y) >> 4));\n" + tail;
    bin = parseScriptToBinary(good.c_str(), &size);
    const char *written = shaderGenerated();
    if (bin == NULL || written == NULL || strstr(written, "ee.vmul.s16") == NULL || strstr(written, "sh_test_rows") == NULL ||
        strchr(written, SHADER_LINE_MARK) != NULL)
    {
        printf("       the text written for a shader: %s\n", written == NULL ? "none" : "not as expected");
        ok = false;
    }
    free(bin);
    shaderKeepGenerated(false);
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Vector functions (shader.cpp): a script with some compiles, called as
// they are declared (8 numbers) and through vloop(); their errors say what
// is wrong, at their line; `vector` and `vloop` stay ordinary names
// elsewhere; what is written holds the loop in PIE instructions and the
// functions the script calls.
static void runVectorFunctionTest()
{
    const char *name = "vector functions: compile, errors at their own line, vector as an ordinary name";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    const char *head =
        "#define N 64\n"                                     // 1
        "s_int a[N];\n"                                      // 2
        "s_int b[N];\n"                                      // 3
        "int k;\n";                                          // 4
    const char *tail =
        "void main()\n"
        "{\n"
        "   test(a, b, 3);\n"             // as it is declared: 8 numbers
        "   vloop(N, test, a, b, 3);\n"   // N numbers, the loop in the vector code
        "}\n";
    struct
    {
        const char *body, *after, *message;
        int line;
    } cases[] = {
        // good ones: ints once per call, two arrays written, a complex product, lanes exchanged, values kept
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   int twice = m * 2 + k;\n   vint16 t = cmulc(complex(m, twice), swap(x, 4), 15);\n"
         "   x = sel(lanes(-1, -1, 0, 0, -1, -1, 0, 0), x + t, y - (t >> 1));\n   y = swap(y, 2) + swap(t, 1) + cmul(x, y, 8);\n}\n",
         "", NULL, 0},
        {"vector int test(vint16 x, vint16 y, int m)\n{\n   static vint16 high = -32768;\n   static vint16 sum = 0;\n   high = vmax(high, x * m >> 2);\n"
         "   sum = sum + (y >> 4);\n   return hmax(high) + hsum(sum) - m;\n}\n",
         "", NULL, 0},
        // numbers with a point: vffloat (8 of them) and ffloat (a plain one), with whole numbers
        {"vector void test(vffloat x, vffloat y, int m)\n{\n   ffloat half = 0.5;\n   ffloat part = half / 4 + m;\n   vffloat t = x * 0.75 + 1.5 - part;\n"
         "   vint16 whole = t * 2;\n   y = sel(t > 0.25, clamp(t * x, -2.5, 3) + whole, lanes(0, 0.5, 1, 1.5, 2, 2.5, 3, 3.5) * half + m);\n}\n",
         "", NULL, 0},
        {"vector ffloat test(vffloat x, vint16 y, int m)\n{\n   static vffloat high = -128;\n   static vffloat sum = 0.5;\n   high = vmax(high, x * y);\n"
         "   sum = sum + (x >> 3);\n   return hmax(high) + hsum(sum) * m;\n}\n",
         "", NULL, 0},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   ffloat half = 0.5;\n   y = half;\n}\n", "", "Shader: a number with a point goes to a vffloat", 8},
        {"vector void test(vffloat x, vffloat y, int m)\n{\n   y = lanes(0.5, m, 1, 1, 1, 1, 1, 1);\n}\n", "", "Shader: lanes() with a point", 7},
        {"vector void test(vffloat x, vffloat y, int m)\n{\n   y = x + 200.5;\n}\n", "", "Shader: 8 numbers with a point go from -128", 7},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   vint16 t = x + ;\n   y = t;\n}\n", "", "Shader: a value is expected here", 7},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   vint16 t = x + m;\n}\n", "", "Shader: the function changes nothing", 8},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   y = swap(x, 3);\n}\n", "", "Shader: swap(v, n): n is 1, 2 or 4", 7},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   y = cmul(x, y, m);\n}\n", "", "Shader: the product is shifted by a constant", 7},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   y = x;\n   return 3;\n}\n", "", "Shader: a `vector void` function returns nothing", 8},
        {"vector int test(vint16 x, vint16 y, int m)\n{\n   y = x;\n}\n", "", "Shader: a function that returns a number must end with", 8},
        {"vector int test(vint16 x, vint16 y, int m)\n{\n   y = x;\n   return hmax(y);\n}\n", "", "Shader: hmax(v): v is a static of the function", 8},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   y = hsum(x);\n}\n", "", "Shader: hsum() gives one number", 7},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   for (int i = 0; i < 3; i++)\n   {\n      y = x;\n   }\n}\n", "", "Shader: no loop in a vector function", 7},
        {"vector void test(vint16 x, vint16 y, float m)\n{\n   y = x;\n}\n", "", "Shader: a vector function's parameters are", 5},
        {"vector void test(int x, int y, int m)\n{\n   m = x;\n}\n", "", "Shader: a vector function needs a vint16 parameter", 5},
        {"vector float test(vint16 x, vint16 y, int m)\n{\n   y = x;\n}\n", "", "Shader: a vector function is", 5},
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   y = lut(a, x);\n}\n", "", "Shader: lut() is for shaders", 7},
        {"vector void test(int c, int d, int e, int f, int g, int h, vint16 x)\n{\n   x = c;\n}\n", "", "Shader: the vint16 parameters are among the first 6", 5},
        // in the function's plain statements: the compiler's own error, at the statement's line
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   int t = m * 2;\n\n   int u = nowhere + t;\n   y = x + u;\n}\n", "", "Impossible to find variable declaration", 9},
        // after the function: the line is the script's, whatever was written in the function's place
        {"vector void test(vint16 x, vint16 y, int m)\n{\n   y = x + m;\n}\n", "void later()\n{\n   int q = nowhere + 1;\n}\n", "Impossible to find variable declaration", 16},
    };
    for (unsigned c = 0; c < sizeof(cases) / sizeof(cases[0]); c++)
    {
        std::string script = std::string(head) + cases[c].body + tail + cases[c].after;
        for (int round = 0; round < 2; round++)
        {
            uint32_t size = 0;
            uint8_t *bin = parseScriptToBinary(script.c_str(), &size);
            const CompileError &e = lastCompileError();
            if (cases[c].message == NULL)
            {
                if (bin == NULL || size == 0)
                {
                    printf("       case %u does not compile: %s (line %d)\n", c, e.message, e.line);
                    ok = false;
                }
            }
            else if (bin != NULL || !e.failed || strncmp(e.message, cases[c].message, strlen(cases[c].message)) != 0 ||
                     e.line != cases[c].line || strchr(e.sourceLine, SHADER_LINE_MARK) != NULL)
            {
                printf("       case %u: \"%s\" at line %d (\"%s\"), expected \"%s\" at line %d\n", c,
                       e.failed ? e.message : "compiled", e.line, e.sourceLine, cases[c].message, cases[c].line);
                ok = false;
            }
            free(bin);
        }
    }
    // the word elsewhere
    const char *names =
        "int vector;\n"
        "int swap(int p, int q)\n{\n   return q - p;\n}\n"
        "int vloop(int p, int q, int r)\n{\n   return p + q + r;\n}\n"
        "void main()\n{\n   vector = 4;\n   int lanes = vector + 1;\n   vector = swap(lanes, vector);\n   vector = vloop(8, lanes, vector);\n}\n";
    uint32_t size = 0;
    uint8_t *bin = parseScriptToBinary(names, &size);
    if (bin == NULL)
    {
        printf("       vector, swap, lanes and vloop as ordinary names: %s (line %d)\n", lastCompileError().message, lastCompileError().line);
        ok = false;
    }
    free(bin);
    // what is written in a vector function's place, on request
    shaderKeepGenerated(true);
    std::string good = std::string(head) + "vector void test(vint16 x, vint16 y, int m)\n{\n   y = x * m >> 3;\n}\n" + tail;
    bin = parseScriptToBinary(good.c_str(), &size);
    const char *written = shaderGenerated();
    if (bin == NULL || written == NULL || strstr(written, "ee.vmul.s16") == NULL || strstr(written, "vf_test_px") == NULL ||
        strstr(written, "void test(s_int *x, s_int *y, int m)") == NULL ||
        strstr(written, "void vf_test_run(s_int *x, s_int *y, int vf_n, int vf_keep, int m)") == NULL || strchr(written, SHADER_LINE_MARK) != NULL)
    {
        printf("       the text written for a vector function: %s\n", written == NULL ? "none" : "not as expected");
        ok = false;
    }
    free(bin);
    shaderKeepGenerated(false);
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// A script that divides floats gets the ___div routine (117 bytes); the
// script compiled after it does not, unless it divides too: the flag that
// asks for it stayed set from one compile to the next.
static void runDivisionRoutineTest()
{
    const char *name = "the float division routine is one script's, not the next one's";
    const char *plain = "int main()\n{\n   int a = 6;\n   return a * 7;\n}\n";
    const char *divides = "int main()\n{\n   float a = 6;\n   float b = a / 7;\n   return (int)(b);\n}\n";
    const char *broken = "int main()\n{\n   float a = 6;\n   float b = a / 7;\n   return (int)(b)\n}\n";
    bool ok = true;
    uint32_t alone = 0, after = 0, afterBroken = 0, dividing = 0;
    uint8_t *bin = parseScriptToBinary(plain, &alone);
    ok = ok && bin != NULL;
    free(bin);
    bin = parseScriptToBinary(divides, &dividing);
    ok = ok && bin != NULL;
    free(bin);
    bin = parseScriptToBinary(plain, &after);
    ok = ok && bin != NULL;
    free(bin);
    // (one that divides and does not compile leaves nothing either)
    bin = parseScriptToBinary(broken, &afterBroken);
    free(bin);
    bin = parseScriptToBinary(plain, &afterBroken);
    ok = ok && bin != NULL;
    free(bin);
    if (!ok || after != alone || afterBroken != alone || dividing <= alone + 100)
    {
        printf("       alone %u bytes, after a script that divides %u, after one that divides and fails %u (the one that divides: %u)\n",
               (unsigned)alone, (unsigned)after, (unsigned)afterBroken, (unsigned)dividing);
        ok = false;
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// vfill16/vcopy16/vadd16/vsub16/vmax16/vmin16 (vector_builtins.cpp): the
// functions against a reference at every alignment and length (on the host
// this is the plain path; the S3's PIE path is test/board_s3/VectorBuiltins),
// and a script calling them, bound automatically, compiles.
static void runVectorBuiltinsTest()
{
    const char *name = "vector built-ins: results at every alignment, a script calling them compiles";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        int bad = 0;
        static int16_t a[80], b[80], d[80], r[80];
        uint32_t seed = 12345;
        for (int i = 0; i < 80; i++)
        {
            seed = seed * 1103515245 + 12345;
            a[i] = (int16_t)(seed >> 8);
            seed = seed * 1103515245 + 12345;
            b[i] = (int16_t)(seed >> 8);
        }
        a[3] = 30000, b[3] = 30000, a[4] = -30000, b[4] = -30000, a[5] = -30000, b[5] = 30000;
        typedef void (*binop)(int16_t *, const int16_t *, const int16_t *, int32_t);
        const binop fast[] = {vadd16, vsub16, vmax16, vmin16};
        for (int op = 0; op < 4; op++)
            for (int n = 0; n <= 40; n++)
                for (int od = 0; od < 4; od++)
                    for (int oa = 0; oa < 4; oa++)
                    {
                        memset(d, 0x55, sizeof(d));
                        memset(r, 0x55, sizeof(r));
                        fast[op](d + od, a + oa, b + 1, n);
                        for (int i = 0; i < n; i++)
                        {
                            const int32_t x = a[oa + i], y = b[1 + i];
                            int32_t v = op == 0 ? x + y : op == 1 ? x - y : op == 2 ? (x > y ? x : y) : (x < y ? x : y);
                            r[od + i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
                        }
                        if (memcmp(d, r, sizeof(d)) != 0)
                            bad++;
                    }
        static uint16_t u[80], w[80], s[80];
        for (int i = 0; i < 80; i++)
            s[i] = (uint16_t)(i * 977 + 3);
        for (int n = 0; n <= 40; n++)
            for (int od = 0; od < 4; od++)
            {
                memset(u, 0, sizeof(u));
                memset(w, 0, sizeof(w));
                vfill16(u + od, 0xF81F, n);
                for (int i = 0; i < n; i++)
                    w[od + i] = 0xF81F;
                if (memcmp(u, w, sizeof(u)) != 0)
                    bad++;
                for (int os = 0; os < 4; os++)
                {
                    memset(u, 0, sizeof(u));
                    memset(w, 0, sizeof(w));
                    vcopy16(u + od, s + os, n);
                    memcpy(w + od, s + os, n * 2);
                    if (memcmp(u, w, sizeof(u)) != 0)
                        bad++;
                }
            }
        if (bad)
            printf("       %d wrong results\n", bad);
        const char *script =
            "uint16_t px[64];\n"
            "s_int la[64];\n"
            "s_int lb[64];\n"
            "void main()\n"
            "{\n"
            "   vfill16(px, 0xF800, 64);\n"
            "   vcopy16(&px[8], px, 32);\n"
            "   vadd16(la, la, lb, 64);\n"
            "   vsub16(la, la, lb, 64);\n"
            "   vmax16(la, la, lb, 64);\n"
            "   vmin16(&la[1], la, lb, 63);\n"
            "}\n";
        bool ok = compileForTest(script);
        if (!ok)
            printf("       the script calling them does not compile\n");
        // a script's own function of the same name is its own
        const char *own =
            "s_int la[16];\n"
            "void vmax16(s_int *d, s_int *a, int n)\n"
            "{\n"
            "   for (int i = 0; i < n; i++)\n"
            "      if (a[i] > d[i]) d[i] = a[i];\n"
            "}\n"
            "void main()\n"
            "{\n"
            "   vmax16(la, la, 16);\n"
            "}\n";
        if (!compileForTest(own))
        {
            printf("       a script with its own vmax16 does not compile\n");
            ok = false;
        }
        fflush(stdout);
        _exit(ok && bad == 0 ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// switch/case/default: misuse is reported with its own message (running
// switches is checked under QEMU against C, test/fuzz/regressions/switch_*).
static void runSwitchErrorsTest()
{
    const char *name = "switch: case/default misuse reported with its own error";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        struct
        {
            const char *script;
            int error;
        } cases[] = {
            {"void main()\n{\n   int x = 1;\ncase 1:\n   x = 2;\n}\n", caseOutsideSwitch},
            {"void main()\n{\n   int x = 1;\n   switch (x)\n   {\n   case 1:\n   {\n   case 2:\n      break;\n   }\n   }\n}\n", caseOutsideSwitch},
            {"void main()\n{\n   int x = 1;\n   switch (x)\n   {\n   case 1:\n      break;\n   case 1:\n      break;\n   }\n}\n", duplicateCase},
            {"void main()\n{\n   int x = 1;\n   switch (x)\n   {\n   default:\n      break;\n   default:\n      break;\n   }\n}\n", duplicateDefault},
            {"void main()\n{\n   float x = 1.5;\n   switch (x)\n   {\n   case 1:\n      break;\n   }\n}\n", switchNeedsInteger},
            {"void main()\n{\n   int x = 1;\n   int y = 2;\n   switch (x)\n   {\n   case y:\n      break;\n   }\n}\n", expectingCaseConstant},
            {"void main()\n{\n   int x = 1;\n   switch (x)\n   {\n   case 1\n      break;\n   }\n}\n", expectingColon},
            {"void main()\n{\n   int x = 1;\n   switch (x)\n   {\n   case 1:\n      continue;\n   }\n}\n", noWhileorForFound},
            {"void main()\n{\n   int x = 1;\n   switch (x)\n   {\n   case 1:\n      break;\n   }\n}\n", noError},
        };
        bool ok = true;
        for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
        {
            Parser p;
            p.clean();
            content.clear();
            header.clear();
            footer.clear();
            Script sc;
            sc.addContent(strdup(cases[i].script));
            sc.init();
            p.parse(&sc, &__allTokens);
            if (Error.error != cases[i].error)
            {
                printf("       case %d: error %d (%s), expected %d (%s)\n", i, Error.error, error_messages[Error.error],
                       cases[i].error, error_messages[cases[i].error]);
                ok = false;
            }
        }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// ffloat: an expression is computed in fixed point, and an all-constant
// one is folded at compile time -- `ffloat m = 2.3/4 + 2;` is the single
// constant 2.575 * 65536 = 168755 (0x00029333), with no float instruction.
// (ffloat arithmetic itself is checked bit-exactly under QEMU against a C
// model: test/fuzz/regressions/ffloat_*, test/effects mandelbrot_ffloat.)
static void runFfloatConstantTest()
{
    const char *name = "ffloat: constant expression folded to one fixed-point literal";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = compileForTest("ffloat g;\nvoid main()\n{\n   ffloat m = 2.3/4 + 2;\n   g = m;\n}\n");
        if (ok && !textContains(header, ".bytes 4 33 93 02 00"))
        {
            printf("       no 168755 (0x00029333) literal in the header\n");
            ok = false;
        }
        const char *floatOps[] = {"lsi ", "add.s", "mul.s", "___div", "float.s", "trunc.s"};
        for (int i = 0; ok && i < (int)(sizeof(floatOps) / sizeof(floatOps[0])); i++)
            if (textContains(content, floatOps[i]))
            {
                printf("       float instruction left: %s\n", floatOps[i]);
                ok = false;
            }
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static void runVarargsOrderTest()
{
    const char *name = "printfln: arguments loaded after calls nested in later arguments";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = true;
        const char *ints =
            "int total;\n"
            "int busy(int i)\n"
            "{\n"
            "   for (int a = 0; a < 3; a++)\n"
            "      for (int b = 0; b < 3; b++)\n"
            "         total = total + a * b;\n"
            "   return i + 100;\n"
            "}\n"
            "void main()\n"
            "{\n"
            "   int x = 42;\n"
            "   printfln(\"%d %d\", busy(1), x);\n"
            "}\n";
        if (!compileForTest(ints) || !argsLoadedAfterNestedCalls("callExt a8,@_printfln", 12))
            ok = false;

        const char *strings =
            "int total;\n"
            "char *pick(int i)\n"
            "{\n"
            "   for (int a = 0; a < 3; a++)\n"
            "      for (int b = 0; b < 3; b++)\n"
            "         total = total + a * b;\n"
            "   if (i == 0)\n"
            "      return \"zero\";\n"
            "   return \"other\";\n"
            "}\n"
            "void main()\n"
            "{\n"
            "   char *s = pick(1);\n"
            "   printfln(\"%s %s\", pick(0), s);\n"
            "}\n";
        if (!compileForTest(strings) || !argsLoadedAfterNestedCalls("callExt a8,@_printfln", 12))
            ok = false;

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// _handle_ (the executable's address, filled in on every entry) is
// declared by Parser::parse() itself, so it exists however a script is
// compiled -- the raw Parser path included, which used to reject it as
// undeclared (only parseScript()'s prelude declared it). A script that
// declares it itself, as v1-era scripts and test preludes do, still
// compiles, and the extra line in front of the script text does not move
// reported error lines.
static void runBuiltinHandleTest()
{
    const char *name = "_handle_ is declared for every script; own declaration accepted; error lines unchanged";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = true;

        const char *undeclared =
            "uint32_t saved;\n"
            "void main()\n"
            "{\n"
            "   saved = _handle_;\n"
            "}\n";
        if (!compileForTest(undeclared))
        {
            printf("       raw Parser path: _handle_ not declared\n");
            ok = false;
        }
        else
        {
            if (!textContains(content, "@__handle_"))
            {
                printf("       expected main() to read @__handle_\n");
                ok = false;
            }
            Binary bin = createBinary(&footer, &header, &content, false);
            if (bin.error.error)
            {
                printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                ok = false;
            }
        }

        const char *declared =
            "uint32_t _handle_;\n"
            "uint32_t saved;\n"
            "void main()\n"
            "{\n"
            "   saved = _handle_;\n"
            "}\n";
        if (!compileForTest(declared))
        {
            printf("       a script declaring _handle_ itself no longer compiles\n");
            ok = false;
        }

        // Still an error for any other name.
        if (compileForTest("int a;\nint a;\nvoid main()\n{\n}\n"))
        {
            printf("       duplicate global accepted\n");
            ok = false;
        }

        // `int a = ;` on line 3: reported on line 3 by both entry points.
        const char *broken = "void main()\n{\n   int a = ;\n}\n";
        compileForTest(broken);
        if (!Error.error || Error.token == NULL || Error.token->line != 3)
        {
            printf("       raw Parser path: error reported on line %d, expected 3\n",
                   (Error.error && Error.token) ? (int)Error.token->line : -1);
            ok = false;
        }
        {
            // parseScript() frees the compiler's state after a failed compile
            // too: the error's line is read from lastCompileError()
            ScriptExecutable exe = parseScript(broken);
            if (exe.isExeExists() || !lastCompileError().failed || lastCompileError().line != 3)
            {
                printf("       parseScript(): error reported on line %d, expected 3\n",
                       lastCompileError().failed ? lastCompileError().line : -1);
                ok = false;
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Regression test found via a purpose-written several-hundred-line script
// (test/host/fixtures/multi_effect_controller.sc, test/host/test_large_script.cpp)
// exercising `structArray[index].field` read from *outside* the struct's own
// methods -- a pattern none of the sc_examples corpus or this file's other
// struct tests happen to use (they only ever call struct-array methods, e.g.
// `Balls[i].updateBall()`). parser.cpp's TokenMember-on-a-pointer handling had
// an accidentally-live line (v1's ESPLiveScript.h:584 has the identical
// formula, but commented out/dead) that computed the per-element byte stride
// as `1000 * _total_size + v->sizes[i]` instead of leaving it as the struct's
// real total_size. For a 2-int-field struct (real size 8 bytes) this produces
// 1000*8+4=8004 -- not just wrong (multiplying an array index by the wrong
// stride computes a wrong address: silent memory corruption at runtime, not
// merely a compile error) but also large enough to overflow `movi`'s 12-bit
// (-2048..2047) immediate range, which is what actually surfaced it as an
// assembler error ("incorrect value 8004 should be between -2048 and 2047").
// Fixed by removing the errant line so this branch does nothing, exactly
// matching v1. Checks the *exact* stride value in the generated instruction
// stream (not just "does it assemble"), since a variant of this bug that
// stays under 2047 would otherwise assemble fine while still computing a
// wrong address.
static void runStructArrayFieldStrideTest()
{
    const char *name = "struct-array element field read from outside its methods (arr[i].field) uses the correct byte stride";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(
            "struct Foo{int a,b; Foo(){a=0;b=0;}};"
            "Foo arr[3];"
            "int readB(int i){return arr[i].b;}"
            "void main(){}");
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        bool ok = true;
        if (Error.error)
        {
            printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
            ok = false;
        }
        else
        {
            // The correct per-element stride for Foo (two int fields) is
            // 8 bytes -- look for "movi a<reg>,8" immediately followed by
            // a "mull" in the generated instruction stream (matching
            // visitnode.cpp's movi-then-mull index-scaling codegen at
            // ~line 678/2246); the pre-fix bug would instead emit
            // "movi a<reg>,8004" here (and fail to assemble at all, but
            // this check catches the underlying wrong-value bug directly,
            // not just its assembler-range side effect).
            // Matches the exact 3-instruction sequence visitnode.cpp emits
            // for this case (~line 678-680): "movi <reg>,<stride>", then
            // "mull ...", then "l32r <reg>,@_arr" -- so this can't
            // accidentally match some unrelated movi/mull pair elsewhere
            // in the script.
            bool foundCorrectStride = false;
            int wrongStrideSeen = -1;
            for (int i = 0; i + 2 < content.size(); i++)
            {
                char *line = content.getText(i);
                char *next = content.getText(i + 1);
                char *after = content.getText(i + 2);
                if (line == NULL || next == NULL || after == NULL)
                    continue;
                int reg = -1, imm = -1, src = -1;
                if (strncmp(next, "mull", 4) == 0 && strstr(after, "@_arr") != NULL &&
                    sscanf(line, "movi a%d,%d", &reg, &imm) == 2)
                {
                    if (imm == 8)
                        foundCorrectStride = true;
                    else
                        wrongStrideSeen = imm;
                }
                // allocateLoopRegisters() turns a movi of a power of two
                // and its mull into one shift
                if (strstr(next, "@_arr") != NULL && sscanf(line, "slli a%d,a%d,%d", &reg, &src, &imm) == 3)
                {
                    if (imm == 3)
                        foundCorrectStride = true;
                    else
                        wrongStrideSeen = 1 << imm;
                }
            }
            if (foundCorrectStride == false && wrongStrideSeen != -1)
            {
                printf("       found a wrong stride (movi ...,%d) instead of the correct 8 in the generated instructions\n",
                       wrongStrideSeen);
                ok = false;
            }
            else if (!foundCorrectStride)
            {
                printf("       did not find the expected 'movi a<reg>,8' / 'mull' (or 'slli ...,3') / 'l32r ...,@_arr' sequence in the generated instructions\n");
                ok = false;
            }

            Binary bin = createBinary(&footer, &header, &content, false);
            if (bin.error.error)
            {
                printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                ok = false;
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Regression test for a bug found while investigating a *different* fix
// (parser.cpp's method-call branch, ~line 2858, used to build a struct
// method call's self-pointer argument from the bare variable
// *declaration*, discarding any `[index]` expression already parsed
// onto current_node -- fixed by restoring a copy-current_node's-children
// loop that was sitting there commented out). That fix makes
// `arr[i].method()`'s self-pointer correctly compute `i * sizeof(elem)`
// via the same `movi <reg>,<stride>` / `mull` / `l32r <reg>,@_arr`
// sequence runStructArrayFieldStrideTest() above already verifies for
// plain field reads (visitnode.cpp's _visitglobalVariableNode/
// _visitlocalVariableNode, ~line 678/2246) -- but revealed a second,
// independent bug in the very next instruction, the one that actually
// combines that computed offset into the base address: it emits
//   addi a<X>,a<base>,<mull's destination register NUMBER>
// (an *immediate* add of e.g. 15, since asmInstructionsName[addi]'s
// template is "addi a%d,a%d,%d" -- a literal, not a register) instead of
//   add a<X>,a<base>,a<mull's destination register>
// (asmInstructionsName[add]'s template is "add a%d,a%d,a%d" -- all three
// are registers) which would add that register's actual runtime value.
// Confirmed live in BouncingBalls.ino's own `Balls[i].updateBall()`:
// every call resolves to `@_Balls + 15` regardless of `i` instead of
// `@_Balls + i*sizeof(ball)`. This test checks the *combining*
// instruction specifically (register_numl.get()'s value at that call
// site happens to be a real register number, so an "addi ...,<N>" bug
// and a legitimate "addi ...,<N>" for some unrelated small constant N
// look identical as bare text -- the only reliable way to tell them
// apart is cross-checking N against the specific register mull just
// wrote the real offset into, which is what this does), not just that
// the preceding stride computation is correct.
static void runStructArrayMethodSelfPointerTest()
{
    const char *name = "struct-array element method call (arr[i].method()) combines the computed index offset, not the register number as a literal";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(
            "struct Foo{int a,b; Foo(){a=0;b=0;} void bump(){a=a+1;}};"
            "Foo arr[3];"
            "void callBump(int i){arr[i].bump();}"
            "void main(){}");
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        bool ok = true;
        if (Error.error)
        {
            printf("       parse error=%d (%s)\n", Error.error, error_messages[Error.error]);
            ok = false;
        }
        else
        {
            int mullDestReg = -1;
            for (int i = 0; i + 2 < content.size(); i++)
            {
                char *line = content.getText(i);
                char *next = content.getText(i + 1);
                char *after = content.getText(i + 2);
                if (line == NULL || next == NULL || after == NULL)
                    continue;
                int reg = -1, imm = -1;
                int mullDest = -1, mullA = -1, mullB = -1;
                if (sscanf(line, "movi a%d,%d", &reg, &imm) == 2 && imm == 8 &&
                    sscanf(next, "mull a%d,a%d,a%d", &mullDest, &mullA, &mullB) == 3 &&
                    strstr(after, "@_arr") != NULL)
                {
                    mullDestReg = mullDest;
                    break;
                }
                // the same as one shift (see the field-read test above)
                if (sscanf(line, "slli a%d,a%d,%d", &mullDest, &mullA, &imm) == 3 && imm == 3 &&
                    strstr(next, "@_arr") != NULL)
                {
                    mullDestReg = mullDest;
                    break;
                }
            }
            if (mullDestReg == -1)
            {
                printf("       did not find the expected 'movi a<reg>,8' / 'mull' (or 'slli ...,3') / 'l32r ...,@_arr' sequence in the generated instructions\n");
                ok = false;
            }
            else
            {
                bool foundCorrectCombine = false;
                bool foundBuggyCombine = false;
                for (int i = 0; i < content.size(); i++)
                {
                    char *line = content.getText(i);
                    if (line == NULL)
                        continue;
                    int a = -1, b = -1, c = -1;
                    if (sscanf(line, "add a%d,a%d,a%d", &a, &b, &c) == 3 && c == mullDestReg)
                    {
                        foundCorrectCombine = true;
                        break;
                    }
                    if (sscanf(line, "addi a%d,a%d,%d", &a, &b, &c) == 3 && c == mullDestReg)
                    {
                        foundBuggyCombine = true;
                        break;
                    }
                }
                if (foundBuggyCombine)
                {
                    printf("       self-pointer combined via 'addi ...,%d' (the mull destination register's "
                           "NUMBER used as a literal immediate) instead of 'add ...,a%d' (that register's "
                           "actual runtime value)\n",
                           mullDestReg, mullDestReg);
                    ok = false;
                }
                else if (!foundCorrectCombine)
                {
                    printf("       did not find the expected 'add a<x>,a<base>,a%d' combining instruction\n", mullDestReg);
                    ok = false;
                }
            }

            Binary bin = createBinary(&footer, &header, &content, false);
            if (bin.error.error)
            {
                printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                ok = false;
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Exercises createExecutableFromBinary()/freeExecutable() (src/asm_execute.cpp)
// on a script with an external call, checking the load+relocate step
// completes and reports a start function -- without actually calling into
// the generated Xtensa code, which would crash immediately on a host CPU.
// runExecutable() itself is verified separately: see the QEMU-based check
// documented in test/qemu/README.md, which runs this exact relocation
// scheme against a real Xtensa CPU emulation and confirms the external
// call's result is correct end to end.
static void runLoadAndRelocateTest()
{
    const char *name = "load and relocate an external-call binary (execution itself is QEMU-verified, see test/qemu/)";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        // bindFunction() registers the host pointer findLink()/the loader
        // resolves at load time; the explicit `external` declaration in
        // the script itself is still needed for the assembler's header
        // reservation (see the known bindFunction-auto-declare gap noted
        // on the "generates executable binary: external function call"
        // test above).
        bindFunction((char *)"void", (char *)"setResult", (char *)"int", NULL);

        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup("external void setResult(int a); void main(){int a; a=7; setResult(a*6);}");
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        if (Error.error)
        {
            printf("       parse error=%d\n", Error.error);
            fflush(stdout);
            _exit(1);
        }

        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error)
        {
            printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
            fflush(stdout);
            _exit(1);
        }

        executable exe = createExecutableFromBinary(&bin);

        bool ok = true;
        if (exe.error.error)
        {
            printf("       loader error: %s\n", exe.error.error_message ? exe.error.error_message : "?");
            ok = false;
        }
        else if (exe.functions.size() == 0 || exe.start_program == NULL)
        {
            printf("       loader produced no callable function\n");
            ok = false;
        }
        else
        {
            printf("       loaded %d function(s), entry offset %u\n", exe.functions.size(), exe.functions.get(0).address);
        }

        freeExecutable(&exe);
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// A function declared with parameters gets exactly *one* header record
// (see asm_parser.cpp's createBinaryHeader and asm_execute.cpp's
// isWrapperRecord() comment for the argument-marshaling wrapper this
// project used to also generate, and why it doesn't anymore): the real
// function's own address, with the correct args_num and a valid
// variableaddress. This checks createExecutableFromBinary() decodes that
// one record correctly and that runExecutableWithArgs(ex, args, 1) can
// find it by args_num == 1. Doesn't call into the generated code --
// MiniXtensa can't interpret this script (it involves a call8, which it
// explicitly refuses -- see mini_xtensa.h), and calling on a host CPU
// would crash immediately regardless. Real execution is QEMU-verified:
// test/qemu/gen_fibonacci_arg.cpp runs this exact script with n=10 and
// confirms fib(10)==55 on a real Xtensa CPU emulation.
//
// The string-literal variant: a literal becomes a global, emitted into
// the header after the function was already compiled (per-function
// compile). It once landed between the function's ".global" and ".var"
// lines, and the record decoded with args_num 0.
static void runArgumentPassingLoadTest(const char *name, const char *script)
{
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(script);
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        if (Error.error)
        {
            printf("       parse error=%d\n", Error.error);
            fflush(stdout);
            _exit(1);
        }

        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error)
        {
            printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
            fflush(stdout);
            _exit(1);
        }

        executable exe = createExecutableFromBinary(&bin);

        bool ok = true;
        if (exe.error.error)
        {
            printf("       loader error: %s\n", exe.error.error_message ? exe.error.error_message : "?");
            ok = false;
        }
        else if (exe.functions.size() != 1)
        {
            printf("       expected 1 function record, got %d\n", exe.functions.size());
            ok = false;
        }
        else
        {
            globalcall *fn = exe.functions.getptr(0);
            if (fn->args_num != 1)
            {
                printf("       expected args_num==1, got %d\n", fn->args_num);
                ok = false;
            }
            else
            {
                printf("       found main(int): address=%u\n", fn->address);
            }
        }

        freeExecutable(&exe);
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// callFunction() (src/asm_execute.cpp) calls a *named*, non-main function
// directly and reads its return value back from a10. Checks the loader
// produces exactly one record named "fib", at its real address (see
// asm_execute.cpp's isWrapperRecord() comment: a parameterized function
// used to also get a second, argument-marshaling wrapper record, which
// this project no longer generates) -- the actual register-passing call
// is QEMU-verified: test/qemu/gen_named_function.cpp calls this exact
// script's fib(10) this way and confirms it returns 55 on a real Xtensa
// CPU emulation.
static void runNamedFunctionLoadTest()
{
    const char *name = "load a script with a named, non-main function and find its callable record (execution itself is QEMU-verified, see test/qemu/)";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(
            "int fib(int n){int a; a=0; int b; b=1; int i; "
            "for (i=0;i<n;i++) { int t; t=a+b; a=b; b=t; } return a;}"
            "void main(){int x; x=fib(10);}");
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        if (Error.error)
        {
            printf("       parse error=%d\n", Error.error);
            fflush(stdout);
            _exit(1);
        }

        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error)
        {
            printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
            fflush(stdout);
            _exit(1);
        }

        executable exe = createExecutableFromBinary(&bin);

        bool ok = true;
        if (exe.error.error)
        {
            printf("       loader error: %s\n", exe.error.error_message ? exe.error.error_message : "?");
            ok = false;
        }
        else
        {
            globalcall *fib = NULL;
            int fibCount = 0;
            for (int i = 0; i < exe.functions.size(); i++)
            {
                globalcall *gc = exe.functions.getptr(i);
                const char *label = gc->name;
                bool isFib = label[0] == '@' && label[1] == '_' &&
                             (strncmp(label + 2, "fib", 3) == 0 || strncmp(label + 3, "fib", 3) == 0);
                if (!isFib)
                    continue;
                fib = gc;
                fibCount++;
            }
            if (fib == NULL || fibCount != 1)
            {
                printf("       expected exactly one record named fib, found %d\n", fibCount);
                ok = false;
            }
            else
            {
                printf("       fib at offset %u\n", fib->address);
            }
        }

        freeExecutable(&exe);
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// asm_serialize.h's serializeBinary()/deserializeBinary() let a script be
// compiled once, flattened into a self-contained byte blob, saved
// somewhere (a file, flash, EEPROM), and loaded back later -- even by a
// process that has never seen the script source. This proves both
// halves of that story: (1) the round trip is byte-exact (writes to a
// real temp file, not just an in-memory buffer, so it also exercises
// actual file I/O), and (2) a *freshly bound* copy of the external names
// the script declares -- deliberately different host pointers than the
// ones in scope when it was compiled, via binding.h's replaceExternal(),
// simulating a second, independent sketch's own bindVariable()/
// bindFunction() calls -- still loads and produces the same function
// records. Real execution (proving the second "sketch"'s callback
// actually fires and its variable is actually read) is QEMU-verified
// instead: see test/qemu/gen_saveload.cpp, whose script uses simple
// arithmetic rather than the branching KeyboardCallback.ino-style logic
// this test was originally written with -- at the time, that combination
// reliably triggered what turned out to be nodetoken.cpp's old value-
// array children storage letting raw NodeToken* pointers dangle across a
// realloc (see nodetoken.h's comment on `children` for the fix, now
// applied). Left as simple arithmetic since re-verifying under QEMU
// isn't free and the simpler script already covers what this test is
// actually about (serialization + cross-process relocation).
static void runSaveLoadBinaryTest()
{
    const char *name = "save a compiled script to a file and load+relocate it under a different binding (execution itself is QEMU-verified, see test/qemu/)";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        int compileTimeKeyChar = 0;
        int compileTimeReportCalls = 0;
        bindVariable((char *)"int", (char *)"key_char", NULL, (void *)&compileTimeKeyChar);
        bindFunction((char *)"void", (char *)"report", (char *)"int", (void *)&compileTimeReportCalls);

        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(
            "external int key_char;"
            "external void report(int c);"
            "int keyboard(){int c; c=key_char+1;"
            "report(c);"
            "return c;}"
            "void main(){}");
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        if (Error.error)
        {
            printf("       parse error=%d\n", Error.error);
            fflush(stdout);
            _exit(1);
        }

        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error)
        {
            printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
            fflush(stdout);
            _exit(1);
        }

        uint32_t serializedSize = 0;
        uint8_t *serialized = serializeBinary(&bin, &serializedSize);
        bool ok = true;
        if (serialized == NULL)
        {
            printf("       serializeBinary failed\n");
            ok = false;
        }

        // Round-trip through an actual file, not just an in-memory buffer --
        // the realistic "save to storage, load elsewhere" path.
        char path[] = "/tmp/asmparser2_saveload_test_XXXXXX";
        if (ok)
        {
            int fd = mkstemp(path);
            if (fd < 0 || write(fd, serialized, serializedSize) != (ssize_t)serializedSize)
            {
                printf("       failed to write serialized binary to %s\n", path);
                ok = false;
            }
            if (fd >= 0)
                close(fd);
        }

        uint8_t *reloadedBytes = NULL;
        if (ok)
        {
            FILE *f = fopen(path, "rb");
            if (f == NULL)
            {
                printf("       failed to reopen %s\n", path);
                ok = false;
            }
            else
            {
                reloadedBytes = (uint8_t *)malloc(serializedSize);
                size_t got = fread(reloadedBytes, 1, serializedSize, f);
                fclose(f);
                if (got != serializedSize)
                {
                    printf("       short read from %s (%zu of %u bytes)\n", path, got, serializedSize);
                    ok = false;
                }
            }
            unlink(path);
        }

        if (ok && memcmp(reloadedBytes, serialized, serializedSize) != 0)
        {
            printf("       save/load round trip through a real file is not byte-exact\n");
            ok = false;
        }

        if (ok)
        {
            Binary reloadedBin = deserializeBinary(reloadedBytes, serializedSize);
            if (reloadedBin.error.error)
            {
                printf("       deserializeBinary error: %s\n",
                       reloadedBin.error.error_message ? reloadedBin.error.error_message : "?");
                ok = false;
            }
            else
            {
                // Simulate a second, independent sketch: same external
                // *names* already registered above, but point them at
                // different host storage -- proving relocation resolves
                // by name at load time, not anything fixed at compile
                // time.
                int loadTimeKeyChar = 0;
                int loadTimeReportCalls = 0;
                replaceExternal((char *)"key_char", (void *)&loadTimeKeyChar);
                replaceExternal((char *)"report", (void *)&loadTimeReportCalls);

                executable exe = createExecutableFromBinary(&reloadedBin);
                if (exe.error.error)
                {
                    printf("       loader error after reload: %s\n",
                           exe.error.error_message ? exe.error.error_message : "?");
                    ok = false;
                }
                else
                {
                    // No isWrapper check needed here anymore -- see
                    // asm_execute.cpp's isWrapperRecord() comment: with the
                    // wrapper mechanism's own ".global @__NAME"/marshaling
                    // body disabled (visitnode.cpp's _visitdefFunctionNode()),
                    // every function gets exactly one record, always the
                    // real, callable one.
                    globalcall *keyboardPlain = NULL;
                    for (int i = 0; i < exe.functions.size(); i++)
                    {
                        globalcall *gc = exe.functions.getptr(i);
                        const char *p2 = gc->name + 2;
                        if (p2[0] == '_')
                            p2++;
                        if (strncmp(p2, "keyboard", 8) == 0 && (p2[8] == '(' || p2[8] == 0))
                            keyboardPlain = gc;
                    }
                    if (keyboardPlain == NULL)
                    {
                        printf("       reloaded binary is missing keyboard's plain (callable) record\n");
                        ok = false;
                    }
                    else
                    {
                        printf("       reloaded and relocated: %d function records, keyboard at offset %u\n",
                               exe.functions.size(), keyboardPlain->address);
                    }
                    freeExecutable(&exe);
                }
            }
            freeBinary(&reloadedBin);
        }

        free(serialized);
        free(reloadedBytes);
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// arguments.h's Arguments/_arguments classes (ported from upstream
// ESPLiveScript's ESPLivescriptRuntime.h) let a caller build a typed,
// ordered list of int/float values instead of a raw int32_t[] -- see
// asm_execute.h's callFunction()/runExecutableWithArgs() Arguments
// overloads. Verifies the class itself (add/size/clear/types) and that
// the callFunction() overload finds the target function and doesn't
// crash; the int argument's marshaled *value* arriving correctly in
// a register is QEMU-verified elsewhere (test/qemu/'s named_function
// case uses the same direct-register-call path this overload delegates
// to). The float case specifically is NOT QEMU-verified: an attempt hit
// what looks like an unrelated QEMU-fork limitation (any float
// arithmetic/comparison instruction hangs the emulator, independent of
// argument passing) documented in test/qemu/README.md's "Not verified"
// section -- only host-structurally-verified here, i.e. this test
// confirms marshalArguments() reinterprets the float's bits and the call
// doesn't crash, not that the script reads the value back correctly.
static void runArgumentsClassTest()
{
    const char *name = "Arguments class builds a typed argument list and the callFunction() overload accepts it";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Arguments args;
        args.add(10);
        args.add(2.5f);
        bool ok = (args.size() == 2);
        if (ok)
        {
            _arguments a0 = args._args.get(0);
            _arguments a1 = args._args.get(1);
            ok = (a0.vartype == __int__ && a0.intval == 10 &&
                  a1.vartype == __float__ && a1.floatval == 2.5f);
            if (!ok)
                printf("       Arguments/_arguments basic add/size/type check failed\n");
        }
        else
        {
            printf("       Arguments::size() wrong after two add() calls\n");
        }

        args.clear();
        if (args.size() != 0)
        {
            printf("       Arguments::clear() didn't empty the list\n");
            ok = false;
        }

        if (ok)
        {
            Parser p;
            p.clean();
            content.clear();
            header.clear();
            footer.clear();

            Script s;
            char *buf = strdup("int add(int a, float b){return a;} void main(){}");
            s.addContent(buf);
            s.init();
            p.parse(&s, &__allTokens);
            if (Error.error)
            {
                printf("       parse error=%d\n", Error.error);
                ok = false;
            }
            else
            {
                Binary bin = createBinary(&footer, &header, &content, false);
                if (bin.error.error)
                {
                    printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                    ok = false;
                }
                else
                {
                    executable exe = createExecutableFromBinary(&bin);
                    if (exe.error.error)
                    {
                        printf("       loader error: %s\n", exe.error.error_message ? exe.error.error_message : "?");
                        ok = false;
                    }
                    else
                    {
                        Arguments callArgs;
                        callArgs.add(7);
                        callArgs.add(1.5f);
                        int32_t result = 0;
                        // Execution itself is a no-op off-target (see
                        // asm_execute.cpp's callXtensaDirect) -- this
                        // just checks the overload finds "add" and
                        // doesn't crash marshaling a mixed int/float
                        // argument list.
                        bool found = callFunction(&exe, "add", &callArgs, &result);
                        if (!found)
                        {
                            printf("       callFunction(Arguments overload) didn't find \"add\"\n");
                            ok = false;
                        }
                        freeExecutable(&exe);
                    }
                }
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// ScriptExecutable/parseScript() (script_executable.h) -- the v1-style
// convenience layer that collapses parse -> createBinary ->
// createExecutableFromBinary into one call, matching upstream's
// Parser::parseScript()/Executable::isExeExists()/Executable::execute().
// Found and fixed two real bugs building this (both reproduced and
// confirmed fixed under AddressSanitizer, not just by inspection):
// (1) `executable` (asm_types.h) holds vect<globalcall>/vect<jsonVariable>
// members; vect<T> has a destructor but no matching copy/move
// constructor or assignment operator (a pre-existing Rule-of-Three gap),
// so an early version of ScriptExecutable's move constructor that did
// `exe = other.exe` triggered the compiler-generated shallow copy,
// leaving two objects sharing one vect<T> backing-array pointer --
// whichever got destroyed first freed it out from under the other
// (heap-use-after-free in isWrapperRecord()). Fixed by deleting copy
// *and* move entirely and restructuring construction so `exe` is always
// direct-initialized from a prvalue call expression (guaranteed elided
// since C++17, so copy/move is never actually invoked) -- see the class
// comment in script_executable.h for the full reasoning. (2) An early
// version of parseScript() freed its strdup'd copy of the script text
// right after Parser::parse() returned, unconditionally -- but
// display_error() (called on a parse error) reads the offending line
// back out of that same buffer (Token::lineref points into it, never
// copied out the way a successfully-parsed token's text is), so freeing
// it before checking Error.error was a heap-use-after-free on the error
// path specifically. Fixed by moving the free() after display_error().
static void runScriptExecutableTest()
{
    const char *name = "ScriptExecutable/parseScript(): success, error, and two-independent-instances paths";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = true;

        // Success path: compiles, loads, execute() finds both main() and
        // a named function via callFunction() without crashing.
        {
            ScriptExecutable exec = parseScript(
                "int fact(int h){if(h==1){return 1;}return h*fact(h-1);}"
                "void main(){}");
            if (!exec.isExeExists())
            {
                printf("       success-path script unexpectedly failed to compile/load\n");
                ok = false;
            }
            else
            {
                if (!exec.execute("main"))
                {
                    printf("       execute(\"main\") didn't find main()\n");
                    ok = false;
                }
                Arguments args;
                args.add(6);
                int32_t result = 0;
                if (!exec.execute("fact", &args, &result))
                {
                    printf("       execute(\"fact\", Arguments) didn't find fact()\n");
                    ok = false;
                }
            }
        }

        // Error path: a script that fails to parse must not crash, and
        // isExeExists() must report false.
        {
            ScriptExecutable bad = parseScript("this is not valid syntax @#$");
            if (bad.isExeExists())
            {
                printf("       isExeExists() true for a script that should have failed to parse\n");
                ok = false;
            }
        }

        // Regression test: parseScript() prepends the same boilerplate
        // v1's real compile entrypoints always do (#define true/false,
        // uint32_t _handle_) -- an earlier version of this function
        // didn't, so a script using a bare `true`/`false` literal or
        // referencing _handle_ (both routine -- the latter is what
        // pinInterrupt(_handle_, "fn", pin) needs, see KeyboardCallback-
        // style scripts) failed to compile with a confusing "impossible
        // to find variable declaration" for something the script never
        // declared itself. No external binding needed here -- just
        // referencing _handle_ as a plain variable is enough to prove
        // it's declared.
        {
            ScriptExecutable exec = parseScript(
                "void main(){"
                "   uint32_t y = _handle_;"
                "   bool b = true;"
                "   bool c = false;"
                "}");
            if (!exec.isExeExists())
            {
                printf("       script using true/false/_handle_ (no explicit declaration) failed to compile\n");
                ok = false;
            }
        }

        // Two independent instances (each its own parseScript() call, not
        // a copy/move of one into the other -- see the class comment on
        // why that's deliberately not supported) coexist and are each
        // destroyed cleanly.
        {
            ScriptExecutable a = parseScript("void main(){}");
            ScriptExecutable b = parseScript("int fib(int n){return n;} void main(){}");
            if (!a.isExeExists() || !b.isExeExists())
            {
                printf("       two independent ScriptExecutables in the same scope didn't both load\n");
                ok = false;
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// `json "path" as <type> name;` (parser.cpp's jsonBindingNode handling,
// ported from upstream ESPLiveScript's ESPLiveScript.h/execute_asm.h)
// lets a script variable be populated from a JSON document at execution
// time. Verifies the structural half -- parsing, assembling, loading,
// and the relocation header round trip populating executable.jsonVars
// with the right path/address/type -- which needs no ArduinoJson
// dependency at all (see asm_types.h's jsonVariable comment). The other
// half -- updateJsonParameters() actually parsing a JSON document and
// writing values into the data segment -- needs __JSON_OPTION__ and
// ArduinoJson, and is verified separately: see test/host/test_json.cpp.
static void runJsonBindingStructureTest()
{
    const char *name = "json \"path\" as <type> name; parses, assembles, and populates executable.jsonVars with the right path/address/type";
    printf("RUNNING: %s\n", name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0)
    {
        Parser p;
        p.clean();
        content.clear();
        header.clear();
        footer.clear();

        Script s;
        char *buf = strdup(
            "json \"wifi.ssid\" as int myInt;\n"
            "json \"wifi.count\" as float myFloat;\n"
            "void main(){myInt=myInt+1;}\n");
        s.addContent(buf);
        s.init();
        p.parse(&s, &__allTokens);

        bool ok = true;
        if (Error.error)
        {
            printf("       parse error=%d\n", Error.error);
            ok = false;
        }
        else
        {
            Binary bin = createBinary(&footer, &header, &content, false);
            if (bin.error.error)
            {
                printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
                ok = false;
            }
            else
            {
                executable exe = createExecutableFromBinary(&bin);
                if (exe.error.error)
                {
                    printf("       loader error: %s\n", exe.error.error_message ? exe.error.error_message : "?");
                    ok = false;
                }
                else if (exe.jsonVars.size() != 2)
                {
                    printf("       expected 2 jsonVars, got %d\n", exe.jsonVars.size());
                    ok = false;
                }
                else
                {
                    jsonVariable jv0 = exe.jsonVars.get(0);
                    jsonVariable jv1 = exe.jsonVars.get(1);
                    if (strcmp(jv0.json, "wifi.ssid") != 0 || jv0.type != __int__)
                    {
                        printf("       jsonVars[0] wrong: path=\"%s\" type=%d\n", jv0.json, jv0.type);
                        ok = false;
                    }
                    if (strcmp(jv1.json, "wifi.count") != 0 || jv1.type != __float__)
                    {
                        printf("       jsonVars[1] wrong: path=\"%s\" type=%d\n", jv1.json, jv1.type);
                        ok = false;
                    }
                    if (jv0.address == jv1.address)
                    {
                        printf("       jsonVars[0] and [1] shouldn't share the same address\n");
                        ok = false;
                    }

                    // The default build has no __JSON_OPTION__ (see
                    // json_binding.h) -- updateJsonParameters() should
                    // still be safely callable, just reporting an error
                    // for a non-empty json string instead of silently
                    // doing nothing.
                    asm_error_message_struct res = updateJsonParameters(&exe, "{}");
                    if (res.error == 0)
                    {
                        printf("       expected updateJsonParameters() to report an error without __JSON_OPTION__\n");
                        ok = false;
                    }
                    asm_error_message_struct res2 = updateJsonParameters(&exe, NULL);
                    if (res2.error != 0)
                    {
                        printf("       updateJsonParameters(NULL) should always be a no-op success\n");
                        ok = false;
                    }

                    freeExecutable(&exe);
                }
            }
        }

        fflush(stdout);
        _exit(ok ? 0 : 1);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
    {
        failed++;
        printf("[CRASH] %s (signal %d)\n", name, WTERMSIG(status));
    }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// lastCompileError(): what a failed parseScript() reports to the sketch,
// and that a compile that works clears it.
static void runCompileErrorReportTest()
{
    const char *name = "lastCompileError(): message, line, position and source line of a failed compile";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    struct Case
    {
        const char *script, *message, *source;
        int line, position;
    } cases[] = {
        {"void main()\n{\n   int a = 3;\n   b = a + 1;\n}\n", "Impossible to find variable declaration", "   b = a + 1;", 4, 4},
        {"void main()\n{\n   int a = 3\n   a = a + 1;\n}\n", "Expecting ;", "   a = a + 1;", 4, 4},
    };
    for (int i = 0; i < 2; i++)
    {
        ScriptExecutable exec = parseScript(cases[i].script);
        const CompileError &e = lastCompileError();
        if (exec.isExeExists() || !e.failed || strcmp(e.message, cases[i].message) != 0 ||
            e.line != cases[i].line || e.position != cases[i].position || strcmp(e.sourceLine, cases[i].source) != 0)
        {
            printf("       case %d: failed=%d message=\"%s\" line=%d position=%d source=\"%s\"\n", i, e.failed,
                   e.message, e.line, e.position, e.sourceLine);
            ok = false;
        }
    }
    ScriptExecutable good = parseScript("void main()\n{\n   int a = 3;\n}\n");
    if (!good.isExeExists() || lastCompileError().failed)
    {
        printf("       a script that compiles left lastCompileError().failed set\n");
        ok = false;
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Globals past 64KB: the data size is 32 bits, through compiling and a
// save/load round trip (serializeBinary() writes it on 2 bytes, or as
// 0xFFFF + 4 bytes when it does not fit).
static void runLargeGlobalsTest()
{
    const char *name = "globals past 64KB: 32-bit data size, kept by serialize/deserialize";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    const char *script = "uint8_t copy[480, 800];\nuint8_t line1[800];\nvoid main()\n{\n   copy[479, 799] = 1;\n   line1[0] = 2;\n}\n";
    if (!compileForTest(script))
        ok = false;
    else
    {
        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error || bin.data_size < 480 * 800 + 800)
        {
            printf("       data_size %u, expected at least %u\n", (unsigned)bin.data_size, 480u * 800u + 800u);
            ok = false;
        }
        else
        {
            uint32_t size = 0;
            uint8_t *buf = serializeBinary(&bin, &size);
            Binary back = deserializeBinary(buf, size);
            if (back.error.error || back.data_size != bin.data_size ||
                back.tmp_instruction_size != bin.tmp_instruction_size || back.function_size != bin.function_size)
            {
                printf("       round trip: data_size %u -> %u\n", (unsigned)bin.data_size, (unsigned)back.data_size);
                ok = false;
            }
            free(buf);
            freeBinary(&back);
        }
        freeBinary(&bin);
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Code past 64KB: the assembler's sizes were 16 bits, so a large script's
// code size wrapped round, its buffer came out too small and the
// assembler wrote past it (a crash, or a label "not found"). The sizes
// are 32 bits now; a .bin of such code keeps them after an escape, and
// a .bin read back gives the same code.
static void runLargeCodeTest()
{
    const char *name = "code past 64KB: 32-bit code sizes, kept by serialize/deserialize and the stream reader";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    // many functions, each a few hundred bytes of code
    std::string script = "int acc;\n";
    for (int f = 0; f < 200; f++)
    {
        script += "int work" + std::to_string(f) + "(int a, int b)\n{\n   int s = 0;\n";
        for (int k = 0; k < 24; k++)
            script += "   s = s + a * " + std::to_string(k + 1) + " - b / " + std::to_string(k + 2) + ";\n";
        script += "   return s;\n}\n";
    }
    script += "int main()\n{\n";
    for (int f = 0; f < 200; f++)
        script += "   acc = acc + work" + std::to_string(f) + "(" + std::to_string(f) + ", 3);\n";
    script += "   return acc;\n}\n";
    if (!compileForTest(script.c_str()))
        ok = false;
    else
    {
        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error || bin.instruction_size <= 0xFFFF)
        {
            printf("       error %d, instruction_size %u (expected past 64KB)\n", bin.error.error,
                   (unsigned)bin.instruction_size);
            ok = false;
        }
        else
        {
            uint32_t size = 0;
            uint8_t *buf = serializeBinary(&bin, &size);
            Binary back = deserializeBinary(buf, size);
            if (back.error.error || back.instruction_size != bin.instruction_size ||
                back.tmp_instruction_size != bin.tmp_instruction_size || back.function_size != bin.function_size ||
                memcmp(back.binary_data, bin.binary_data, bin.tmp_instruction_size) != 0)
            {
                printf("       round trip: instruction_size %u -> %u\n", (unsigned)bin.instruction_size,
                       (unsigned)back.instruction_size);
                ok = false;
            }
            // the header as the streaming loader reads it
            struct Cursor
            {
                const uint8_t *p;
                uint32_t left;
            } cur = {buf, size};
            Binary head;
            readBinaryHeader(
                [](void *ctx, uint8_t *dst, size_t len) -> size_t {
                    Cursor *c = (Cursor *)ctx;
                    size_t n = len < c->left ? len : c->left;
                    memcpy(dst, c->p, n);
                    c->p += n;
                    c->left -= (uint32_t)n;
                    return n;
                },
                &cur, &head);
            if (head.error.error || head.instruction_size != bin.instruction_size ||
                head.tmp_instruction_size != bin.tmp_instruction_size)
            {
                printf("       stream header: instruction_size %u\n", (unsigned)head.instruction_size);
                ok = false;
            }
            free(buf);
            freeBinary(&back);
        }
        freeBinary(&bin);
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// Indexing a pointer variable loads the pointer first: `led16[i]` with
// `external uint16_t *led16;` (bound to the address of a host pointer),
// or a global `uint16_t *gp;`. An array (`uint16_t arr[8];`) is indexed
// from its own address. Both pointer cases used to index from the
// pointer's own storage, writing over whatever followed it.
static void runPointerIndexTest()
{
    const char *name = "p[i] on a T* variable loads the pointer first; arrays are indexed directly";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    static uint16_t *hostBuf = NULL;
    bindVariable((char *)"uint16_t *", (char *)"testPtr16", NULL, (void *)&hostBuf);
    // declared explicitly: equivalence tests further down drive the
    // parser without parse()'s own reset, which an auto-declared external
    // (a bound name used undeclared) would leave state behind for
    const char *script = "external uint16_t *testPtr16;\nuint16_t *gp;\nuint16_t arr[8];\nvoid main()\n{\n   int i = 3;\n   testPtr16[i] = 7;\n   gp[i] = 8;\n   arr[i] = 9;\n}\n";
    bool compiled = compileForTest(script);
    bool ok = compiled;
    int derefs = 0, arrayLoads = 0;
    for (int i = 0; ok && i + 1 < content.size(); i++)
    {
        char *line = content.getText(i);
        char *next = content.getText(i + 1);
        int r1 = -1, r2 = -2, r3 = -3;
        bool base = strstr(line, "@_ext_testPtr16") != NULL || strstr(line, "@_gp") != NULL;
        if (base && sscanf(next, "l32i a%d,a%d,%d", &r1, &r2, &r3) == 3 && r1 == r2 && r3 == 0)
            derefs++;
        if (strstr(line, "@_arr") != NULL && strncmp(next, "l32i", 4) == 0)
            arrayLoads++;
    }
    if (ok && (derefs != 2 || arrayLoads != 0))
    {
        printf("       pointer loads %d (expected 2), loads after the array's address %d (expected 0)\n", derefs,
               arrayLoads);
        ok = false;
    }
    if (compiled)
    {
        // consumes the generated text, as every other test leaves it
        Binary bin = createBinary(&footer, &header, &content, false);
        if (bin.error.error)
        {
            printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
            ok = false;
        }
        freeBinary(&bin);
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// consumes the generated text, as every other test leaves it
static bool assembleForTest()
{
    Binary bin = createBinary(&footer, &header, &content, false);
    bool ok = !bin.error.error;
    if (!ok)
        printf("       assembler error: %s\n", bin.error.error_message ? bin.error.error_message : "?");
    freeBinary(&bin);
    return ok;
}

struct HostMix
{
    char a;
    int32_t b;
    uint16_t c;
    char d;
    float e;
    uint8_t f;
};

static void runStructLayoutTest()
{
    const char *name = "structs use C's layout; bindStruct() defines a host struct for every script";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;

    // 1. member offsets and sizeof are C's
    const char *mix = "struct HostMix { char a; int b; uint16_t c; char d; float e; uint8_t f; };\nHostMix m;\nvoid main(){ m.e = 1.5; }\n";
    if (!compileForTest(mix))
        ok = false;
    else
    {
        int k = findStruct((char *)"HostMix");
        varType *v = k > -1 ? _userDefinedTypes.getptr(k) : NULL;
        size_t expected[6] = {offsetof(HostMix, a), offsetof(HostMix, b), offsetof(HostMix, c),
                              offsetof(HostMix, d), offsetof(HostMix, e), offsetof(HostMix, f)};
        if (v == NULL || v->_varSize != sizeof(HostMix))
        {
            printf("       sizeof %d, C says %d\n", v ? v->_varSize : -1, (int)sizeof(HostMix));
            ok = false;
        }
        for (int i = 0; v != NULL && i < 6; i++)
            if (v->starts[i] != expected[i])
            {
                printf("       member %d at %d, C says %d\n", i, v->starts[i], (int)expected[i]);
                ok = false;
            }
        ok = assembleForTest() && ok;
    }

    // 2. a bound struct needs no definition in the script
    static struct { char key; char val; } hostKey = {'a', 4};
    bindStruct("struct BoundKey { char key; char val; };");
    bindVariable((char *)"BoundKey", (char *)"boundKey", NULL, (void *)&hostKey);
    if (!compileForTest("external BoundKey boundKey;\nint main(){ return boundKey.val; }\n") || !assembleForTest())
    {
        printf("       bound struct not usable without a definition\n");
        ok = false;
    }

    // 3. repeating it identically is accepted
    if (!compileForTest("struct BoundKey { char key; char val; };\nexternal BoundKey boundKey;\nint main(){ return boundKey.key; }\n") ||
        !assembleForTest())
    {
        printf("       identical repeated definition refused\n");
        ok = false;
    }

    // 4. a different definition is an error
    if (compileForTest("struct BoundKey { int key; char val; };\nint main(){ return 0; }\n") ||
        Error.error != structRedefined)
    {
        printf("       differing definition: error %d, expected %d\n", Error.error, (int)structRedefined);
        ok = false;
    }

    // 5. reported lines are still the script's own
    if (compileForTest("void main()\n{\n   int x = ;\n}\n") || Error.token == NULL || Error.token->line != 3)
    {
        printf("       error line %d, expected 3\n", Error.token ? Error.token->line : -1);
        ok = false;
    }

    // 6. an array of a bound struct steps over whole structs (8 bytes),
    //    not over the field's size
    static char hostRecs[4 * 8];
    bindStruct("struct BoundRec { char a; int b; };");
    bindVariable((char *)"BoundRec", (char *)"boundRecs", (char *)"[4]", (void *)hostRecs);
    if (!compileForTest("external BoundRec boundRecs[4];\nint main(){ int i = 1; boundRecs[i].b = 5; return boundRecs[i].a; }\n"))
        ok = false;
    else
    {
        int strides = 0;
        for (int i = 0; i < content.size(); i++)
        {
            int d = -1, r = -1, k = -1;
            if (sscanf(content.getText(i), "slli a%d,a%d,%d", &d, &r, &k) == 3 && k == 3)
                strides++;
        }
        if (strides != 2)
        {
            printf("       %d index scalings by 8 (expected 2, one per access)\n", strides);
            ok = false;
        }
        ok = assembleForTest() && ok;
    }

    binded_structs.clear();
    Error.error = 0;
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static bool hasLine(const char *prefix)
{
    for (int i = 0; i < content.size(); i++)
        if (strncmp(content.getText(i), prefix, strlen(prefix)) == 0)
            return true;
    return false;
}

static void runStructArgumentsTest()
{
    const char *name = "structs and pointers as arguments: by value, by pointer, ->, &, *p; errors";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;

    // a pointer as first parameter was a register variable: p[1] = 5
    // became `movi a2,5`, overwriting the pointer instead of storing
    if (!compileForTest("int arr[4];\nvoid f(int *p){ p[1] = 5; }\nvoid main(){ f(arr); }\n"))
        ok = false;
    else
    {
        if (!hasLine("s32i") || hasLine("movi a2,5"))
        {
            printf("       p[1] = 5 does not store through p\n");
            ok = false;
        }
        ok = assembleForTest() && ok;
    }

    // every form compiles and assembles (their results are checked
    // against GCC in test/qemu_full/StructArguments)
    const char *forms =
        "struct P { char c; int x; uint16_t h; };\nP g;\nP arr[3];\n"
        "int byValue(P s){ s.x = s.x + 1; return s.x + s.h + s.c; }\n"
        "void byPointer(P *p){ p->x = 7; p[1].h = 9; p.c = 1; }\n"
        "int through(P *p){ byPointer(&p[1]); return byValue(p[0]); }\n"
        "void main(){ P loc; int a = byValue(g) + byValue(arr[2]) + byValue(loc);\n"
        "   byPointer(&g); byPointer(arr); byPointer(&arr[1]); byPointer(&loc); a = a + through(arr);\n"
        "   int *q = &g.x; *q = 11; a = a + *q; }\n";
    if (!compileForTest(forms) || !assembleForTest())
    {
        printf("       the struct argument forms don't compile\n");
        ok = false;
    }

    struct
    {
        const char *script;
        int error;
    } errors[] = {
        {"void main(){ int x = 3; int *p = &x; }\n", addressNotPossible},
        {"int g;\nvoid main(){ int r = *g; }\n", derefNotPointer},
        {"struct O { int v; CRGB col; };\nvoid f(O *o){ int r = o->col; }\n", pointerMemberType},
        {"struct P { int x; };\nvoid f(int a, int b, int c, int d, int e, int f2, P s){ }\n", structArgument},
    };
    for (int i = 0; i < 4; i++)
    {
        if (compileForTest(errors[i].script) || Error.error != errors[i].error)
        {
            printf("       error case %d: error %d, expected %d\n", i, Error.error, errors[i].error);
            ok = false;
        }
    }
    Error.error = 0;
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// as a library would define them: the sketch can't use SCRIPT_STRUCT
struct LibKey
{
    unsigned char key_char;
    unsigned char key_code;
};
typedef struct
{
    char a;
    int32_t b;
    uint16_t c;
    bool d;
    float e;
    int16_t f;
} LibMix;

static void runBindStructMacroTest()
{
    const char *name = "BIND_STRUCT: a struct from a library, defined from its C type and checked against its layout";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;

    if (!BIND_STRUCT(LibKey, key_char, key_code) ||
        strcmp(binded_structs[binded_structs.size() - 1], "struct LibKey { uint8_t key_char; uint8_t key_code; };\n") != 0)
    {
        printf("       LibKey: %s\n", binded_structs.size() ? binded_structs[binded_structs.size() - 1] : "not bound");
        ok = false;
    }
    if (!BIND_STRUCT(LibMix, a, b, c, d, e, f))
        ok = false;
    static LibKey hostKey;
    static LibMix hostMix;
    bindVariable((char *)"LibKey", (char *)"libKey", NULL, (void *)&hostKey);
    bindVariable((char *)"LibMix", (char *)"libMix", NULL, (void *)&hostMix);
    if (!compileForTest("external LibKey libKey;\nexternal LibMix libMix;\n"
                        "int main(){ libMix.f = libKey.key_code; return libMix.b + libKey.key_char; }\n"))
        ok = false;
    else
    {
        varType *v = _userDefinedTypes.getptr(findStruct((char *)"LibMix"));
        size_t expected[6] = {offsetof(LibMix, a), offsetof(LibMix, b), offsetof(LibMix, c),
                              offsetof(LibMix, d), offsetof(LibMix, e), offsetof(LibMix, f)};
        for (int i = 0; i < 6; i++)
            if (v->starts[i] != expected[i])
            {
                printf("       LibMix field %d at %d, C says %d\n", i, v->starts[i], (int)expected[i]);
                ok = false;
            }
        if (v->_varSize != sizeof(LibMix))
        {
            printf("       LibMix: %d bytes, C says %d\n", v->_varSize, (int)sizeof(LibMix));
            ok = false;
        }
        ok = assembleForTest() && ok;
    }

    // a field left out or out of order: refused, nothing bound
    int before = binded_structs.size();
    if (BIND_STRUCT(LibMix, a, b, c, d, e) || BIND_STRUCT(LibMix, b, a, c, d, e, f) || binded_structs.size() != before)
    {
        printf("       an incomplete or reordered field list was bound\n");
        ok = false;
    }

    binded_structs.clear();
    Error.error = 0;
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static int countLines(const char *prefix)
{
    int n = 0;
    for (int i = 0; i < content.size(); i++)
        if (strncmp(content.getText(i), prefix, strlen(prefix)) == 0)
            n++;
    return n;
}

static void runConstantIndexAndFormatTest()
{
    const char *name = "constant indexes in the instruction offset; by-value copies skip padding; floats to printf; Function not found details";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;

    // arr[3] and p[2].x: the offset is in the instruction, no index maths
    if (!compileForTest("struct P { char c; int x; uint16_t h; };\nint arr[8];\n"
                        "int f(P *p){ p[2].x = 7; return p[1].x; }\n"
                        "int main(){ arr[3] = 5; return arr[3]; }\n"))
        ok = false;
    else
    {
        bool storeArr = false, loadArr = false, storeP = false, loadP = false;
        for (int i = 0; i < content.size(); i++)
        {
            const char *l = content.getText(i);
            storeArr |= strncmp(l, "s32i", 4) == 0 && strstr(l, ",12") != NULL;
            loadArr |= strncmp(l, "l32i", 4) == 0 && strstr(l, ",12") != NULL;
            storeP |= strncmp(l, "s32i", 4) == 0 && strstr(l, ",a2,28") != NULL;
            loadP |= strncmp(l, "l32i", 4) == 0 && strstr(l, ",a2,16") != NULL;
        }
        if (!storeArr || !loadArr || !storeP || !loadP || hasLine("mull") || hasLine("slli"))
        {
            printf("       constant indexes are still computed at run time\n");
            for (int i = 0; i < content.size(); i++)
                printf("         %s\n", content.getText(i));
            ok = false;
        }
        ok = assembleForTest() && ok;
    }

    // by value: 3 fields copied, the 3 padding components skipped
    if (!compileForTest("struct P { char c; int x; uint16_t h; };\nint byValue(P s){ return s.c + s.x + s.h; }\n"))
        ok = false;
    else
    {
        int loads = countLines("l8ui") + countLines("l16ui") + countLines("l32i");
        if (loads != 3)
        {
            printf("       by-value copy: %d loads, expected 3\n", loads);
            ok = false;
        }
        ok = assembleForTest() && ok;
    }

    // printfln("%f", x): the float reaches a11 (it used to pass nothing)
    if (!compileForTest("float g = 1.5;\nvoid main(){ float x = g * 2.0; printfln(\"%f\", x); }\n"))
        ok = false;
    else
    {
        // (straight, or through the register it waits in; its value is
        // checked by test/fuzz's regressions float_varargs_ordered...)
        if (!hasLine("rfr a11,") && !(hasLine("rfr a") && (hasLine("mov a11,") || hasLine("movr a11,"))))
        {
            printf("       the float argument doesn't reach a11\n");
            ok = false;
        }
        ok = assembleForTest() && ok;
    }

    // Function not found says what was looked for and what exists
    if (compileForTest("struct P { int x; };\nP g;\nvoid setTag(P *p, char t){ }\nvoid main(){ setTag(&g, 90); }\n") ||
        Error.error != functionnotfound ||
        strcmp(error_detail, "setTag(P *, number); there is setTag(P *, char)") != 0)
    {
        printf("       detail: \"%s\"\n", error_detail);
        ok = false;
    }
    if (compileForTest("void main(){ blink(3); }\n") ||
        strcmp(error_detail, "blink(number); no function has that name") != 0)
    {
        printf("       detail: \"%s\"\n", error_detail);
        ok = false;
    }
    Error.error = 0;
    error_detail[0] = 0;
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static void runManyArgumentsTest()
{
    const char *name = "printfln with more than six values: the 7th on reach the stack; a string as 5th value keeps its address";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    // 8 values: the 7th and 8th go at a1+0 and a1+4, where the called
    // function reads them (frame-slot promotion used to delete the stores)
    if (!compileForTest("int steps[3];\nvoid main(){ printfln(\"%d %d %d %d %d %d %d\", 1, 2, 3, 4, 5, steps[1], steps[2]); }\n"))
        ok = false;
    else
    {
        bool at0 = false, at4 = false;
        for (int i = 0; i < content.size(); i++)
        {
            const char *l = content.getText(i);
            at0 |= strncmp(l, "s32i", 4) == 0 && strstr(l, ",a1,0") != NULL;
            at4 |= strncmp(l, "s32i", 4) == 0 && strstr(l, ",a1,4") != NULL;
        }
        if (!at0 || !at4)
        {
            printf("       7th/8th values stored at a1+0: %d, a1+4: %d\n", at0, at4);
            ok = false;
        }
        ok = assembleForTest() && ok;
    }
    // "Args" in a function's name is a name, not printf's `...`: withArgs()
    // used to be taken as variadic and to match any function named with...
    if (!compileForTest("int acc;\nvoid withArgs(int a, int b){ acc = a + b; }\nvoid withJson(){ acc = 1; }\n"
                        "void main(){ withJson(); withArgs(1, 2); }\n"))
        ok = false;
    else
    {
        if (!hasLine("call8 @_withJson()") || !hasLine("call8 @_withArgs(num|num)"))
        {
            printf("       a call doesn't reach its own function\n");
            ok = false;
        }
        ok = assembleForTest() && ok;
    }
    // v1's dsiplayicon.sc: a uint8_t array to a char * parameter, a CRGB
    // array to a CRGB * one (its signature said "void *")
    if (!compileForTest("uint8_t pic[4];\nCRGB pal[2];\nint n;\n"
                        "void show(char *p, CRGB *c){ n = p[1]; }\n"
                        "void bytes(uint8_t *p){ n = p[0]; }\n"
                        "void main(){ show(pic, pal); bytes(pic); }\n"))
        ok = false;
    else
    {
        if (!hasLine("call8 @_show(char*|CRGB*)") || !hasLine("call8 @_bytes(num*)"))
        {
            printf("       uint8_t[] / CRGB[] arguments don't reach their functions\n");
            ok = false;
        }
        ok = assembleForTest() && ok;
    }
    // a CRGB's red, green and blue are members (they once read past the
    // structure table and rebooted the board); one it hasn't is an error
    if (!compileForTest("external CRGB crgbLeds[4];\nvoid main(){ crgbLeds[3].red = 255; }\n"))
    {
        printf("       crgbLeds[3].red: error %d, expected none\n", Error.error);
        ok = false;
    }
    Error.error = 0;
    if (compileForTest("external CRGB crgbLeds[4];\nvoid main(){ crgbLeds[3].alpha = 255; }\n") ||
        Error.error != memberdoesnotexist)
    {
        printf("       crgbLeds[3].alpha: error %d, expected %d\n", Error.error, (int)memberdoesnotexist);
        ok = false;
    }
    Error.error = 0;
    // two CRGB compared: an error (only the blue was compared); pointers
    // and members are compared as usual
    if (compileForTest("CRGB crgbLeds[4];\nint n;\nvoid main(){ if (crgbLeds[1] == CRGB(1, 2, 3)) { n = 1; } }\n") ||
        Error.error != crgbCompare)
    {
        printf("       crgbLeds[1] == CRGB(1, 2, 3): error %d, expected %d\n", Error.error, (int)crgbCompare);
        ok = false;
    }
    Error.error = 0;
    if (!compileForTest("CRGB crgbLeds[4];\nint n;\nvoid main(){ CRGB *p = crgbLeds; if (p == &crgbLeds[1] || crgbLeds[1].red == 3) { n = 1; } }\n"))
    {
        printf("       CRGB pointers and members compared: error %d\n", Error.error);
        ok = false;
    }
    Error.error = 0;
    // a char array as 5th value: parked in a stack slot, reloaded whole
    // (it used to come back through l8ui, one byte of the address)
    if (!compileForTest("int n;\nchar color[12];\nvoid main(){ printfln(\"%d %d %d %s\", n, n, n, color); }\n"))
        ok = false;
    else
    {
        if (hasLine("l8ui"))
        {
            printf("       the string's address is reloaded with l8ui\n");
            ok = false;
        }
        ok = assembleForTest() && ok;
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static void runUnsizedArrayTest()
{
    const char *name = "an unsized array name[] is indexed directly, a T* is dereferenced";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    static uint8_t hostRaw[16];
    static uint8_t *hostPtr = hostRaw;
    bindVariable((char *)"uint8_t", (char *)"unsizedRaw", (char *)"[]", (void *)hostRaw);
    bindVariable((char *)"uint8_t *", (char *)"unsizedPtr", NULL, (void *)&hostPtr);
    bool ok = compileForTest("external uint8_t unsizedRaw[];\nexternal uint8_t *unsizedPtr;\n"
                             "void main(){ int i = 2; unsizedRaw[i] = 1; unsizedPtr[i] = 2; }\n");
    int derefs = 0;
    bool rawDeref = false;
    for (int i = 0; ok && i + 1 < content.size(); i++)
    {
        const char *l = content.getText(i), *n = content.getText(i + 1);
        int r1 = -1, r2 = -2, r3 = -3;
        bool deref = sscanf(n, "l32i a%d,a%d,%d", &r1, &r2, &r3) == 3 && r1 == r2 && r3 == 0;
        if (strstr(l, "@_ext_unsizedRaw") != NULL && deref)
            rawDeref = true;
        if (strstr(l, "@_ext_unsizedPtr") != NULL && deref)
            derefs++;
    }
    if (ok && (rawDeref || derefs != 1))
    {
        printf("       unsized array dereferenced: %d, pointer dereferenced: %d (expected 0 and 1)\n", rawDeref, derefs);
        ok = false;
    }
    if (ok)
        ok = assembleForTest();
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static void runPointerDimensionsTest()
{
    const char *name = "a pointer binding with the script's dimensions: leds[y, x] and leds[i] through the pointer; indexing a single value is an error";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    static uint8_t pixels[12 * 3];
    static uint8_t *pixelPtr = pixels;
    bindVariable((char *)"CRGB *", (char *)"dimLeds", NULL, (void *)&pixelPtr);
    // declared with dimensions: each access loads the pointer, then indexes
    if (!compileForTest("external CRGB dimLeds[3, 4];\nvoid main(){ CRGB c; int x = 1; int y = 2; dimLeds[y, x] = c; dimLeds[x] = c; }\n"))
        ok = false;
    else
    {
        int derefs = 0;
        for (int i = 0; i + 1 < content.size(); i++)
        {
            int r1 = -1, r2 = -2, r3 = -3;
            if (strstr(content.getText(i), "@_ext_dimLeds") != NULL &&
                sscanf(content.getText(i + 1), "l32i a%d,a%d,%d", &r1, &r2, &r3) == 3 && r1 == r2 && r3 == 0)
                derefs++;
        }
        if (derefs != 2)
        {
            printf("       pointer loaded %d times, expected 2\n", derefs);
            ok = false;
        }
        ok = assembleForTest() && ok;
    }
    // not declared: leds[i] through the pointer works, leds[y, x] has no dimensions
    if (!compileForTest("void main(){ CRGB c; dimLeds[3] = c; }\n") || !assembleForTest())
    {
        printf("       dimLeds[3] without a declaration doesn't compile\n");
        ok = false;
    }
    if (compileForTest("void main(){ CRGB c; dimLeds[1, 2] = c; }\n") || Error.error != toomanyarguments)
    {
        printf("       dimLeds[1, 2] without dimensions: error %d\n", Error.error);
        ok = false;
    }
    // a single value can't be indexed (it used to write the value itself)
    if (compileForTest("int single;\nvoid main(){ single[3] = 1; }\n") || Error.error != notIndexable)
    {
        printf("       single[3]: error %d, expected %d\n", Error.error, (int)notIndexable);
        ok = false;
    }
    Error.error = 0;
    error_detail[0] = 0;
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// A compile that fails must not leave anything behind: compiling the
// corrected script afterwards used to fail with "label @_helper(num) is
// already declared" (the failed compile's generated assembly stayed).
// A parse error deep in nested blocks (here `hp[best] 3;`, a broken
// form, inside if/for inside a function) used to crash the cleanup of the
// failed compile: the parser's working stack held shallow copies of nodes
// whose children the half-built tree also owned, and both were freed
// (heap-use-after-free under ASan, a corrupt node pool on the device).
static void runNestedErrorCleanupTest()
{
    const char *name = "a parse error inside nested blocks is reported, not a crash, and the next compile works";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    const char *bad =
        "int hp[4];\nfloat d[4];\nvoid hit(int n)\n{\n   int best = -1;\n"
        "   for (int i = 0; i < n; i++)\n   {\n      if (hp[i] > 0)\n      {\n"
        "         if (d[i] < 3.0)\n            best = i;\n      }\n   }\n"
        "   if (best >= 0)\n   {\n      hp[best] 3;\n   }\n}\nvoid main()\n{\n   hit(4);\n}\n";
    const char *good =
        "int hp[4];\nvoid hit(int n)\n{\n   for (int i = 0; i < n; i++)\n   {\n"
        "      if (hp[i] > 0)\n         hp[i] = hp[i] - 1;\n   }\n}\nvoid main()\n{\n   hit(4);\n}\n";
    for (int round = 0; round < 2; round++)
    {
        uint32_t size = 0;
        uint8_t *bin = parseScriptToBinary(bad, &size);
        if (bin != NULL || !lastCompileError().failed || lastCompileError().line != 16)
        {
            printf("       round %d: expected the error on line 16, got line %d\n", round, lastCompileError().line);
            ok = false;
        }
        free(bin);
        bin = parseScriptToBinary(good, &size);
        if (bin == NULL)
        {
            printf("       round %d: the good script failed: %s\n", round, lastCompileError().message);
            ok = false;
        }
        free(bin);
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static void runRecompileAfterErrorTest()
{
    const char *name = "a failed compile leaves nothing behind: the corrected script compiles";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    const char *good = "struct pt { int x; };\nint helper(int a)\n{\n   return a + 1;\n}\nvoid main()\n{\n   pt p;\n   p.x = helper(2);\n}\n";
    const char *bad[] = {
        // syntax error after helper() was generated
        "struct pt { int x; };\nint helper(int a)\n{\n   return a + 1;\n}\nvoid main()\n{\n   pt p;\n   p.x = helper(2)\n}\n",
        // unknown function after helper() was generated
        "struct pt { int x; };\nint helper(int a)\n{\n   return a + 1;\n}\nvoid main()\n{\n   pt p;\n   p.x = nothere(2);\n}\n",
    };
    for (int b = 0; b < 2; b++)
    {
        for (int round = 0; round < 2; round++)
        {
            uint32_t size = 0;
            uint8_t *bin = parseScriptToBinary(bad[b], &size);
            if (bin != NULL || !lastCompileError().failed)
            {
                printf("       bad script %d compiled\n", b);
                ok = false;
            }
            free(bin);
            bin = parseScriptToBinary(good, &size);
            if (bin == NULL)
            {
                printf("       after bad script %d (round %d): %s\n", b, round, lastCompileError().message);
                ok = false;
            }
            free(bin);
        }
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// A bound function with a parameter of a structure bound by bindStruct():
// bindFunction("void", "setRes", "res", f) is called as setRes(M2x2) on a
// bound structure variable, and f receives its address (a10 = &M2x2).
// setExecutableAllocator(): the code goes into the host's own block, comes
// back to it, and an allocator with nothing to give makes a loader error
// that says how much was needed.
static uint32_t execBlock[1024];
static int execAllocs = 0, execFrees = 0;
static void *testExecNone(size_t) { return NULL; }
static void *testExecAlloc(size_t size)
{
    execAllocs++;
    return size <= sizeof(execBlock) ? execBlock : NULL;
}
static void testExecFree(void *code)
{
    if (code == execBlock)
        execFrees++;
}
// parses the test's script into content/header/footer
static bool parseForAllocatorTest()
{
    Parser p;
    p.clean();
    content.clear();
    header.clear();
    footer.clear();
    Script s;
    char *buf = strdup("int g[4]; void main(){int a; a=7; g[1]=a*6;}");
    s.addContent(buf);
    s.init();
    p.parse(&s, &__allTokens);
    return !Error.error;
}
static void runExecutableAllocatorTest()
{
    const char *name = "setExecutableAllocator(): the code in the host's block, freed back to it; none gives a sized error";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = parseForAllocatorTest();
    Binary bin = createBinary(&footer, &header, &content, false);
    if (!ok || bin.error.error)
    {
        printf("       the script does not compile\n");
        ok = false;
    }
    if (ok)
    {
        setExecutableAllocator(testExecAlloc, testExecFree);
        executable exe = createExecutableFromBinary(&bin);
        if (exe.error.error || (void *)exe.start_program != (void *)execBlock)
        {
            printf("       the code is not in the host's block (error %d)\n", exe.error.error);
            ok = false;
        }
        freeExecutable(&exe);
        if (execAllocs != 1 || execFrees != 1)
        {
            printf("       %d allocation(s), %d free(s) of the block, expected 1 and 1\n", execAllocs, execFrees);
            ok = false;
        }
    }
    if (ok)
    {
        setExecutableAllocator(testExecNone, testExecFree);
        executable exe = createExecutableFromBinary(&bin);
        if (!exe.error.error || exe.error.error_message == NULL ||
            strstr(exe.error.error_message, "bytes of executable memory") == NULL)
        {
            printf("       expected a loader error naming the executable memory, got: %s\n",
                   exe.error.error && exe.error.error_message ? exe.error.error_message : "none");
            ok = false;
        }
    }
    if (ok)
    {
        setExecutableAllocator(NULL, NULL);
        executable exe = createExecutableFromBinary(&bin);
        if (exe.error.error || (void *)exe.start_program == (void *)execBlock)
        {
            printf("       the default allocator is not back\n");
            ok = false;
        }
        freeExecutable(&exe);
    }
    setExecutableAllocator(NULL, NULL);
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// loadExecutableFromStream(): a saved binary read through a reader loads
// as createExecutableFromBinary() loads it (the same code but for the data
// address it holds, the same globals and functions); one cut short, or
// not a binary, is an error, not a crash.
static size_t memReader(void *ctx, uint8_t *buf, size_t len)
{
    return fread(buf, 1, len, (FILE *)ctx);
}
static void runStreamLoadTest()
{
    const char *name = "loadExecutableFromStream(): the same executable as from a buffer; cut short or wrong is an error";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = parseForAllocatorTest();
    Binary bin = createBinary(&footer, &header, &content, false);
    uint32_t size = 0;
    uint8_t *blob = ok && !bin.error.error ? serializeBinary(&bin, &size) : NULL;
    if (blob == NULL)
    {
        printf("       the script does not compile\n");
        ok = false;
    }
    if (ok)
    {
        executable a = createExecutableFromBinary(&bin);
        FILE *f = fmemopen(blob, size, "rb");
        executable b = loadExecutableFromStream(memReader, f);
        fclose(f);
        if (a.error.error || b.error.error || a.binary_size != b.binary_size || a.data_size != b.data_size ||
            a.functions.size() != b.functions.size())
        {
            printf("       the streamed load differs: error %d/%d, code %u/%u\n", a.error.error, b.error.error,
                   a.binary_size, b.binary_size);
            ok = false;
        }
        uint32_t da = (uint32_t)(uintptr_t)a.data, db = (uint32_t)(uintptr_t)b.data;
        for (uint32_t i = 0; ok && i < a.binary_size / 4; i++)
        {
            uint32_t x = a.start_program[i], y = b.start_program[i];
            if (x != y && x - da != y - db)
            {
                printf("       code word %u: %08x streamed %08x\n", i, x, y);
                ok = false;
            }
        }
        if (ok && memcmp(a.data, b.data, a.data_size) != 0)
        {
            printf("       the globals differ\n");
            ok = false;
        }
        freeExecutable(&a);
        freeExecutable(&b);
    }
    for (int bad = 0; ok && bad < 2; bad++)
    {
        uint8_t *copy = (uint8_t *)malloc(size);
        memcpy(copy, blob, size);
        if (bad == 1)
            copy[0] ^= 0xFF; // not the magic
        FILE *f = fmemopen(copy, bad == 0 ? size - 5 : size, "rb");
        executable c = loadExecutableFromStream(memReader, f);
        fclose(f);
        if (!c.error.error || c.error.error_message == NULL ||
            strstr(c.error.error_message, "not a valid binary") == NULL)
        {
            printf("       %s: expected \"not a valid binary\", got: %s\n", bad == 0 ? "cut short" : "wrong magic",
                   c.error.error && c.error.error_message ? c.error.error_message : "none");
            ok = false;
        }
        ::free(copy);
    }
    if (blob != NULL)
        ::free(blob);
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// setScriptCodeMemory(): PSRAM is refused where code can't run from it (a
// host, any chip but an ESP32-S3 with PSRAM), and the code then runs where
// it was written.
// setCompileProgress(): the callback sees 0 "reading" first, a percentage
// that never goes back, the stages in order, and 100 "done" last; a script
// with an error stops before "done"; no callback, no call.
static int progressCalls;
static int progressLast;
static int progressBadOrder;
static int progressDone;
static int progressStageIndex;
static const char *progressFirst;

static void recordProgress(int percent, const char *stage, void *ctx)
{
    static const char *order[] = {"reading", "parsing", "generating", "optimizing", "assembling", "done"};
    (void)ctx;
    if (progressCalls == 0)
        progressFirst = stage;
    progressCalls++;
    if (percent < progressLast || percent > 100)
        progressBadOrder = 1;
    progressLast = percent;
    int k = -1;
    for (int i = 0; i < 6; i++)
        if (strcmp(order[i], stage) == 0)
            k = i;
    if (k < progressStageIndex)
        progressBadOrder = 1;
    progressStageIndex = k;
    if (strcmp(stage, "done") == 0 && percent == 100)
        progressDone++;
}

static void resetProgress()
{
    progressCalls = 0;
    progressLast = 0;
    progressBadOrder = 0;
    progressDone = 0;
    progressStageIndex = 0;
    progressFirst = NULL;
}

// Text::addPairsAfter() (the assembler's long branches: two lines after
// each, a pass's worth added with one move of the lines) against the
// addAfter() calls it stands for: the same lines, and the same place for
// the line added next.
static void runPairsAfterTest()
{
    const char *name = "Text::addPairsAfter(): the lines and the position two addAfter() a pair give";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    static const int sets[][6] = {{38, 20, 19, 7, 0, -1}, {39, -1, 0, 0, 0, 0}, {0, -1, 0, 0, 0, 0}, {39, 38, 37, 1, 0, -1}};
    for (int which = 0; which < 4 && ok; which++)
    {
        Text one, many;
        char buf[32];
        for (int i = 0; i < 40; i++)
        {
            snprintf(buf, sizeof(buf), "line %d", i);
            one.addAfter((const char *)buf);
            many.addAfter((const char *)buf);
        }
        int at[6], count = 0;
        char *first[6], *second[6];
        for (; sets[which][count] >= 0; count++)
        {
            at[count] = sets[which][count];
            // (a line already in the text, and new ones)
            snprintf(buf, sizeof(buf), count == 1 ? "line 3" : "j target_%d", count);
            first[count] = strdup(buf);
            one.addAfter(at[count], strdup(buf));
            snprintf(buf, sizeof(buf), "__relax_%d:", count);
            second[count] = strdup(buf);
            one.addAfter(at[count] + 1, strdup(buf));
        }
        many.addPairsAfter(at, first, second, count);
        one.addAfter("after");
        many.addAfter("after");
        if (one.size() != many.size() || one.size() != 40 + 2 * count + 1)
        {
            printf("       set %d: %d lines one by one, %d at once\n", which, one.size(), many.size());
            ok = false;
        }
        for (int i = 0; ok && i < one.size(); i++)
            if (strcmp(one.getText(i), many.getText(i)) != 0)
            {
                printf("       set %d, line %d: \"%s\" one by one, \"%s\" at once\n", which, i, one.getText(i),
                       many.getText(i));
                ok = false;
            }
        one.clear();
        many.clear();
    }
    if (ok)
    {
        printf("[PASS] %s\n", name);
        passed++;
    }
    else
    {
        printf("[FAIL] %s\n", name);
        failed++;
    }
}

static void runCompileProgressTest()
{
    const char *name = "setCompileProgress(): 0 to 100, stages in order, no done after an error";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    const char *good = "int total;\nint add(int a, int b)\n{\n   return a + b;\n}\n"
                       "void main()\n{\n   for (int i = 0; i < 10; i++)\n      total = add(total, i);\n}\n";
    uint32_t size = 0;
    resetProgress();
    setCompileProgress(recordProgress, NULL);
    uint8_t *bin = parseScriptToBinary(good, &size);
    if (bin == NULL || progressFirst == NULL || strcmp(progressFirst, "reading") != 0 || progressBadOrder ||
        progressDone != 1 || progressLast != 100)
    {
        printf("       good script: bin %p, first %s, order %d, done %d, last %d\n", (void *)bin,
               progressFirst ? progressFirst : "-", progressBadOrder, progressDone, progressLast);
        ok = false;
    }
    free(bin);
    resetProgress();
    bin = parseScriptToBinary("void main()\n{\n   int a = ;\n}\n", &size);
    if (bin != NULL || progressDone != 0 || progressBadOrder)
    {
        printf("       bad script: bin %p, done %d, order %d\n", (void *)bin, progressDone, progressBadOrder);
        ok = false;
    }
    free(bin);
    setCompileProgress(NULL, NULL);
    resetProgress();
    bin = parseScriptToBinary(good, &size);
    if (progressCalls != 0)
    {
        printf("       %d calls with no callback set\n", progressCalls);
        ok = false;
    }
    // setCompileIdle(): called more often than the percentage moves, with no
    // progress callback too; not once it is taken away
    static int idles;
    idles = 0;
    setCompileIdle([] { idles++; });
    free(bin);
    bin = parseScriptToBinary(good, &size);
    setCompileIdle(NULL);
    const int during = idles;
    free(bin);
    bin = parseScriptToBinary(good, &size);
    if (during < 10 || idles != during)
    {
        printf("       setCompileIdle(): %d calls, then %d\n", during, idles - during);
        ok = false;
    }
    free(bin);
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

static void runCodeMemoryTest()
{
    const char *name = "setScriptCodeMemory(): PSRAM and AUTO refused off an ESP32-S3; IRAM code runs where it was written";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    if (setScriptCodeMemory(SCRIPT_CODE_PSRAM) || setScriptCodeMemory(SCRIPT_CODE_AUTO) ||
        scriptCodeMemory() != SCRIPT_CODE_IRAM)
    {
        printf("       PSRAM or AUTO accepted on a host\n");
        ok = false;
    }
    if (ok && !setScriptCodeMemory(SCRIPT_CODE_IRAM))
    {
        printf("       IRAM refused\n");
        ok = false;
    }
    if (ok && parseForAllocatorTest())
    {
        Binary bin = createBinary(&footer, &header, &content, false);
        executable exe = createExecutableFromBinary(&bin);
        if (exe.error.error || exe.code_data == NULL || exe.code_data != exe.start_program ||
            executableCodeMemory(&exe) != SCRIPT_CODE_IRAM)
        {
            printf("       code_data %p, start_program %p\n", (void *)exe.code_data, (void *)exe.start_program);
            ok = false;
        }
        freeExecutable(&exe);
        if (exe.code_data != NULL || exe.start_program != NULL)
        {
            printf("       not cleared by freeExecutable()\n");
            ok = false;
        }
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

SCRIPT_STRUCT(testres, { int width; int height; int divx; int divy; })
static testres testResObj = {400, 240, 2, 2};
static void testSetRes(testres *) {}
static void runStructParameterBindingTest()
{
    const char *name = "bindFunction() parameter of a bindStruct() type: called with a bound structure, gets its address";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bindStruct(testres_definition);
    bindVariable((char *)"testres", (char *)"testResM2", NULL, (void *)&testResObj);
    bindFunction((char *)"void", (char *)"testSetRes", (char *)"testres", (void *)testSetRes);
    bindFunction((char *)"void", (char *)"testSetResP", (char *)"testres *", (void *)testSetRes);
    bool ok = compileForTest("void main()\n{\n   testSetRes(testResM2);\n   testSetResP(&testResM2);\n}\n");
    // a10 holds &testResM2 at each call: loaded straight into a10, or into
    // a register the optimizer then copies to a10 ("mov a10,a5")
    int found = 0;
    int holder = -1; // the register loaded with &testResM2
    for (int i = 0; ok && i + 1 < content.size(); i++)
    {
        const char *line = content.getText(i);
        const char *next = content.getText(i + 1);
        int r = -1, s = -1;
        if (sscanf(line, " movExt a%d,@_ext_testResM2", &r) == 1)
            holder = r;
        bool a10 = (strstr(line, "a10,@_ext_testResM2") != NULL) ||
                   (sscanf(line, " mov a10,a%d", &s) == 1 && s == holder);
        if (a10 && (strstr(next, "@_testSetRes(testres)") != NULL || strstr(next, "@_testSetResP(testres*)") != NULL))
            found++;
    }
    if (ok && found != 2)
    {
        printf("       expected the address of testResM2 in a10 before both calls, found %d\n", found);
        for (int i = 0; i < content.size(); i++)
            printf("         %s\n", content.getText(i));
        ok = false;
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// A saved binary loaded where some of its names are not bound: the load
// fails, and lastLoadError() lists every missing name, each once, functions
// with "()" ("missing binding: testMissZ, testMissY()").
static int missFnCalls;
static void testMissFn(int) { missFnCalls++; }
static int testMissVar;
static void runMissingBindingTest()
{
    const char *name = "loading a binary lists every missing binding in lastLoadError()";
    printf("RUNNING: %s\n", name);
    fflush(stdout);
    bool ok = true;
    bindVariable((char *)"int", (char *)"testMissA", NULL, (void *)&testMissVar);
    bindFunction((char *)"void", (char *)"testMissB", (char *)"int", (void *)testMissFn);
    const char *script = "external int testMissA;\nexternal void testMissB(int a);\n"
                         "void main()\n{\n   testMissA = 3;\n   testMissB(testMissA);\n   testMissB(4);\n}\n";
    uint32_t size = 0;
    uint8_t *buf = parseScriptToBinary(script, &size);
    if (buf == NULL)
    {
        printf("       the script did not compile\n");
        ok = false;
    }
    else
    {
        {
            ScriptExecutable good = createExecutableFromBuffer(buf, size);
            if (!good.isExeExists() || lastLoadError()[0] != '\0')
            {
                printf("       a binary with every name bound did not load cleanly: '%s'\n", lastLoadError());
                ok = false;
            }
        }
        // the same binary, its two names renamed to names nobody bound
        for (uint32_t i = 0; i + 9 <= size; i++)
        {
            if (memcmp(buf + i, "testMissA", 9) == 0)
                buf[i + 8] = 'Z';
            else if (memcmp(buf + i, "testMissB", 9) == 0)
                buf[i + 8] = 'Y';
        }
        {
            ScriptExecutable bad = createExecutableFromBuffer(buf, size);
            const char *expected = "missing binding: testMissZ, testMissY()";
            if (bad.isExeExists() || strcmp(lastLoadError(), expected) != 0)
            {
                printf("       got '%s', expected '%s'\n", lastLoadError(), expected);
                ok = false;
            }
        }
        // not a binary at all
        {
            uint8_t junk[16] = {1, 2, 3};
            ScriptExecutable bad = createExecutableFromBuffer(junk, sizeof(junk));
            if (bad.isExeExists() || strncmp(lastLoadError(), "not a valid binary", 18) != 0)
            {
                printf("       junk: got '%s'\n", lastLoadError());
                ok = false;
            }
        }
        free(buf);
    }
    if (ok)
    {
        passed++;
        printf("[PASS] %s\n", name);
    }
    else
    {
        failed++;
        printf("[FAIL] %s\n", name);
    }
}

// script_net.h: the net functions only once the sketch has called
// registerNetworkBuiltins(); the parser adds the script's _handle_ to the
// calls of those that take a socket (addHandleFunction())
static void runNetworkTest()
{
    TestCase before = {
        "net: without registerNetworkBuiltins(), netConnect() is not found",
        "void main(){int s = netConnect(\"example.com\", 80);}",
        functionnotfound, NULL, false,
    };
    runTest(before);
    registerNetworkBuiltins();
    TestCase cases[] = {
        {
            "net: every function, the socket ones given the script's handle",
            "uint8_t buf[64];\n"
            "int main(){\n"
            "  if (netReady() == 0) return -1;\n"
            "  printfln(\"%s\", netLocalIP());\n"
            "  int s = netConnect(\"example.com\", 80); netPrint(s, \"GET / HTTP/1.0\\r\\n\\r\\n\");\n"
            "  int n = netRecv(s, buf, 63, 2000); netClose(s);\n"
            "  int t = netConnectTLS(\"example.com\", 443); netSend(t, buf, n); netClose(t);\n"
            "  int u = netUdp(4210); netSendTo(u, \"192.168.1.20\", 4210, buf, 5);\n"
            "  n = netRecv(u, buf, 63, 0); printfln(\"%s:%d\", netRemoteIP(u), netRemotePort(u));\n"
            "  int srv = netListen(23); int c = netAccept(srv, 100);\n"
            "  return netPing(\"8.8.8.8\", 1000) + c;\n"
            "}",
            noError, "netConnectTLS", false,
        },
        {
            "net: a missing argument is still an error (the handle is not an argument)",
            "uint8_t buf[8]; void main(){int n = netRecv(0, buf, 8);}",
            functionnotfound, NULL, false,
        },
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        runTest(cases[i]);
}

// script_ui.h: the ui functions only once the sketch has called
// registerUiBuiltins(); uiOnPress()'s second argument is a function of the
// script, by name (addCallbackFunction()), and uiBegin() gets the handle
static void runUiTest()
{
    TestCase before = {
        "ui: without registerUiBuiltins(), uiButton() is not found",
        "void main(){int b = uiButton(0, 0, 10, 10, \"ok\");}",
        functionnotfound, NULL, false,
    };
    runTest(before);
    registerUiBuiltins();
    TestCase cases[] = {
        {
            "ui: every function, the action a function of the script by name",
            "int label; int count = 0;\n"
            "void onPlus(int id){count++; uiSetNumber(label, count);}\n"
            "void onQuit(int id){uiQuit();}\n"
            "int main(){\n"
            "  uiBegin(\"Counter\");\n"
            "  label = uiLabel(20, 50, 200, 40, \"0\");\n"
            "  int plus = uiButton(20, 110, 120, 50, \"+1\");\n"
            "  int quit = uiButton(160, 110, uiWidth() / 4, 50, \"Quit\");\n"
            "  int box = uiCheckbox(20, 170, 200, 30, \"Fast\");\n"
            "  int s = uiSlider(20, 210, 200, 30, 0, 100);\n"
            "  uiOnPress(plus, onPlus); uiOnPress(quit, onQuit); uiKey(quit, 'q');\n"
            "  uiSetText(plus, \"+\"); uiSetValue(s, 50);\n"
            "  if (uiUpdate() == plus) count = uiValue(box) + uiHeight();\n"
            "  uiRun();\n"
            "  return count;\n"
            "}",
            noError, "uiOnPress", false,
        },
        {
            "ui: the action must be a function of the script",
            "void main(){uiBegin(\"a\"); int b = uiButton(0, 0, 10, 10, \"ok\"); uiOnPress(b, nothing);}",
            taskFunction, NULL, false,
        },
        {
            "ui: the action is void f(int), not int f(int)",
            "int twice(int n){return n * 2;}\n"
            "void main(){uiBegin(\"a\"); int b = uiButton(0, 0, 10, 10, \"ok\"); uiOnPress(b, twice);}",
            taskFunction, NULL, false,
        },
        {
            "ui: properties on the int that holds a widget, set and read",
            "int keys[4];\n"
            "int main(){\n"
            "  uiBegin(\"Colours\");\n"
            "  int plus = uiButton(20, 50, 120, 50, \"+1\");\n"
            "  int box = uiCheckbox(20, 110, 200, 30, \"Fast\");\n"
            "  plus.text = \"Add\"; plus.textColor = 0xFFFFFF; plus.backColor = 0x2E7D32;\n"
            "  plus.borderColor = plus.backColor + 16; plus.enabled = 1 - box.value;\n"
            "  plus.x = plus.x + plus.width / 2; box.visible = 0;\n"
            "  for (int i = 0; i < 4; i++) { keys[i] = uiButton(i * 60, 200, 50, 40, \"k\"); keys[i].backColor = 0x303030 + i; }\n"
            "  if (box.value == 1 && keys[2].height > 10) box.value = 0;\n"
            "  return plus.y;\n"
            "}",
            noError, "__uiSet", false,
        },
        {
            "ui: a structure's own members keep their meaning",
            "struct P { int x; int value; };\n"
            "P p;\n"
            "int main(){ p.x = 3; p.value = p.x + 1; return p.value; }",
            noError, NULL, false,
        },
        {
            "ui: the sixth structure of a script (its number is int's) keeps its members too",
            "struct A { int a; }; struct B { int a; }; struct C { int a; }; struct D { int a; };\n"
            "struct E { int a; }; struct F { int x; int value; int visible; }; struct G { int value; };\n"
            "A a; B b; C c; D d; E e; F f; G g;\n"
            "int main(){ a.a = 1; e.a = 2; f.x = 3; f.value = f.x + e.a; f.visible = 0; g.value = f.value; return g.value; }",
            noError, NULL, false,
        },
        {
            "ui: a text box, its text read, and a message box",
            "int name;\n"
            "void onHello(int id){ if (uiMessage(\"Hello\", name.text, \"OK|Cancel\") == 0) name.text = \"\"; }\n"
            "int main(){ uiBegin(\"a\"); name = uiTextBox(10, 40, 200, 30, \"you\");\n"
            "  int b = uiButton(10, 80, 100, 40, \"Hello\"); uiOnPress(b, onHello); uiOnPress(name, onHello);\n"
            "  printfln(\"%s\", uiText(name)); uiRun(); return 0; }",
            noError, "uiMessage", false,
        },
        {
            "ui: a number with decimals in a widget",
            "int main(){ uiBegin(\"a\"); int l = uiLabel(0, 30, 100, 30, \"0\"); float v = 1.5;\n"
            "  uiSetFloat(l, v * 2.0, 2); uiSetFloat(l, v, -6); return 0; }",
            noError, "uiSetFloat", false,
        },
        {
            "ui: menus, dropdown lists, a picture, a name asked for",
            "int canvas; int shape;\n"
            "void onCanvas(int id){ if (uiPointerDown() == 1) uiPreview(canvas, shape.value, 0, 0, uiPointerX(), uiPointerY());\n"
            "  else uiDraw(canvas, shape.value, 0, 0, uiPointerX(), uiPointerY()); }\n"
            "void onSave(int id){ char *name = uiInput(\"Save\", \"File name:\", \"drawing\");\n"
            "  if (name[0] != 0 && uiCanvasSave(canvas, name) != 0) uiMessage(\"Save\", shape.text, \"OK\"); }\n"
            "void onOpen(int id){ if (uiCanvasLoad(canvas, \"drawing\") != 0) uiCanvasClear(canvas, 0xFFFFFF); }\n"
            "void onQuit(int id){ uiQuit(); }\n"
            "int main(){ uiBegin(\"Paint\"); int file = uiMenu(\"File\");\n"
            "  int open = uiMenuItem(file, \"Open...\"); int save = uiMenuItem(file, \"Save...\"); int quit = uiMenuItem(file, \"Quit\");\n"
            "  uiOnPress(open, onOpen); uiOnPress(save, onSave); uiOnPress(quit, onQuit); uiKey(quit, 'q'); save.enabled = 0;\n"
            "  shape = uiDropdown(6, 56, 160, 30, \"Pen|Line|Box\"); shape.value = 1;\n"
            "  canvas = uiCanvas(6, 92, uiWidth() - 12, 200); uiOnPress(canvas, onCanvas); uiPen(0xFF0000, 4);\n"
            "  uiRun(); return 0; }",
            noError, "uiDropdown", false,
        },
        {
            "ui: the console look, its room from uiWidth()",
            "int main(){ uiTheme(1); uiBegin(\"Panel\"); int quit = uiSideButton(\"Quit\"); int w = uiWidth();\n"
            "  int b = uiButton(0, uiTop(), w / 2, 48, \"Lights\"); b.backColor = 0xFF9900; b.align = 3;\n"
            "  b.textColor = uiColor(3); uiSetColor(3, uiColor(6));\n"
            "  uiTheme(0); return b.x + b.align + quit; }",
            noError, "uiTheme", false,
        },
        {
            "ui: the compact look, its row height",
            "int main(){ uiTheme(2); uiBegin(\"Small\"); int r = uiRowHeight(); int quit = uiSideButton(\"Quit\");\n"
            "  int b = uiButton(0, uiTop(), 80, r, \"OK\"); int m = uiMenu(\"File\"); uiMenuItem(m, \"Quit\");\n"
            "  uiTheme(0); return b + quit + r; }",
            noError, "uiRowHeight", false,
        },
        {
            "ui: an image and a list",
            "int cover; int list;\n"
            "void onList(int id){ cover.text = list.text; }\n"
            "int main(){ uiBegin(\"Player\"); cover = uiImage(0, uiTop(), 128, 128, \"a.bmp\");\n"
            "  list = uiList(140, uiTop(), 200, 120); int n = uiListAdd(list, \"a.bmp\"); uiListAdd(list, \"b.bmp\");\n"
            "  uiOnPress(list, onList); uiOnPress(cover, onList); list.value = n + 1;\n"
            "  if (uiListCount(list) == 2) uiListClear(list); uiRun(); char *t = uiText(list); return t[0]; }",
            noError, "uiListAdd", false,
        },
        {
            "ui: a number has no other member",
            "int main(){ uiBegin(\"a\"); int b = uiButton(0, 0, 10, 10, \"ok\"); int t = b.nothing; return t; }",
            memberdoesnotexist, NULL, false,
        },
        {
            "ui: a script's own uiOnPress() is left alone",
            "int uiOnPress(int a, int b){return a + b;}\n"
            "int main(){int onX = 3; return uiOnPress(1, onX);}",
            noError, NULL, false,
        },
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        runTest(cases[i]);
}


// script_ui.cpp's image and list on a fake screen: BMP files decoded,
// scaled and centred; a list's lines chosen by keys, scrolled, touched
namespace uitest
{
static uint16_t screen[64 * 64]; // RGB565 of the last blit, by position
static int pointerDown = 0, pointerX = 0, pointerY = 0;
static std::vector<int> keys;
static std::vector<std::pair<std::string, std::string>> files;
static int width() { return 320; }
static int height() { return 240; }
static void fill(int, int, int, int, uint32_t) {}
static void present() {}
static int pointer(int *x, int *y) { *x = pointerX; *y = pointerY; return pointerDown; }
static int key() { if (keys.empty()) return 0; int k = keys.front(); keys.erase(keys.begin()); return k; }
static void wait(int) {}
static void blit(int x, int y, int w, int h, const uint16_t *pixels, int stride)
{
    // only images placed at (0, 0) of the screen in this test
    for (int j = 0; j < h && j < 64; j++)
        for (int i = 0; i < w && i < 64; i++)
            if (x == 0 && y >= 0 && y + j < 64)
                screen[(y + j) * 64 + i] = pixels[(size_t)j * stride + i];
}
static int load(const char *name, void *data, int max)
{
    for (auto &f : files)
        if (f.first == name)
        {
            const int n = (int)f.second.size() < max ? (int)f.second.size() : max;
            memcpy(data, f.second.data(), (size_t)n);
            return n;
        }
    return -1;
}
static void put32(std::string &s, size_t at, uint32_t v) { for (int i = 0; i < 4; i++) s[at + i] = (char)(v >> (8 * i)); }
static void put16(std::string &s, size_t at, uint32_t v) { for (int i = 0; i < 2; i++) s[at + i] = (char)(v >> (8 * i)); }
// a BMP of w x h: bpp 8 (a palette of `colours`), 16 (565 masks) or 24; pixel(x, y) = 0xRRGGBB
static std::string bmp(int w, int h, int bpp, bool topDown, uint32_t (*pixel)(int, int), const uint32_t *palette = NULL,
                       int colours = 0)
{
    const size_t stride = ((size_t)w * bpp + 31) / 32 * 4;
    const size_t extra = bpp == 8 ? (size_t)colours * 4 : bpp == 16 ? 12 : 0;
    const size_t offset = 54 + extra;
    std::string s(offset + stride * h, '\0');
    s[0] = 'B';
    s[1] = 'M';
    put32(s, 2, (uint32_t)s.size());
    put32(s, 10, (uint32_t)offset);
    put32(s, 14, 40);
    put32(s, 18, (uint32_t)w);
    put32(s, 22, (uint32_t)(topDown ? -h : h));
    put16(s, 26, 1);
    put16(s, 28, (uint32_t)bpp);
    put32(s, 30, bpp == 16 ? 3 : 0);
    put32(s, 46, bpp == 8 ? (uint32_t)colours : 0);
    if (bpp == 8)
        for (int i = 0; i < colours; i++)
            put32(s, 54 + i * 4, palette[i] & 0xFFFFFF); // B G R 0 in memory
    if (bpp == 16)
    {
        put32(s, 54, 0xF800);
        put32(s, 58, 0x07E0);
        put32(s, 62, 0x001F);
    }
    for (int y = 0; y < h; y++)
    {
        const size_t row = offset + stride * (size_t)(topDown ? y : h - 1 - y);
        for (int x = 0; x < w; x++)
        {
            const uint32_t c = pixel(x, y);
            if (bpp == 8)
                s[row + x] = (char)c; // here pixel() gives the index
            else if (bpp == 16)
                put16(s, row + x * 2, (uint32_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F)));
            else
            {
                s[row + x * 3] = (char)c;
                s[row + x * 3 + 1] = (char)(c >> 8);
                s[row + x * 3 + 2] = (char)(c >> 16);
            }
        }
    }
    return s;
}
static uint32_t quarters(int x, int y) { return x < 2 ? (y < 2 ? 0xFF0000 : 0x00FF00) : (y < 2 ? 0x0000FF : 0xFFFFFF); }
// a host's decoder for the files the toolkit does not read: "photo.jpg" is a
// 4 x 2 picture (the quarters' top half and bottom half side by side), any
// other name cannot be shown; what it was asked is kept
static int imageFitW = 0, imageFitH = 0, imageCalls = 0;
static uint16_t *loadImage(const char *name, int fitW, int fitH, int *w, int *h)
{
    imageCalls++;
    imageFitW = fitW;
    imageFitH = fitH;
    if (strcmp(name, "photo.jpg") != 0)
        return NULL;
    uint16_t *pixels = (uint16_t *)malloc(8 * sizeof(uint16_t));
    static const uint32_t colours[8] = {0xFF0000, 0xFF0000, 0x0000FF, 0x0000FF, 0x00FF00, 0x00FF00, 0xFFFFFF, 0xFFFFFF};
    for (int i = 0; i < 8; i++)
        pixels[i] = (uint16_t)(((colours[i] >> 8) & 0xF800) | ((colours[i] >> 5) & 0x07E0) | ((colours[i] >> 3) & 0x1F));
    *w = 4;
    *h = 2;
    return pixels;
}
static uint32_t indexes(int x, int y) { return (uint32_t)(x < 2 ? (y < 2 ? 0 : 1) : (y < 2 ? 2 : 3)); }
static uint16_t c565(uint32_t rgb) { return (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x1F)); }
} // namespace uitest

static void runUiWidgetsTest()
{
    using namespace uitest;
    static const uint32_t palette[4] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF};
    files.push_back({"q24.bmp", bmp(4, 4, 24, false, quarters)});
    files.push_back({"q16.bmp", bmp(4, 4, 16, true, quarters)});
    files.push_back({"q8.bmp", bmp(4, 4, 8, false, indexes, palette, 4)});
    files.push_back({"wide.bmp", bmp(4, 2, 24, false, quarters)});
    static const ScriptUiPort port = {width, height, fill, NULL, NULL, NULL, present, pointer, key, wait,
                                      NULL, blit, NULL, load};
    scriptSetUiPort(&port);
    bool ok = true;
    char why[160] = "";
    scriptUiBegin("", 0);
    // a 4 x 4 picture in an 8 x 8 image: each source pixel a 2 x 2 block
    static const char *const names[3] = {"q24.bmp", "q16.bmp", "q8.bmp"};
    for (int n = 0; n < 3 && ok; n++)
    {
        memset(screen, 0, sizeof(screen));
        scriptUiBegin("", 0);
        scriptUiImage(0, 0, 8, 8, names[n]);
        scriptUiUpdate();
        const struct { int x, y; uint32_t rgb; } probes[4] = {{1, 1, 0xFF0000}, {1, 6, 0x00FF00}, {6, 1, 0x0000FF}, {6, 6, 0xFFFFFF}};
        for (auto &p : probes)
            if (screen[p.y * 64 + p.x] != c565(p.rgb))
            {
                ok = false;
                snprintf(why, sizeof(why), "%s: pixel (%d,%d) is %04x, not %04x", names[n], p.x, p.y,
                         screen[p.y * 64 + p.x], c565(p.rgb));
                break;
            }
    }
    if (ok)
    {
        // a 4 x 2 picture in 8 x 8: 8 x 4, centred (rows 2 to 5), the back above and below
        memset(screen, 0, sizeof(screen));
        scriptUiBegin("", 0);
        int image = scriptUiImage(0, 0, 8, 8, "wide.bmp");
        scriptUiSet(image, SCRIPT_UI_BACK_COLOR, 0x123456);
        scriptUiSetText(image, "q24.bmp");
        scriptUiSetText(image, "wide.bmp"); // reloaded with the back
        scriptUiUpdate();
        if (screen[0] != c565(0x123456) || screen[2 * 64 + 1] != c565(0xFF0000) || screen[5 * 64 + 6] != c565(0x0000FF) ||
            screen[7 * 64] != c565(0x123456))
        {
            ok = false;
            snprintf(why, sizeof(why), "wide.bmp not centred: %04x %04x %04x %04x", screen[0], screen[2 * 64 + 1],
                     screen[5 * 64 + 6], screen[7 * 64]);
        }
    }
    if (ok)
    {
        // a host with a decoder of its own (loadImage): a JPEG in an image of
        // the size chosen. 4 x 2 in 8 x 8: 8 x 4, centred as a BMP is; a file
        // it cannot show leaves the back; a .bmp is still the toolkit's own
        static const ScriptUiPort withDecoder = {width, height, fill, NULL, NULL, NULL, present, pointer, key, wait,
                                                 NULL, blit, NULL, load, NULL, loadImage};
        scriptSetUiPort(&withDecoder);
        memset(screen, 0, sizeof(screen));
        scriptUiBegin("", 0);
        int image = scriptUiImage(0, 0, 8, 8, "photo.jpg");
        scriptUiSet(image, SCRIPT_UI_BACK_COLOR, 0x123456);
        scriptUiSetText(image, "q24.bmp");
        scriptUiSetText(image, "photo.jpg"); // reloaded with the back
        scriptUiUpdate();
        if (imageFitW != 8 || imageFitH != 8 || screen[0] != c565(0x123456) || screen[2 * 64 + 1] != c565(0xFF0000) ||
            screen[3 * 64 + 6] != c565(0x0000FF) || screen[5 * 64 + 1] != c565(0x00FF00) ||
            screen[5 * 64 + 6] != c565(0xFFFFFF) || screen[7 * 64] != c565(0x123456))
        {
            ok = false;
            snprintf(why, sizeof(why), "photo.jpg (asked %d x %d): %04x %04x %04x %04x %04x %04x", imageFitW, imageFitH,
                     screen[0], screen[2 * 64 + 1], screen[3 * 64 + 6], screen[5 * 64 + 1], screen[5 * 64 + 6],
                     screen[7 * 64]);
        }
        if (ok)
        {
            scriptUiSetText(image, "other.jpg");
            scriptUiUpdate();
            if (screen[2 * 64 + 1] != c565(0x123456) || screen[5 * 64 + 6] != c565(0x123456))
            {
                ok = false;
                snprintf(why, sizeof(why), "a file the host cannot show: %04x %04x, not the back", screen[2 * 64 + 1],
                         screen[5 * 64 + 6]);
            }
        }
        if (ok)
        {
            const int before = imageCalls;
            scriptUiSetText(image, "q24.bmp");
            scriptUiUpdate();
            if (imageCalls != before || screen[1 * 64 + 1] != c565(0xFF0000) || screen[6 * 64 + 6] != c565(0xFFFFFF))
            {
                ok = false;
                snprintf(why, sizeof(why), "a .bmp with a decoder: %d calls, %04x %04x", imageCalls - before,
                         screen[1 * 64 + 1], screen[6 * 64 + 6]);
            }
        }
        scriptSetUiPort(&port);
    }
    if (ok)
    {
        // a list of 6 lines: keys choose and scroll, a touch chooses, its text
        scriptUiBegin("", 0);
        int list = scriptUiList(0, 0, 200, 80);
        static const char *const lines[6] = {"one", "two", "three", "four", "five", "six"};
        for (int k = 0; k < 6; k++)
            scriptUiListAdd(list, lines[k]);
        if (scriptUiValue(list) != -1 || scriptUiListCount(list) != 6 || strcmp(scriptUiText(list), "") != 0)
        {
            ok = false;
            snprintf(why, sizeof(why), "a new list: value %d, %d lines", scriptUiValue(list), scriptUiListCount(list));
        }
        // the frame onto it (Tab), then down five times: the last line
        keys = {SCRIPT_UI_KEY_TAB, SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_DOWN,
                SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_DOWN};
        scriptUiUpdate();
        if (ok && (scriptUiValue(list) != 5 || strcmp(scriptUiText(list), "six") != 0))
        {
            ok = false;
            snprintf(why, sizeof(why), "keys: value %d (%s), not 5 (six)", scriptUiValue(list), scriptUiText(list));
        }
        // chosen by the script: back at the top, the first line shown
        scriptUiSetValue(list, 0);
        // a touch on the second row shown: line 1
        pointerDown = 1;
        pointerX = 20;
        pointerY = 2 + 30;
        scriptUiUpdate();
        pointerY = 2 + 30;
        scriptUiUpdate();
        pointerDown = 0;
        const int pressed = scriptUiUpdate();
        if (ok && scriptUiValue(list) < 1)
        {
            ok = false;
            snprintf(why, sizeof(why), "touch: value %d, pressed %d", scriptUiValue(list), pressed);
        }
        scriptUiListClear(list);
        if (ok && (scriptUiValue(list) != -1 || scriptUiListCount(list) != 0))
        {
            ok = false;
            snprintf(why, sizeof(why), "cleared: value %d, %d lines", scriptUiValue(list), scriptUiListCount(list));
        }
    }
    if (ok)
    {
        // the script ended: the host gives the images' memory back (twice
        // harms nothing), and the next application starts as any other
        scriptUiBegin("", 0);
        scriptUiImage(0, 0, 8, 8, "q24.bmp");
        scriptUiRelease();
        scriptUiRelease();
        memset(screen, 0, sizeof(screen));
        scriptUiBegin("", 0);
        scriptUiImage(0, 0, 8, 8, "q24.bmp");
        scriptUiUpdate();
        if (screen[1 * 64 + 1] != c565(0xFF0000))
        {
            ok = false;
            snprintf(why, sizeof(why), "after scriptUiRelease(): pixel %04x", screen[1 * 64 + 1]);
        }
        scriptUiRelease();
    }
    scriptSetUiPort(NULL);
    if (ok)
    {
        passed++;
        printf("[PASS] ui: images (8, 16, 24 bits, scaled, centred) and a list (keys, touch)\n");
    }
    else
    {
        failed++;
        printf("[FAIL] ui: images and a list: %s\n", why);
    }
}

// A touch the host says is cancelled (SCRIPT_UI_POINTER_CANCELLED: the
// application lost the screen, a gesture taken by the system) presses
// nothing: a checkbox stays as it was, a list's line is not chosen. The same
// touch lifted presses.
static void runUiCancelledTouchTest()
{
    using namespace uitest;
    static const ScriptUiPort port = {width, height, fill, NULL, NULL, NULL, present, pointer, key, wait};
    scriptSetUiPort(&port);
    bool ok = true;
    char why[160] = "";
    keys.clear();
    scriptUiBegin("", 0);
    const int box = scriptUiCheckbox(10, 40, 120, 24, "Sound");
    const int list = scriptUiList(10, 80, 200, 100);
    scriptUiListAdd(list, "one");
    scriptUiListAdd(list, "two");
    scriptUiListAdd(list, "three");
    scriptUiUpdate();
    // down on the box, then cancelled: not ticked
    pointerX = 20;
    pointerY = 50;
    pointerDown = 1;
    scriptUiUpdate();
    pointerDown = SCRIPT_UI_POINTER_CANCELLED;
    int pressed = scriptUiUpdate();
    if (scriptUiValue(box) != 0 || pressed == box)
    {
        ok = false;
        snprintf(why, sizeof(why), "a cancelled touch ticked the box (value %d, pressed %d)", scriptUiValue(box), pressed);
    }
    // down and lifted: ticked
    pointerDown = 1;
    scriptUiUpdate();
    pointerDown = 0;
    pressed = scriptUiUpdate();
    if (ok && (scriptUiValue(box) != 1 || pressed != box))
    {
        ok = false;
        snprintf(why, sizeof(why), "a touch lifted on the box: value %d, pressed %d", scriptUiValue(box), pressed);
    }
    // down on the list's second row, then cancelled: no line chosen
    pointerX = 30;
    pointerY = 80 + 2 + 30;
    pointerDown = 1;
    scriptUiUpdate();
    pointerDown = SCRIPT_UI_POINTER_CANCELLED;
    pressed = scriptUiUpdate();
    if (ok && (scriptUiValue(list) != -1 || pressed == list))
    {
        ok = false;
        snprintf(why, sizeof(why), "a cancelled touch chose a line (value %d, pressed %d)", scriptUiValue(list), pressed);
    }
    pointerDown = 1;
    scriptUiUpdate();
    pointerDown = 0;
    pressed = scriptUiUpdate();
    if (ok && (scriptUiValue(list) < 0 || pressed != list))
    {
        ok = false;
        snprintf(why, sizeof(why), "a touch lifted on the list: value %d, pressed %d", scriptUiValue(list), pressed);
    }
    pointerDown = 0;
    scriptUiRelease();
    scriptSetUiPort(NULL);
    if (ok)
    {
        passed++;
        printf("[PASS] ui: a cancelled touch presses nothing\n");
    }
    else
    {
        failed++;
        printf("[FAIL] ui: a cancelled touch: %s\n", why);
    }
}

// uiDrawText() and uiDrawPixels() write in a canvas's picture; uiInput()
// has keys to tap on a wide screen that is touched.
namespace uitest
{
static std::vector<std::array<int, 3>> taps; // down, x, y: one for each look at the finger
static size_t tapAt = 0;
static int width480() { return 480; }
static int height320() { return 320; }
static int pointerPlayed(int *x, int *y)
{
    const std::array<int, 3> &t = taps[tapAt < taps.size() ? tapAt : taps.size() - 1];
    tapAt++;
    *x = t[1];
    *y = t[2];
    return t[0];
}
} // namespace uitest

static void runUiCanvasTextTest()
{
    using namespace uitest;
    static const ScriptUiPort port = {width, height, fill, NULL, NULL, NULL, present, pointer, key, wait, NULL, blit};
    scriptSetUiPort(&port);
    bool ok = true;
    char why[160] = "";
    keys.clear();
    pointerDown = 0;
    memset(screen, 0, sizeof(screen));
    scriptUiBegin("", 0);
    // (its picture starts 2 pixels inside the widget: at the screen's corner)
    const int canvas = scriptUiCanvas(-2, -2, 64, 64);
    scriptUiCanvasClear(canvas, 0xFFFFFF);
    scriptUiPen(0xFF0000, 1);
    // "e" with an acute accent (UTF-8), then "A": 6 pixels a character
    const int after = scriptUiDrawText(canvas, 0, 0, "\xC3\xA9" "A");
    static const uint16_t block[4] = {0x001F, 0x001F, 0x001F, 0x001F};
    scriptUiDrawPixels(canvas, 20, 20, block, 2, 2);
    scriptUiDrawPixels(canvas, -1, 30, block, 2, 2); // its left column falls outside
    scriptUiUpdate();
    const uint16_t red = 0xF800, white = 0xFFFF, blue = 0x001F;
    auto at = [&](int x, int y) { return screen[y * 64 + x]; };
    if (after != 12)
    {
        ok = false;
        snprintf(why, sizeof(why), "two characters end at x = %d, not 12", after);
    }
    // the accent: (3, 0) and (2, 1); the letter starts under it
    if (ok && (at(3, 0) != red || at(2, 1) != red || at(0, 0) != white || at(4, 1) != white))
    {
        ok = false;
        snprintf(why, sizeof(why), "the acute accent: %04x %04x %04x %04x", at(3, 0), at(2, 1), at(0, 0), at(4, 1));
    }
    // the e has dots in its rows 2 to 6, the A in its first row
    int eDots = 0, aTop = 0;
    for (int y = 2; y < 7; y++)
        for (int x = 0; x < 5; x++)
            eDots += at(x, y) == red;
    for (int x = 6; x < 11; x++)
        aTop += at(x, 0) == red;
    if (ok && (eDots < 8 || aTop < 1))
    {
        ok = false;
        snprintf(why, sizeof(why), "the letters: %d dots of e, %d of A's top row", eDots, aTop);
    }
    if (ok && (at(20, 20) != blue || at(21, 21) != blue || at(22, 20) != white || at(0, 30) != blue ||
               at(1, 30) != white))
    {
        ok = false;
        snprintf(why, sizeof(why), "the pixels: %04x %04x %04x %04x %04x", at(20, 20), at(21, 21), at(22, 20), at(0, 30),
                 at(1, 30));
    }
    scriptUiRelease();

    // the keys of uiInput(): h, Shift then i, OK
    static const ScriptUiPort wide = {width480, height320, fill, NULL, NULL, NULL, present, pointerPlayed, key, wait};
    scriptSetUiPort(&wide);
    scriptUiBegin("", 0);
    taps = {{0, 0, 0}, {1, 262, 179}, {0, 262, 179}, {1, 64, 239}, {0, 64, 239}, {1, 350, 149},
            {0, 350, 149}, {1, 187, 286}, {0, 187, 286}};
    tapAt = 0;
    const char *typed = scriptUiInput("Title", "Label:", "");
    if (ok && strcmp(typed, "hI") != 0)
    {
        ok = false;
        snprintf(why, sizeof(why), "the keys h, Shift, i then OK gave \"%s\"", typed);
    }
    // a keyboard still types, 200 characters and more
    taps = {{0, 0, 0}};
    tapAt = 0;
    for (int i = 0; i < 200; i++)
        keys.push_back('a' + i % 26);
    keys.push_back(SCRIPT_UI_KEY_ENTER);
    typed = scriptUiInput("Title", "Label:", "");
    if (ok && strlen(typed) != 200)
    {
        ok = false;
        snprintf(why, sizeof(why), "200 characters typed gave %d", (int)strlen(typed));
    }
    keys.clear();
    scriptUiRelease();
    scriptSetUiPort(NULL);
    if (ok)
    {
        passed++;
        printf("[PASS] ui: text and pixels in a canvas; uiInput()'s keys to tap\n");
    }
    else
    {
        failed++;
        printf("[FAIL] ui: canvas text, pixels, uiInput() keys: %s\n", why);
    }
}

// The caret of a text box and of uiInput() moves: with the arrows, Home and
// End, with a finger; letters go in, and go, where it is.
static void runUiCaretTest()
{
    using namespace uitest;
    static const ScriptUiPort wide = {width480, height320, fill, NULL, NULL, NULL, present, pointerPlayed, key, wait};
    scriptSetUiPort(&wide);
    bool ok = true;
    char why[160] = "";
    auto expect = [&](const char *what, const char *got, const char *want) {
        if (ok && strcmp(got, want) != 0)
        {
            ok = false;
            snprintf(why, sizeof(why), "%s: \"%s\", not \"%s\"", what, got, want);
        }
    };
    for (int theme = 0; theme < 3; theme++)
    {
        const int L = SCRIPT_UI_KEY_LEFT, R = SCRIPT_UI_KEY_RIGHT, home = SCRIPT_UI_KEY_HOME, end = SCRIPT_UI_KEY_END,
                  del = SCRIPT_UI_KEY_DELETE;
        scriptUiTheme(theme);
        scriptUiBegin("", 0);
        // (30 high: 5x7 letters twice as big, 12 pixels each, from x = 16;
        // once as big in the compact look)
        const int box = scriptUiTextBox(10, 100, 200, 30, "abcd");
        auto play = [&](std::initializer_list<int> list) {
            keys.assign(list.begin(), list.end());
            taps = {{0, 0, 0}};
            tapAt = 0;
            scriptUiUpdate();
            scriptUiUpdate();
        };
        play({SCRIPT_UI_KEY_TAB});
        play({'X'});
        expect("typed at the end", scriptUiText(box), "abcdX");
        play({L, L, 'Y'});
        expect("two to the left, typed", scriptUiText(box), "abcYdX");
        play({8});
        expect("the one before taken out", scriptUiText(box), "abcdX");
        play({home, 8, 'Z', R, del});
        expect("Home, typed, one to the right, Delete", scriptUiText(box), "ZacdX");
        play({end, R, del, 'e', 127});
        expect("at the end nothing to the right", scriptUiText(box), "ZacdX");
        play({home, L, L, '1'});
        expect("nor before the start", scriptUiText(box), "1ZacdX");
        // its text given by the script: the caret after it
        scriptUiSetText(box, "hello");
        play({'!'});
        expect("a new text", scriptUiText(box), "hello!");
        // longer than its room: the caret still where it is
        scriptUiSetText(box, "");
        for (int i = 0; i < 95; i++)
            play({'a' + i % 26});
        play({'+'});
        if (ok && strlen(scriptUiText(box)) != 95)
        {
            ok = false;
            snprintf(why, sizeof(why), "a full box holds %d", (int)strlen(scriptUiText(box)));
        }
        play({home, del, '>'});
        if (ok && strncmp(scriptUiText(box), ">bcdef", 6) != 0)
        {
            ok = false;
            snprintf(why, sizeof(why), "the start of a long text: \"%.8s\"", scriptUiText(box));
        }
        if (theme == SCRIPT_UI_THEME_CLASSIC || theme == SCRIPT_UI_THEME_COMPACT)
        {
            // a finger between b and c, then slid between c and d
            const int step = theme == SCRIPT_UI_THEME_CLASSIC ? 12 : 6;
            scriptUiSetText(box, "abcd");
            keys.clear();
            taps = {{0, 0, 0}, {1, 16 + 2 * step, 115}, {0, 16 + 2 * step, 115}, {0, 0, 0}};
            tapAt = 0;
            for (int i = 0; i < 4; i++)
                scriptUiUpdate();
            play({'-'});
            expect("a tap between b and c", scriptUiText(box), "ab-cd");
            taps = {{0, 0, 0}, {1, 16, 115}, {1, 16 + 4 * step, 115}, {0, 16 + 4 * step, 115}, {0, 0, 0}};
            tapAt = 0;
            for (int i = 0; i < 5; i++)
                scriptUiUpdate();
            play({'='});
            expect("a finger slid", scriptUiText(box), "ab-c=d");
            // beyond the text: at its end
            taps = {{0, 0, 0}, {1, 200, 115}, {0, 200, 115}, {0, 0, 0}};
            tapAt = 0;
            for (int i = 0; i < 4; i++)
                scriptUiUpdate();
            play({'.'});
            expect("a tap after the text", scriptUiText(box), "ab-c=d.");
        }
        // uiInput()'s line
        taps = {{0, 0, 0}};
        tapAt = 0;
        keys = {L, L, 'X', home, '<', del, end, '>', SCRIPT_UI_KEY_ENTER};
        expect("uiInput()", scriptUiInput("T", "L", "abcd"), "<bXcd>");
        keys.clear();
        scriptUiRelease();
    }
    scriptUiTheme(0);
    scriptSetUiPort(NULL);
    if (ok)
    {
        passed++;
        printf("[PASS] ui: the caret of a text box and of uiInput() moves\n");
    }
    else
    {
        failed++;
        printf("[FAIL] ui: the caret: %s\n", why);
    }
}

// uiIcon() is a button that shows an icon; uiPopup() opens a list under a widget.
namespace uitest
{
static int iconDots = 0; // the fills inside the button at (100, 50), other than the button's own
static void fillCounted(int x, int y, int w, int h, uint32_t rgb)
{
    if (x >= 102 && x + w <= 132 && y >= 52 && y + h <= 74 && w < 20 && h < 4 && rgb == 0x000000)
        iconDots++;
}
} // namespace uitest

static void runUiIconPopupTest()
{
    using namespace uitest;
    static const ScriptUiPort port = {width, height, fillCounted, NULL, NULL, NULL, present, pointer, key, wait};
    scriptSetUiPort(&port);
    bool ok = true;
    char why[160] = "";
    keys.clear();
    pointerDown = 0;
    scriptUiBegin("", 0);
    const int home = scriptUiIcon(100, 50, 28, 22, "home");
    scriptUiKey(home, 'h');
    iconDots = 0;
    scriptUiUpdate();
    const int smallDots = iconDots;
    if (iconDots < 8)
    {
        ok = false;
        snprintf(why, sizeof(why), "the icon's dots: %d rectangles drawn", iconDots);
    }
    // a button: a touch lifted on it presses it, and so does its key
    pointerX = 110;
    pointerY = 60;
    pointerDown = 1;
    scriptUiUpdate();
    pointerDown = 0;
    int pressed = scriptUiUpdate();
    keys.push_back('h');
    const int byKey = scriptUiUpdate();
    if (ok && (pressed != home || byKey != home))
    {
        ok = false;
        snprintf(why, sizeof(why), "the icon pressed: by touch %d, by its key %d (it is %d)", pressed, byKey, home);
    }
    // uiKeys(0): the key stays for the application to read
    scriptUiKeys(0);
    keys.push_back('h');
    const int left = scriptUiUpdate();
    if (ok && (left != -1 || keys.size() != 1))
    {
        ok = false;
        snprintf(why, sizeof(why), "uiKeys(0): pressed %d, %d keys left (-1 and 1 expected)", left, (int)keys.size());
    }
    keys.clear();
    scriptUiKeys(1);
    // its list: Down then Enter from the option in use, then Escape
    pointerX = pointerY = 0;
    keys = {SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_ENTER};
    const int chosen = scriptUiPopup(home, "Small|Normal|Large", 1);
    keys = {SCRIPT_UI_KEY_ESCAPE};
    const int none = scriptUiPopup(home, "Small|Normal|Large", 1);
    if (ok && (chosen != 2 || none != -1))
    {
        ok = false;
        snprintf(why, sizeof(why), "uiPopup(): Down, Enter gave %d (2 expected); Escape gave %d (-1 expected)", chosen, none);
    }
    // on a button of 32 x 24 or more, the larger drawing: more of it
    scriptUiBegin("", 0);
    scriptUiIcon(100, 50, 34, 26, "home");
    iconDots = 0;
    scriptUiUpdate();
    if (ok && iconDots <= smallDots)
    {
        ok = false;
        snprintf(why, sizeof(why), "the larger icon: %d rectangles, the small one %d", iconDots, smallDots);
    }
    scriptUiBegin("", 0);
    const int home2 = scriptUiIcon(100, 50, 28, 22, "home");
    (void)home2;
    // a line that opens a list of its own ("Size >"): Enter or the right
    // arrow chooses it, and uiPopupBeside() opens that list (the left arrow
    // closes it); the right arrow does nothing on another line
    keys = {SCRIPT_UI_KEY_ENTER};
    const int first = scriptUiPopup(home, "Size >|Again", 0);
    keys = {SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_ENTER};
    const int second = scriptUiPopupBeside(first, "Small|Normal|Large", 0);
    keys = {SCRIPT_UI_KEY_RIGHT};
    const int byArrow = scriptUiPopup(home, "Size >|Again", 0);
    keys = {SCRIPT_UI_KEY_LEFT};
    const int closed = scriptUiPopupBeside(byArrow, "Small|Normal|Large", 0);
    keys = {SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_RIGHT, SCRIPT_UI_KEY_ESCAPE};
    const int plainLine = scriptUiPopup(home, "Size >|Again", 0);
    keys = {SCRIPT_UI_KEY_ENTER};
    const int noLine = scriptUiPopupBeside(7, "Small|Normal|Large", 0);
    if (ok && (first != 0 || second != 1 || byArrow != 0 || closed != -1 || plainLine != -1 || noLine != -1))
    {
        ok = false;
        snprintf(why, sizeof(why),
                 "a list beside a line: %d %d %d %d %d %d (0 1 0 -1 -1 -1 expected)", first, second, byArrow, closed,
                 plainLine, noLine);
    }
    keys.clear();
    scriptUiRelease();
    scriptSetUiPort(NULL);
    if (ok)
    {
        passed++;
        printf("[PASS] ui: uiIcon() is a button with an icon; uiPopup() opens its list, uiPopupBeside() a second one\n");
    }
    else
    {
        failed++;
        printf("[FAIL] ui: uiIcon(), uiPopup(): %s\n", why);
    }
}

int main()
{
    registerBallEffectBindings();
    runAutoDeclareBinaryTest();
    runStructArrayFieldStrideTest();
    runStructArrayMethodSelfPointerTest();
    runOptimizeUnitTest();
    runSafeModeTest();
    runCompileErrorReportTest();
    runLargeGlobalsTest();
    runLargeCodeTest();
    runPointerIndexTest();
    runUnsizedArrayTest();
    runPointerDimensionsTest();
    runStructLayoutTest();
    runStructArgumentsTest();
    runBindStructMacroTest();
    runConstantIndexAndFormatTest();
    runManyArgumentsTest();
    runBuiltinHandleTest();
    runVarargsOrderTest();
    runCharPointerArgumentsTest();
    runNamedBindingParametersTest();
    runDefineCommentTest();
    runPreprocessorTest();
    runHeaderTest();
    runDeepExpressionTest();
    runNamesAndStructLimitTest();
    runShaderTest();
    runVectorFunctionTest();
    runDivisionRoutineTest();
    runVectorBuiltinsTest();
    runSwitchErrorsTest();
    runFfloatConstantTest();
    runGenerateBinaryTest(
        "generates executable binary: empty function",
        "void main(){}");
    runGenerateBinaryTest(
        "generates executable binary: arithmetic + control flow",
        "void main(){int a; int b; int sum; a=1; b=0; "
        "for (a = 0; a < 5; a++) { if (a < 3) { b = b + a; } else { b = b - a; } } "
        "sum = b;}");
    // Regression test for a real bug found via QEMU execution: addInstr()
    // was silently dropping opCodeType::data entries (the ".bytes 4" jump-
    // table reservations that precede every external reference and every
    // declared function's own stack-size slot), so the jump table never
    // reserved instruction-stream space and every subsequent l32r/callExt
    // pointed at the wrong address. This script's external call exercises
    // that path directly -- entryOffset must be at or past 2 reserved
    // slots (handle/setResult) instead of 1.
    runGenerateBinaryTest(
        "generates executable binary: external function call",
        "external void setResult(int a); void main(){int a; a=7; setResult(a*6);}");
    // Regression test found via the sc_examples corpus (ballscardputer.sc):
    // visitnode.cpp's comparisonNode codegen emits "blt%s"/"bge%s" with a
    // "u" suffix (asmInstructionsName[]'s blt/bge entries) whenever either
    // compared operand is uint32_t, but asm_parser.cpp's opcode dispatch
    // only recognized the signed "blt"/"bge" strings -- any script
    // comparing a uint32_t (`while (h < 700)` with `uint32_t h`, as
    // ballscardputer.sc's main loop does) failed to assemble with "Opcode
    // bltu not found", even though bin_bltu()/bin_bgeu() (asm_encoders.h)
    // already correctly encode the real BLTU/BGEU Xtensa opcodes -- they
    // just weren't wired into the dispatch. Fixed by adding "bltu"/"bgeu"
    // dispatch entries alongside "blt"/"bge".
    runGenerateBinaryTest(
        "generates executable binary: unsigned (uint32_t) comparison uses bltu",
        "void main(){uint32_t h; h=0; while (h < 700) { h = h + 1; }}");
    // Regression test found via the sc_examples corpus (squaresani.sc,
    // which has three __ASM__ functions -- setTime()/millis()/
    // elapseMillis() -- all starting with "entry a1,32" and ending with
    // "retw.n"): visitnode.cpp's _visitstringNode() (which strips the
    // surrounding quotes off each __ASM__ instruction-line string
    // literal) used to do it with an in-place memmove() on
    // nd->getText()'s buffer. Text::addText() (stackfunctions.cpp)
    // deduplicates identical string literals to the same underlying
    // buffer, so a second __ASM__ function repeating a line verbatim from
    // an earlier one shared that buffer -- and got it stripped a second
    // time, eating one more character off each end ("entry a1,32" ->
    // "ntry a1,3" -> "try a1," the 3rd time), which the assembler then
    // rejected as an unrecognized opcode. Fixed by building a fresh
    // stripped copy instead of mutating the (possibly shared) source
    // buffer in place.
    runGenerateBinaryTest(
        "generates executable binary: two __ASM__ functions sharing an identical instruction line",
        "uint32_t __baseTime[1];"
        "__ASM__ void setTime(){\"entry a1,32\" \"retw.n\"}"
        "__ASM__ void otherTime(){\"entry a1,32\" \"retw.n\"}"
        "void main(){}");
    // Regression test found via the sc_examples corpus (tetris.sc, which
    // calls `!checkCollision(...)` in three different functions):
    // visitnode.cpp's TokenNot codegen (the `!expr` operator) labels its
    // branch target "label_not_<for_if_num2>" but, unlike every other
    // user of that shared counter (the __test_safe_%d array-bounds check
    // and loop_label_%d), never incremented it afterward -- so every `!`
    // anywhere in a script reused the exact same label name. Fine for a
    // script with a single `!`; "label label_not_999 is already declared"
    // (an assembler error, since two different functions both defined
    // "label_not_999") for any script using it more than once. Fixed by
    // adding the same `for_if_num2++` the other three call sites already
    // have.
    runGenerateBinaryTest(
        "generates executable binary: '!' operator used in two different functions gets distinct labels",
        "bool f(int a){ if (!a) { return 1; } return 0; }"
        "bool g(int a){ if (!a) { return 1; } return 0; }"
        "void main(){ int x; x = f(1); int y; y = g(0); }");
    runPieTest();
    runVectorizeTest();
    runLoadAndRelocateTest();
    // Not included here: ballEffectScript (structs + external calls) reliably
    // hits a pre-existing bug in Parser::parse() itself under ASan -- a raw
    // NodeToken* cached across a p_realloc() that can move the underlying
    // array (see parseDefFunction/addChildFront), unrelated to the
    // assembler. It's the same class of issue as the change_type bug found
    // earlier this session, just triggered more reliably by this script's
    // nesting. createBinary() is never reached when it happens.
    runEquivalenceTest(
        "optimized/unoptimized equivalence: nested for/if with +=/-=",
        "void main(){int a; int b; int sum; a=1; b=0; "
        "for (a = 0; a < 5; a++) { if (a < 3) { b = b + a; } else { b = b - a; } } "
        "sum = b;}");
    // Branch-immediate (blti/beqi/bgei/bnei) codegen correctness, for
    // every comparison operator, in the "small" (target _end) comparator
    // block -- see visitnode.cpp's isBranchImmediate()/valBranchImmediate()
    // and _visitcomparatorNode(). Each single-statement if body keeps
    // nd->_total_size well under the 127 threshold that would instead pick
    // the "large" (target _if) block (already covered, for '<' only, by
    // the nested for/if test above and gen_arithmetic.cpp's QEMU case,
    // both real-hardware-verified).
    //
    // r1 collects one distinct bit per operator's TRUE case, plus the
    // 256-vs-128 boundary case (regression coverage for a real bug found
    // in upstream v1's valBranchImmediate(): it mapped both 128 and 256 to
    // b4const index 14, when 256 should be index 15 -- v2's port fixes
    // this, see visitnode.cpp) and one non-eligible-immediate case (11 is
    // not in Xtensa's b4const table, so `a<11` must fall back to the
    // ordinary register-register `bge`, exercising that this new
    // eligibility check doesn't regress the pre-existing path). Expected
    // 0xFF (all eight bits set) only if every TRUE case is actually taken.
    //
    // r2 mirrors the same eight cases with each comparison's FALSE
    // outcome (or, for the boundary/fallback pair, the value that must
    // NOT satisfy them) -- expected 0 only if none of them wrongly
    // branch. Together these catch both "branch never taken" and "branch
    // always taken" classes of bug per operator, e.g. an inverted compop
    // or a wrong leftl/numl register swap for that specific case.
    runCorrectnessTest(
        "branch-immediate (blti/beqi/bgei/bnei): true cases all taken (r1 == 0xFF)",
        "void main(){int a; int r1; int r2; r1=0; r2=0; "
        "a=3; if(a<5){r1=r1+1;} "
        "a=5; if(a==5){r1=r1+2;} "
        "a=6; if(a!=5){r1=r1+4;} "
        "a=5; if(a>=5){r1=r1+8;} "
        "a=6; if(a>5){r1=r1+16;} "
        "a=5; if(a<=5){r1=r1+32;} "
        "a=256; if(a==256){r1=r1+64;} "
        "a=9; if(a<11){r1=r1+128;} "
        "a=7; if(a<5){r2=r2+1;} "
        "a=6; if(a==5){r2=r2+2;} "
        "a=5; if(a!=5){r2=r2+4;} "
        "a=4; if(a>=5){r2=r2+8;} "
        "a=5; if(a>5){r2=r2+16;} "
        "a=6; if(a<=5){r2=r2+32;} "
        "a=128; if(a==256){r2=r2+64;} "
        "a=12; if(a<11){r2=r2+128;} "
        "}",
        60, 255);
    runCorrectnessTest(
        "branch-immediate (blti/beqi/bgei/bnei): false cases all skipped (r2 == 0)",
        "void main(){int a; int r1; int r2; r1=0; r2=0; "
        "a=3; if(a<5){r1=r1+1;} "
        "a=5; if(a==5){r1=r1+2;} "
        "a=6; if(a!=5){r1=r1+4;} "
        "a=5; if(a>=5){r1=r1+8;} "
        "a=6; if(a>5){r1=r1+16;} "
        "a=5; if(a<=5){r1=r1+32;} "
        "a=256; if(a==256){r1=r1+64;} "
        "a=9; if(a<11){r1=r1+128;} "
        "a=7; if(a<5){r2=r2+1;} "
        "a=6; if(a==5){r2=r2+2;} "
        "a=5; if(a!=5){r2=r2+4;} "
        "a=4; if(a>=5){r2=r2+8;} "
        "a=5; if(a>5){r2=r2+16;} "
        "a=6; if(a<=5){r2=r2+32;} "
        "a=128; if(a==256){r2=r2+64;} "
        "a=12; if(a<11){r2=r2+128;} "
        "}",
        64, 0);
    runEquivalenceTest(
        "optimized/unoptimized equivalence: repeated-read arithmetic",
        "void main(){int a; int b; a = 7; b = a + a + a; a = b - a; }");

    // Iterative Fibonacci (fib(0)=0, fib(1)=1 convention -> fib(10)=55).
    // `fib` itself never gets its own stack slot -- "fib=a;" is the last
    // statement and its result is never read afterward, so the compiler
    // just leaves the answer sitting in `a`'s slot (stack offset 60,
    // found by dumping the generated assembly -- see content.display()
    // output for "s32i a15,a1,60"). Verified by hand and cross-checked
    // against MiniXtensa (this test) and real QEMU execution
    // (test/qemu/gen_fibonacci.cpp) before being added here.
    static const char *fibonacciScript =
        "void main(){int n; n=10; int a; a=0; int b; b=1; int i; "
        "for (i=0;i<n;i++) { int t; t=a+b; a=b; b=t; } int fib; fib=a;}";
    runCorrectnessTest("fibonacci: fib(10) == 55", fibonacciScript, 60, 55);

    // Unsigned / and % by a constant power of two strength-reduce to
    // srli/extui (visitnode's movi peek); signed stays on quos/rems (a
    // shift would round toward minus infinity). Constants stay inside
    // movi's range: MiniXtensa has no l32r. r (second local, offset 60
    // as ternaryValueScript's) collects:
    //   u=1000: u/8 = 125, u%256 = 232, u/1 = 1000, u%1 = 0, u%16 = 8
    //   s=-1000: s/4 = -250 (toward zero), s%8 = 0
    // r = 125 + 232*2 + 1000*3 + 0 + 8 - 250 + 0 = 3347
    static const char *divPow2Script =
        "void main(){uint32_t u; u=1000; int r; r=0; int s; s=0-1000; "
        "r = r + u/8; "
        "r = r + (u%256)*2; "
        "r = r + (u/1)*3; "
        "r = r + u%1; "
        "r = r + u%16; "
        "r = r + s/4; "
        "r = r + s%8; "
        "int t; t=0-7; "
        "r = r + t/2; "
        "r = r + s/8; "
        "r = r + s/1; }";
    // the signed additions: -7/2 = -3 (toward zero, not -4), -1000/8 =
    // -125, -1000/1 = -1000 -> 3347 - 3 - 125 - 1000 = 2219
    runCorrectnessTest("/ and % by a power of two, signed and unsigned: r == 2219", divPow2Script, 60, 2219);

    // x ^ n for a whole n written in the script: n - 1 multiplications,
    // their partial products in the register under x's. (It copied x to
    // a10 first, whatever a10 held, and the optimizer then dropped x's
    // value: 3^3 gave 81, 2^10 gave 41472.) With b = 3 and a = 2:
    //   b^3 = 27, b^4 = 81, 2^10 = 1024, b^2 = 9, b^1 = 3, b^0 = 1,
    //   and one deep in an expression, where the registers under it are
    //   in use: a + (b * (a - (b + (a * (b^3))))) = 2 + 3 * (2 - 57) = -163
    // r = 27 + 81 + 1024 + 9 + 3 + 1 - 163 = 982
    static const char *powerScript =
        "void main(){int b; b=3; int r; r=0; int a; a=2; "
        "r = r + b^3; "
        "r = r + b^4; "
        "r = r + 2^10; "
        "r = r + b^2; "
        "r = r + b^1; "
        "r = r + b^0; "
        "r = r + (a + (b * (a - (b + (a * (b^3)))))); }";
    runCorrectnessTest("a whole number to a power written in the script: r == 982", powerScript, 60, 982);

    // Zero-overhead loops (optimize.cpp's zeroOverheadLoops()): counted
    // for and while loops without a call become `loop`, run here by
    // MiniXtensa's LBEG/LEND/LCOUNT. main's result comes back in a2:
    //   for 0..9: 45; while j=3..15 (the s<1000 test never ends it): +117;
    //   a for that runs 0 times: +0; a for left by break at m=7: +7;
    //   for i=2..n-1 with n=12, a continue on even i: 3+5+7+9+11 = 35;
    //   for q=1..4 (<=): +10; for q=9..8 (<=, none): +0
    // = 214. At least five loops have to be converted.
    {
        printf("RUNNING: %s\n", "zero-overhead loops: for, while, <=, none, break, continue == 214");
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            Parser p;
            p.clean();
            content.clear();
            header.clear();
            footer.clear();
            Script sc;
            sc.addContent(strdup("int main(){ int s=0; int n=12; "
                                 "for (int i=0;i<10;i++) { s=s+i; } "
                                 "int j=3; while (j<16 && s<1000) { s=s+j; j++; } "
                                 "for (int k=5;k<3;k++) { s=s+100; } "
                                 "for (int m=0;m<20;m++) { if (m==7) break; s=s+1; } "
                                 "for (int i=2;i<n;i++) { if ((i & 1)==0) continue; s=s+i; } "
                                 "for (int q=1;q<=4;q++) { s=s+q; } "
                                 "for (int q=9;q<=8;q++) { s=s+1000; } "
                                 "return s; }"));
            sc.init();
            p.parse(&sc, &__allTokens);
            bool ok = Error.error == 0;
            int loops = 0;
            for (int i = 0; ok && i < content.size(); i++)
                if (strncmp(content.getText(i), "loop ", 5) == 0)
                    loops++;
            if (ok && loops < 5)
            {
                printf("       %d loops converted, expected at least 5\n", loops);
                ok = false;
            }
            if (ok)
            {
                vect<char *> lines = snapshotText(content);
                const char *err = NULL;
                MiniXtensa vm;
                if (!vm.run(lines, &err))
                {
                    printf("       could not interpret (unsupported: %s)\n", err ? err : "?");
                    ok = false;
                }
                else if (vm.regs[2] != 214)
                {
                    printf("       expected 214 in a2, got %d\n", vm.regs[2]);
                    ok = false;
                }
                lines.empty();
            }
            fflush(stdout);
            _exit(ok ? 0 : 1);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
        {
            passed++;
            printf("[PASS] zero-overhead loops\n");
        }
        else
        {
            failed++;
            printf("[FAIL] zero-overhead loops\n");
        }
    }

    // `?:` and bare comparisons as values, as in v1: in an assignment, an
    // initializer, a return value or a call argument, the right-hand side
    // is a full expression (comparisons, && ||, ?:), not only arithmetic --
    // `t = x > 2 ? 1 : 2;` used to fail with "Expecting ;" (only the
    // parenthesized form `(x > 2) ? 1 : 2` compiled). Each line appends one
    // digit to r (second local: stack offset 60): 1 2 3 1 6 9.
    static const char *ternaryValueScript =
        "void main(){int x; int r; int t; x=3; r=0; "
        "t = x > 2 ? 1 : 2; r = r*10 + t; "
        "t = x < 2 ? 1 : 2; r = r*10 + t; "
        "t = x == 3 && r > 0 ? 3 : 4; r = r*10 + t; "
        "t = x > 2; r = r*10 + t; "
        "t = x < 1 ? 5 : x < 5 ? 6 : 7; r = r*10 + t; "
        "t = x != 3 || r < 0 ? 8 : 9; r = r*10 + t; }";
    runCorrectnessTest("?: and comparisons as values: r == 123169", ternaryValueScript, 60, 123169);
    runEquivalenceTest("optimized/unoptimized equivalence: ?: and comparisons as values", ternaryValueScript);
    static const char *ternaryInitScript =
        "void main(){int x; int r; x=7; int a = x > 5 ? 40 : 50; int b = x >= 8 ? 1 : 2; r = a + b; }";
    runCorrectnessTest("?: in an initializer: r == 42", ternaryInitScript, 60, 42);


    // `else if` chain, with and without braces, ending in a plain else:
    // i=0 adds 1, i=1,2 add 10 each, i=3,4 add 100 each, i=5 adds 1000.
    // The trailing else used to attach to the first `if` instead of the
    // last `else if` (see the TokenKeywordElse branch of
    // Parser::parseStatement()): the first branch then also ran the final
    // else block and the "nothing matched" case ran nothing. r's slot is
    // stack offset 60 (second declared local, same
    // as `a` in the fibonacci script above).
    static const char *elseIfChainScript =
        "void main(){int i; int r; r=0; for(i=0;i<6;i++){ if(i<1) r=r+1; "
        "else if(i<3) r=r+10; else if(i<5){ r=r+100; } else r=r+1000; } }";
    runCorrectnessTest("else-if chain picks exactly one branch: r == 1221", elseIfChainScript, 60, 1221);
    runEquivalenceTest("optimized/unoptimized equivalence: else-if chain", elseIfChainScript);

    // A multiply by 2/3/5/9 folded into add/addx2/addx4/addx8 inside an
    // `if` condition. The condition is generated after the if's body with
    // the buffer iterator rewound in front of it, and Text::blankCurrent()
    // (which the fold uses to drop the constant's movi) used to free the
    // buffer's *last* line instead of the one at the iterator: here the
    // inner if's `label_.._end:` and main()'s `entry`, so assembly failed
    // with "label not found".
    static const char *foldInConditionScript =
        "void main(){int n; n=5; int k; k=10; if (n*3 == 15) { if (n*5 == 25) k=k+1; } "
        "if (n*9 == 45) k=k+1; }";
    runGenerateBinaryTest("generates executable binary: constant-multiply fold inside an if condition", foldInConditionScript);
    runEquivalenceTest("optimized/unoptimized equivalence: fibonacci", fibonacciScript);
    runGenerateBinaryTest("generates executable binary: fibonacci", fibonacciScript);

    // Same computation, but n is passed as a real function argument
    // (void main(int n)) instead of baked into the script text -- see
    // runArgumentPassingLoadTest()'s comment and asm_execute.h's
    // runExecutableWithArgs for how a parameterized function's argument
    // actually gets marshaled in.
    static const char *fibonacciArgScript =
        "void main(int n){int a; a=0; int b; b=1; int i; "
        "for (i=0;i<n;i++) { int t; t=a+b; a=b; b=t; } int fib; fib=a;}";
    runGenerateBinaryTest("generates executable binary: fibonacci (n as argument)", fibonacciArgScript);
    runArgumentPassingLoadTest(
        "load a with-argument function and find its one function record (execution itself is QEMU-verified, see test/qemu/)",
        "void main(int n){int a; a=0; int b; b=1; int i; "
        "for (i=0;i<n;i++) { int t; t=a+b; a=b; b=t; } int fib; fib=a;}");
    runArgumentPassingLoadTest(
        "with-argument function containing a string literal keeps args_num",
        "void main(int n){char *s; s=\"hi\"; int a; a=n;}");
    runNamedFunctionLoadTest();
    runSaveLoadBinaryTest();
    runArgumentsClassTest();
    runScriptExecutableTest();
    runJsonBindingStructureTest();

    TestCase tests[] = {
        {
            "empty function",
            "void main(){}",
            noError, NULL, false,
        },
        {
            "arithmetic + variable declaration",
            "void main(){int a; a = 1 + 2 * 3;}",
            noError, "movi", false,
        },
        {
            "if/else",
            "void main(){int a; a = 1; if (a < 2) {a = 3;} else {a = 4;}}",
            noError, NULL, false,
        },
        {
            "while loop",
            "void main(){int a; a = 0; while (a < 10) {a = a + 1;}}",
            noError, NULL, false,
        },
        {
            "for loop",
            "void main(){int i; for (i = 0; i < 10; i++) {int j; j = i;}}",
            noError, NULL, false,
        },
        {
            "float type + ternary",
            "void main(){float a; a = 1.0; int b; b = (a < 2.0) ? 1 : 0;}",
            noError, NULL, false,
        },
        {
            // Regression test: NodeToken::NodeToken(char *_target, nodeType
            // tt) in nodetoken.cpp used to leave _c_size uninitialized,
            // which made addChild() walk phantom children and dereference
            // a null pointer for break/continue nodes. Fixed by adding
            // `_c_size = 0;` in that constructor.
            "continue inside for loop",
            "void main(){int i; for (i = 0; i < 10; i++) {continue;}}",
            noError, NULL, false,
        },
        {
            "break inside while loop",
            "void main(){int i; i = 0; while (i < 10) {break;}}",
            noError, NULL, false,
        },
        {
            "struct definition and use",
            "struct point {int x; int y;}; point p; void main(){p.x = 1; p.y = 2;}",
            noError, NULL, false,
        },
        // A trailing ';' after a struct definition -- `struct point
        // {...};`, the natural C habit -- is now *required* (matching v1's
        // sibling projects and ordinary C/C++ struct syntax), not merely
        // tolerated. Omitting it must be caught as an ordinary missing-
        // semicolon parse error, the same way `int a; a = 1}` is caught
        // below, rather than silently accepted or misparsed.
        {
            "struct definition missing its required trailing ';' is a parse error",
            "struct point {int x; int y;} point p; void main(){p.x = 1; p.y = 2;}",
            expectingSemicolon, NULL, false,
        },
        {
            "external function + variable declaration and call",
            "external void show(); external uint32_t rnd(uint32_t s); "
            "void main(){uint32_t h; h = rnd(10); show();}",
            noError, "callExt", false,
        },
        {
            "missing semicolon is a parse error",
            "void main(){int a; a = 1}",
            expectingSemicolon, NULL, false,
        },
        {
            "using an undeclared variable is a parse error",
            "void main(){a = 1;}",
            impossibletofindvariabledeclaration, NULL, false,
        },
        {
            "calling an undeclared function is a parse error",
            "void main(){doesNotExist();}",
            functionnotfound, NULL, false,
        },
        // the script's own tasks (script_tasks.h): parser.cpp's
        // rewriteTaskCall() turns them into the __ built-ins
        {
            "tasks: startTask, startTaskOn, waitTask, taskRunning, stopTask, lock, unlock",
            "int counter; void worker(int id){lock(0); counter = counter + id; unlock(0);}\n"
            "int main(){int t = startTask(worker, 1); int u = startTaskOn(worker, 2, 1, 3, 4096);\n"
            "waitTask(t); if (taskRunning(u) == 1) stopTask(u); waitTask(startTask(worker, 3)); return counter;}",
            noError, "__startTaskOn", false,
        },
        {
            "tasks: lock() and unlock() become the built-ins",
            "int c; void main(){lock(3); c = 1; unlock(3);}",
            noError, "__taskOp", false,
        },
        {
            "tasks: startTask() of a function the script does not have is an error",
            "void main(){int t = startTask(nothing, 1);}",
            taskFunction, NULL, false,
        },
        {
            "tasks: a task function returning a value is an error",
            "int f(int a){return a;} void main(){int t = startTask(f, 1);}",
            taskFunction, NULL, false,
        },
        {
            "tasks: a task function without the int parameter is an error",
            "void f(){} void main(){int t = startTaskOn(f, 1, 0, 1, 4096);}",
            taskFunction, NULL, false,
        },
        {
            "tasks: lock() inside a function whose name starts with lock",
            "int c; int lockAndCount(){lock(1); c = c + 1; unlock(1); return c;} void main(){lockAndCount();}",
            noError, "__taskOp", false,
        },
        {
            "tasks: a script's own lock() is called, not the built-in",
            "int c; void lock(int n){c = c + n;} void main(){lock(2);}",
            noError, NULL, false,
        },
        // This test only exercises Parser::parse() (checked below via
        // mustContainAsm), not createBinary() -- with the float-division
        // and FP-opcode-dispatch gaps fixed (see visitnode.cpp's _div[]
        // and asm_parser.cpp's div0.s/nexp01.s/etc. dispatch), the
        // resulting assembly for this exact script (given explicit
        // `external` declarations, see examples/BouncingBalls.ino) does
        // now assemble to a valid binary, and reliably so: nodetoken.h's
        // `children` used to be an inline array of NodeToken values,
        // grown via realloc -- which can move, silently invalidating any
        // raw NodeToken* held into it (only a few of the many such
        // pointers, e.g. current_node, were patched up after the fact;
        // current_cntx and others weren't). A script this size (struct
        // with a constructor + 2 methods, an array of structs, several
        // external declarations, nested loops) reliably triggered it --
        // 0/30 successful runs of the full create+execute pipeline before
        // the fix, 30/30 after. See nodetoken.h's comment on `children`
        // for the actual fix (children are now individually
        // heap-allocated and never move).
        //
        // *This* script -- without explicit externals, relying only on
        // registerBallEffectBindings()'s bindFunction() auto-declare --
        // used to be unable to reach createBinary() at all: the
        // auto-declare path (parseFunctionCall()/getVariable() in
        // parser.cpp) parsed the synthesized declaration into a throwaway
        // scratch NodeToken (extra_parser) that's never a descendant of
        // `program`, so program.visitNode() never walked it and its
        // jump-table header reservation never got emitted -- even though
        // the declaration was correctly registered for name lookup
        // (functions/main_context), so parsing itself succeeded. Fixed by
        // parsing straight into `program` instead of `extra_parser` in
        // both auto-declare sites. See runAutoDeclareBinaryTest() below
        // for the createBinary()/createExecutableFromBinary() regression
        // coverage this comment used to say was missing.
        {
            "bouncing balls effect (struct + host bindings, no external decls)",
            ballEffectScript,
            noError, "callExt", false,
        },
        {
            // stringToInt() returned a uint16_t: 400000 elements became
            // 6784, and the globals after the array overlapped it
            "array of more than 65535 elements: its whole size reserved",
            "uint16_t big[400000]; int after; void main(){ after = 1; }",
            noError, ".bytes 800000", false,
        },
        {
            // ... and 65537 in a comparison became 1: beqi/bnei a2,1
            "a constant over 65535 compared with: not cut to 16 bits",
            "void main(){ int x; int y; x = 3; y = 0; if (x == 65537) { y = 7; } }",
            noError, ".bytes 4 01 00 01 00", false,
        },
    };

    int n = sizeof(tests) / sizeof(tests[0]);
    for (int i = 0; i < n; i++)
        runTest(tests[i]);

    runMissingBindingTest();
    runRecompileAfterErrorTest();
    runNestedErrorCleanupTest();
    runStructParameterBindingTest();
    runExecutableAllocatorTest();
    runStreamLoadTest();
    runCodeMemoryTest();
    runCompileProgressTest();
    runPairsAfterTest();
    runNetworkTest(); // last: it binds the net functions for every later compile
    runUiTest();      // and the ui functions
    runUiWidgetsTest();
    runUiCancelledTouchTest();
    runUiCanvasTextTest();
    runUiCaretTest();
    runUiIconPopupTest();
    printf("\n%d passed, %d failed, %d known-crash (of %d)\n", passed, failed, knownCrashes, passed + failed + knownCrashes);
    return failed ? 1 : 0;
}
