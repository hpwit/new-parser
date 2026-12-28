// How much faster the ESP32-S3's vector instructions (PIE) are: seven
// computations on arrays of 1024 numbers, each written twice in a script:
//   - a plain loop, one number at a time
//   - a vector function, 8 numbers at a time (the compiler writes the PIE
//     instructions), run over the array by vloop()
// Both give the same numbers; the script checks it, times each 100 times
// and prints the table.
//
// For an ESP32-S3 (the other chips do not have these instructions).
//
// What the script printed on an ESP32-S3 (the times change from board to
// board; the last column counts the results that differ):
//
//   1024 numbers                plain    PIE    faster     different
//   sum, saturated           158 us    5 us    26.3 times   0
//   times 77 / 256            68 us    5 us    12.9 times   0
//   brighter, 0 to 255       185 us    5 us    31.7 times   0
//   blend of two arrays      207 us    8 us    24.6 times   0
//   distance of two arrays   297 us    7 us    40.8 times   0
//   the largest               34 us    5 us     6.0 times   0
//   how many above 10000      29 us    7 us     4.1 times   0

#include "script_executable.h"
#include "binding.h"

// what the script asks of the sketch: the time
uint32_t scriptMicros()
{
   return micros();
}

char script[] = R"EOF(
#define N 1024

s_int a[N];
s_int b[N];
s_int fast[N];
s_int slow[N];

// -------------------------------------------- with the vector instructions
// a + b, stopping at 32767 and -32768
vector void addV(vint16 x, vint16 y, vint16 out)
{
   out = x + y;
}

// a * k / 256
vector void scaleV(vint16 x, vint16 out, int k)
{
   out = x * k >> 8;
}

// a made brighter by `more`, kept between 0 and 255
vector void brightV(vint16 x, vint16 out, int more)
{
   out = clamp(x + more, 0, 255);
}

// from b (k = 0) to a (k = 256)
vector void blendV(vint16 x, vint16 y, vint16 out, int k)
{
   out = (x * k >> 8) + (y * (256 - k) >> 8);
}

// how far a and b are from each other
vector void apartV(vint16 x, vint16 y, vint16 out)
{
   out = vabs(x - y);
}

// the largest
vector int largestV(vint16 x)
{
   static vint16 best = -32768;
   best = vmax(best, x);
   return hmax(best);
}

// how many are above `level` (a comparison is -1 where it is true)
vector int aboveV(vint16 x, int level)
{
   static vint16 count = 0;
   count = count - (x > level);
   return hsum(count);
}

// ------------------------------------------------------ in plain script
int limited(int v)
{
   if (v > 32767)
   {
      return 32767;
   }
   if (v < -32768)
   {
      return -32768;
   }
   return v;
}

void addP(s_int *x, s_int *y, s_int *out)
{
   for (int i = 0; i < N; i++)
   {
      out[i] = limited(x[i] + y[i]);
   }
}

void scaleP(s_int *x, s_int *out, int k)
{
   for (int i = 0; i < N; i++)
   {
      out[i] = (x[i] * k) >> 8;
   }
}

void brightP(s_int *x, s_int *out, int more)
{
   for (int i = 0; i < N; i++)
   {
      int v = limited(x[i] + more);
      if (v < 0)
      {
         v = 0;
      }
      if (v > 255)
      {
         v = 255;
      }
      out[i] = v;
   }
}

void blendP(s_int *x, s_int *y, s_int *out, int k)
{
   for (int i = 0; i < N; i++)
   {
      out[i] = limited(((x[i] * k) >> 8) + ((y[i] * (256 - k)) >> 8));
   }
}

void apartP(s_int *x, s_int *y, s_int *out)
{
   for (int i = 0; i < N; i++)
   {
      int v = limited(x[i] - y[i]);
      if (v < 0)
      {
         v = limited(0 - v);
      }
      out[i] = v;
   }
}

int largestP(s_int *x)
{
   int m = x[0];
   for (int i = 1; i < N; i++)
   {
      if (x[i] > m)
      {
         m = x[i];
      }
   }
   return m;
}

int aboveP(s_int *x, int level)
{
   int count = 0;
   for (int i = 0; i < N; i++)
   {
      if (x[i] > level)
      {
         count++;
      }
   }
   return count;
}

// --------------------------------------------------------------- the table
uint32_t seed = 3;

int any(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % n;
}

// how many of the N values of fast and slow are not the same
int different()
{
   int count = 0;
   for (int i = 0; i < N; i++)
   {
      if (fast[i] != slow[i])
      {
         count++;
      }
   }
   return count;
}

void line(char *what, uint32_t plain, uint32_t pie, int wrong)
{
   int tenths = (plain * 10) / pie;
   printfln("%s %4d us %4d us   %3d.%d times   %d", what, plain / 100, pie / 100, tenths / 10, tenths % 10, wrong);
}

int main()
{
   for (int i = 0; i < N; i++)
   {
      a[i] = any(32000) - any(32000);
      b[i] = any(32000) - any(32000);
   }
   printfln("%d numbers                plain    PIE    faster     different", N);

   uint32_t t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      addP(a, b, slow);
   }
   uint32_t t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, addV, a, b, fast);
   }
   uint32_t t2 = micros();
   line("sum, saturated         ", t1 - t0, t2 - t1, different());

   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      scaleP(a, slow, 77);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, scaleV, a, fast, 77);
   }
   t2 = micros();
   line("times 77 / 256         ", t1 - t0, t2 - t1, different());

   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      brightP(a, slow, 40);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, brightV, a, fast, 40);
   }
   t2 = micros();
   line("brighter, 0 to 255     ", t1 - t0, t2 - t1, different());

   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      blendP(a, b, slow, 96);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, blendV, a, b, fast, 96);
   }
   t2 = micros();
   line("blend of two arrays    ", t1 - t0, t2 - t1, different());

   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      apartP(a, b, slow);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, apartV, a, b, fast);
   }
   t2 = micros();
   line("distance of two arrays ", t1 - t0, t2 - t1, different());

   int m1 = 0;
   int m2 = 0;
   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      m1 = largestP(a);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      m2 = vloop(N, largestV, a);
   }
   t2 = micros();
   line("the largest            ", t1 - t0, t2 - t1, m1 - m2);

   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      m1 = aboveP(a, 10000);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      m2 = vloop(N, aboveV, a, 10000);
   }
   t2 = micros();
   line("how many above 10000   ", t1 - t0, t2 - t1, m1 - m2);
   return 0;
}
)EOF";

void setup()
{
   Serial.begin(115200);
#if !CONFIG_IDF_TARGET_ESP32S3
   Serial.println("This example is for an ESP32-S3: its script uses that chip's vector instructions (PIE).");
   return;
#endif

   bindFunction((char *)"uint32_t", (char *)"micros", NULL, (void *)scriptMicros);

   static ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
   else
   {
      showCompileError();
   }
}

void loop()
{
}
