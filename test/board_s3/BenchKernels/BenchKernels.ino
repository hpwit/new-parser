// Board check of the benchmark kernels (test/bench), printing START/RESULT:
// each runs as a script and as the same source in C++ (Arduino's options,
// -Os), must give the same values, and is timed, best of 5 runs; the
// script also with its loops vectorized (ESP32-S3), and the time to
// compile it. kernels.h is written by test/bench/run.py --sketch.
// The kernels the compiler is known to get wrong (KNOWN in run.py) are run
// and shown, but do not make the result a failure.
#include "script_executable.h"
#include "binding.h"
#include "vectorize.h"
#include "esp_timer.h"
#include <math.h>
#include <functional>
#include "bench.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

#define RUNS 5
#if CONFIG_IDF_TARGET_ESP32S3
#define MODES 2
#else
#define MODES 1  // no vector unit: the vector column stays 0
#endif

static uint32_t sum;
void emit(int v) { sum = sum * 31 + (uint32_t)v; }
float root(float x) { return sqrtf(x); }

// the best time of RUNS runs; *first is what the first one emitted (the
// globals keep their values, so the next runs may differ)
static int timeIt(std::function<void()> f, uint32_t *first)
{
  int64_t best = 1 << 30;
  for (int r = 0; r < RUNS; r++) {
    sum = 0;
    int64_t t = esp_timer_get_time();
    f();
    t = esp_timer_get_time() - t;
    if (t < best)
      best = t;
    if (r == 0)
      *first = sum;
  }
  return (int)best;
}

void setup()
{
  Serial.begin(115200);
  delay(1500);
  printf("START BenchKernels\n");
  bindFunction((char *)"void", (char *)"emit", (char *)"int v", (void *)emit);
  bindFunction((char *)"float", (char *)"root", (char *)"float x", (void *)root);
  printf("%-10s %8s %8s %8s %6s %6s %9s\n", "us", "C++", "script", "vector", "scr/C", "bytes", "compile");
  int bad = 0, count = 0;
  float logs = 0;
  for (int n = 0; n < kernelCount; n++) {
    const kernel &k = kernels[n];
    uint32_t want, got[2] = { 0, 0 };
    int native = timeIt(k.native, &want), t[2] = { 0, 0 }, compile = 0, bytes = 0;
    bool ok = true;
    for (int v = 0; v < MODES; v++) {
      setLoopVectorize(v == 1);
      char *text = strdup(k.script);
      int64_t c = esp_timer_get_time();
      ScriptExecutable exec = parseScript(text);
      c = esp_timer_get_time() - c;
      free(text);
      if (!exec.isExeExists()) {
        printf("%-10s does not compile\n", k.name);
        ok = false;
        break;
      }
      t[v] = timeIt([&]() { exec.execute("main"); }, &got[v]);
      if (v == 0) {
        compile = (int)c;
        bytes = exec.exe.binary_size;
      }
      exec.free();
    }
    ok = ok && got[0] == want && (MODES == 1 || got[1] == want);
    printf("%-10s %8d %8d %8d %6.2f %6d %7dms  %s\n", k.name, native, t[0], t[1], (float)t[0] / native, bytes,
           compile / 1000, ok ? "same" : k.known ? "known failure" : "DIFFERENT");
    if (ok) {
      logs += logf((float)t[0] / native);
      count++;
    } else if (!k.known)
      bad++;
  }
  if (count)
    printf("geometric mean of script / C++: %.2f (%d kernels)\n", expf(logs / count), count);
  printf("RESULT %s\n", bad ? "FAIL" : "PASS");
}

void loop()
{
  delay(1000);
}
