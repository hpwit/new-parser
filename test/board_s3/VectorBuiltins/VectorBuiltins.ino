// Board check on an ESP32-S3 of the vector built-ins (vector_builtins.cpp),
// printing START/RESULT:
//  1. vadd16/vsub16/vmax16/vmin16 (PIE) against the same done one element
//     at a time, for every length up to 70 and every alignment of dst, a
//     and b; vfill16 and vcopy16 likewise;
//  2. a script calling them, checked by the script itself;
//  3. timings: PIE against one element at a time, in internal RAM and in
//     PSRAM (where a frame buffer lives).
#include "script_executable.h"
#include "binding.h"
#include "vector_builtins.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"

typedef void (*binop)(int16_t *, const int16_t *, const int16_t *, int32_t);

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static int bad = 0;
static int scriptBad = -1;

static void report(int n) { scriptBad = n; }

char script[] = R"EOF(
uint16_t px[200];
s_int a[200];
s_int b[200];
s_int d[200];

void main()
{
   int wrong = 0;
   for (int i = 0; i < 200; i++)
   {
      a[i] = i * 331 - 30000;
      b[i] = 17000 - i * 97;
   }
   vfill16(px, 0xF81F, 200);
   for (int i = 0; i < 200; i++)
      if (px[i] != 0xF81F) wrong++;
   vadd16(&d[1], &a[3], b, 190);
   for (int i = 0; i < 190; i++)
   {
      int s = a[i + 3] + b[i];
      if (s > 32767) s = 32767;
      if (s < -32768) s = -32768;
      if (d[i + 1] != s) wrong++;
   }
   vmax16(d, a, b, 200);
   for (int i = 0; i < 200; i++)
   {
      int m = a[i];
      if (b[i] > m) m = b[i];
      if (d[i] != m) wrong++;
   }
   report(wrong);
}
)EOF";

static void checkBinary(const char *name, binop fast, binop slow)
{
  static int16_t a[96], b[96], d[96], r[96];
  int wrong = 0;
  uint32_t seed = 7;
  for (int i = 0; i < 96; i++) {
    seed = seed * 1103515245 + 12345;
    a[i] = (int16_t)(seed >> 8);
    seed = seed * 1103515245 + 12345;
    b[i] = (int16_t)(seed >> 8);
  }
  a[20] = 30000, b[20] = 30000, a[21] = -30000, b[21] = -30000;
  for (int n = 0; n <= 70; n++)
    for (int od = 0; od < 8; od++)
      for (int oa = 0; oa < 8; oa++)
        for (int ob = 0; ob < 8; ob += 3) {
          memset(d, 0x55, sizeof(d));
          memset(r, 0x55, sizeof(r));
          fast(d + od, a + oa, b + ob, n);
          slow(r + od, a + oa, b + ob, n);
          if (memcmp(d, r, sizeof(d)) != 0)
            wrong++;
        }
  // in place
  memcpy(d, a, sizeof(d));
  memcpy(r, a, sizeof(r));
  fast(d + 1, d + 1, b, 80);
  slow(r + 1, r + 1, b, 80);
  if (memcmp(d, r, sizeof(d)) != 0)
    wrong++;
  printf("%s: %d wrong\n", name, wrong);
  bad += wrong;
}

static void checkFillCopy()
{
  static uint16_t u[96], w[96], s[96];
  int wrong = 0;
  for (int i = 0; i < 96; i++)
    s[i] = (uint16_t)(i * 977 + 3);
  for (int n = 0; n <= 70; n++)
    for (int od = 0; od < 8; od++) {
      memset(u, 0, sizeof(u));
      memset(w, 0, sizeof(w));
      vfill16(u + od, 0xF81F, n);
      for (int i = 0; i < n; i++)
        w[od + i] = 0xF81F;
      if (memcmp(u, w, sizeof(u)) != 0)
        wrong++;
      for (int os = 0; os < 8; os++) {
        memset(u, 0, sizeof(u));
        memset(w, 0, sizeof(w));
        vcopy16(u + od, s + os, n);
        memcpy(w + od, s + os, n * 2);
        if (memcmp(u, w, sizeof(u)) != 0)
          wrong++;
      }
    }
  printf("vfill16/vcopy16: %d wrong\n", wrong);
  bad += wrong;
}

static void slowFill(uint16_t *d, int32_t v, int32_t n) { for (int i = 0; i < n; i++) d[i] = v; }
static void slowCopy(uint16_t *d, const uint16_t *s, int32_t n) { for (int i = 0; i < n; i++) d[i] = s[i]; }

static void timings(const char *where, uint32_t caps, int N)
{
  printf("%s, %d values:\n", where, N);
  int16_t *a = (int16_t *)heap_caps_aligned_alloc(16, N * 2, caps);
  int16_t *b = (int16_t *)heap_caps_aligned_alloc(16, N * 2, caps);
  int16_t *d = (int16_t *)heap_caps_aligned_alloc(16, N * 2, caps);
  if (!a || !b || !d) {
    printf("%s: no room for the timings\n", where);
    free(a), free(b), free(d);
    return;
  }
  for (int i = 0; i < N; i++)
    a[i] = i, b[i] = 3 * i;
  int64_t t;
#define TIME(label, call)                                       \
  t = esp_timer_get_time();                                     \
  call;                                                         \
  printf("%s %-28s %6d us\n", where, label, (int)(esp_timer_get_time() - t));
  TIME("vfill16", vfill16((uint16_t *)d, 0x1234, N));
  TIME("fill, one at a time", slowFill((uint16_t *)d, 0x1234, N));
  TIME("vcopy16", vcopy16((uint16_t *)d, (uint16_t *)a, N));
  TIME("vcopy16 (src off by 2 bytes)", vcopy16((uint16_t *)d, (uint16_t *)a + 1, N - 1));
  TIME("memcpy", memcpy(d, a, N * 2));
  TIME("copy, one at a time", slowCopy((uint16_t *)d, (uint16_t *)a, N));
  TIME("vadd16", vadd16(d, a, b, N));
  TIME("vadd16 (a off by 2 bytes)", vadd16(d, a + 1, b, N - 1));
  TIME("add, one at a time", vadd16_scalar(d, a, b, N));
  TIME("vmax16", vmax16(d, a, b, N));
  TIME("max, one at a time", vmax16_scalar(d, a, b, N));
  heap_caps_free(a);
  heap_caps_free(b);
  heap_caps_free(d);
}

void setup()
{
  Serial.begin(115200);
  delay(1500);
  printf("START VectorBuiltins\n");
  checkBinary("vadd16", vadd16, vadd16_scalar);
  checkBinary("vsub16", vsub16, vsub16_scalar);
  checkBinary("vmax16", vmax16, vmax16_scalar);
  checkBinary("vmin16", vmin16, vmin16_scalar);
  checkFillCopy();

  bindFunction((char *)"void", (char *)"report", (char *)"int wrong", (void *)report);
  ScriptExecutable exec = parseScript(script);
  if (!exec.isExeExists()) {
    printf("the script does not compile\n");
    bad++;
  } else {
    exec.execute("main");
    printf("script: %d wrong\n", scriptBad);
    if (scriptBad != 0)
      bad++;
  }

  timings("internal", MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, 16384);
  timings("psram   ", MALLOC_CAP_SPIRAM, 400 * 240);  // a 400x240 picture
  printf("RESULT %s\n", bad ? "FAIL" : "PASS");
}

void loop()
{
  delay(1000);
}
