// Board check of the regression programs (test/fuzz/regressions), printing
// START/RESULT: each is compiled on the board, without and with vector
// code, run, and what it emits compared with its C reference (progs.h,
// written by make_progs.py). Runs what the computer's tests can't: the
// compiler itself on the chip (it found a number cut to 2147483647 there,
// where a long has 32 bits).
#include "script_executable.h"
#include "binding.h"
#include "vectorize.h"
#include "progs.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static uint32_t hash;
static int count;

static void emit(int v)
{
  hash = hash * 31 + (uint32_t)v + 1;
  count++;
}

// as in test/fuzz/fuzz.py
static int ext1(int v)
{
  return v * 3 + 1;
}

static int ext2(int a, int b)
{
  return a - 2 * b;
}

void setup()
{
  Serial.begin(115200);
  delay(1500);
  printf("START Regressions\n");
  bindFunction((char *)"void", (char *)"emit", (char *)"int", (void *)emit);
  bindFunction((char *)"void", (char *)"emitf", (char *)"ffloat", (void *)emit);
  bindFunction((char *)"int", (char *)"ext1", (char *)"int", (void *)ext1);
  bindFunction((char *)"int", (char *)"ext2", (char *)"int,int", (void *)ext2);
  int bad = 0, runs = 0;
  uint32_t heap = 0;
  for (const Program &p : programs)
    for (int vec = 0; vec < 2; vec++) {
      setLoopVectorize(vec == 1);
      ScriptExecutable exec = parseScript(p.script);
      runs++;
      if (!exec.isExeExists()) {
        printf("FAIL %s does not compile\n", p.name);
        bad++;
        continue;
      }
      hash = 0;
      count = 0;
      exec.execute("main");
      if (count != p.count || hash != p.hash) {
        printf("FAIL %s%s: %d values, expected %d\n", p.name, vec ? " (vector code)" : "", count, p.count);
        bad++;
      }
      exec.free();
      if (runs == 4)
        heap = ESP.getFreeHeap();
    }
  printf("%d runs, %d failed; free heap after 4 runs %u, at the end %u\n", runs, bad, (unsigned)heap,
         (unsigned)ESP.getFreeHeap());
  printf("RESULT %s\n", bad ? "FAIL" : "PASS");
}

void loop()
{
  delay(1000);
}
