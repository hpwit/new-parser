// Three computations on arrays of 1024 numbers with the ESP32-S3's vector
// instructions (PIE), 8 numbers at a time, in a script: a sum that stops at
// the ends, a product, the largest of an array. Each is written three ways,
// compared and timed:
//   - a vector function: vint16 objects, as in a shader; the compiler
//     writes the PIE instructions
//   - the same in assembly, by hand (an __ASM__ function)
//   - a plain loop, one number at a time
//
// A vector function works on 8 numbers, what a vector register holds: each
// of its vint16 parameters is 8 numbers of an s_int array, and giving one a
// value writes them. It is called as it is declared, addSat(a, b, d), for 8
// numbers; vloop(1024, addSat, a, b, d) runs it over 1024, the loop inside
// the vector code.
//
// For an ESP32-S3 (the other chips do not have these instructions).
//
// What the script printed on an ESP32-S3 (the times change from board to
// board):
//
//   sum of two arrays of 1024, saturated: 0 differences
//      plain script 100 us, vector function 5 us, assembly 6 us
//      8 numbers a call, in a loop of the script: 0 differences, 80 us
//   an array of 1024 times 77 / 256: 0 differences
//      plain script 39 us, vector function 5 us, assembly 5 us
//   the largest of 1024: plain script 31287, vector function 31287, assembly 31287
//      plain script 30 us, vector function 5 us, assembly 4 us
//   1001 numbers from the middle of the arrays: 0 differences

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
s_int d[N];
s_int plain[N];

// ------------------------------------------------- 1. vector functions
// 8 numbers of sum = 8 of x + 8 of y, stopping at 32767 and -32768 instead
// of wrapping round
vector void addSat(vint16 x, vint16 y, vint16 sum)
{
   sum = x + y;
}

// out = x * k / 256: the product keeps its 32 bits before the shift
vector void scale(vint16 x, vint16 out, int k)
{
   out = x * k >> 8;
}

// the largest of x: a static vint16 keeps its value from 8 numbers to the
// next; hmax() gives the largest of its 8 at the end
vector int largest(vint16 x)
{
   static vint16 best = -32768;
   best = vmax(best, x);
   return hmax(best);
}

// ------------------------------------------------------- 2. assembly
// A PIE register (q0 to q7) holds 8 numbers of 16 bits.
// "ee.vld.128.ip q0,a3,16" reads 8 of them at the address in a3 and moves
// a3 on by 16 bytes. The address must be a multiple of 16: a script's
// arrays start on one. n is a multiple of 8.
__ASM__ void addSatAsm(s_int *sum, s_int *x, s_int *y, int n)
{
"entry a1,32"
"srli a5,a5,3"
"addsat_loop:"
"ee.vld.128.ip q0,a3,16"
"ee.vld.128.ip q1,a4,16"
"ee.vadds.s16 q2,q0,q1"
"ee.vst.128.ip q2,a2,16"
"addi a5,a5,-1"
"bnez a5,addsat_loop"
"retw.n"
}

__ASM__ void scaleAsm(s_int *out, s_int *x, int k, int n)
{
"entry a1,32"
"s32i a4,a1,0"
"mov a6,a1"
"ee.vldbc.16.ip q1,a6,0"
"ssai 8"
"srli a5,a5,3"
"scale_loop:"
"ee.vld.128.ip q0,a3,16"
"ee.vmul.s16 q2,q0,q1"
"ee.vst.128.ip q2,a2,16"
"addi a5,a5,-1"
"bnez a5,scale_loop"
"retw.n"
}

// The 8 candidates left at the end are written to the stack and compared
// one by one: the stack is not always on a multiple of 16, so the address
// is rounded up first (the 48 bytes asked for by entry leave the room).
__ASM__ int largestAsm(s_int *x, int n)
{
"entry a1,48"
"srli a3,a3,3"
"ee.vld.128.ip q0,a2,16"
"addi a3,a3,-1"
"largest_loop:"
"ee.vld.128.ip q1,a2,16"
"ee.vmax.s16 q0,q0,q1"
"addi a3,a3,-1"
"bnez a3,largest_loop"
"addi a5,a1,15"
"movi a6,-16"
"and a5,a5,a6"
"ee.vst.128.ip q0,a5,0"
"l16si a2,a5,0"
"movi a4,7"
"largest_pick:"
"addi a5,a5,2"
"l16si a6,a5,0"
"max a2,a2,a6"
"addi a4,a4,-1"
"bnez a4,largest_pick"
"retw.n"
}

// ---------------------------------------------------- 3. plain script
void addPlain(s_int *sum, s_int *x, s_int *y, int n)
{
   for (int i = 0; i < n; i++)
   {
      int v = x[i] + y[i];
      if (v > 32767)
      {
         v = 32767;
      }
      if (v < -32768)
      {
         v = -32768;
      }
      sum[i] = v;
   }
}

void scalePlain(s_int *out, s_int *x, int k, int n)
{
   for (int i = 0; i < n; i++)
   {
      out[i] = (x[i] * k) >> 8;
   }
}

int largestPlain(s_int *x, int n)
{
   int m = x[0];
   for (int i = 1; i < n; i++)
   {
      if (x[i] > m)
      {
         m = x[i];
      }
   }
   return m;
}

uint32_t seed = 3;

int any(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % n;
}

// how many of the n values of p and q are not the same
int different(s_int *p, s_int *q, int n)
{
   int count = 0;
   for (int i = 0; i < n; i++)
   {
      if (p[i] != q[i])
      {
         count++;
      }
   }
   return count;
}

int main()
{
   for (int i = 0; i < N; i++)
   {
      a[i] = any(32000) - any(32000);
      b[i] = any(32000) - any(32000);
   }

   // the sum
   uint32_t t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      addPlain(plain, a, b, N);
   }
   uint32_t t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, addSat, a, b, d);
   }
   uint32_t t2 = micros();
   int wrong = different(d, plain, N);
   for (int r = 0; r < 100; r++)
   {
      addSatAsm(d, a, b, N);
   }
   uint32_t t3 = micros();
   wrong = wrong + different(d, plain, N);
   printfln("sum of two arrays of %d, saturated: %d differences", N, wrong);
   printfln("   plain script %d us, vector function %d us, assembly %d us", (t1 - t0) / 100, (t2 - t1) / 100, (t3 - t2) / 100);

   // the same with the function called as it is declared, 8 numbers a
   // call, in a loop of the script
   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      for (int i = 0; i < N; i = i + 8)
      {
         addSat(&a[i], &b[i], &d[i]);
      }
   }
   t1 = micros();
   printfln("   8 numbers a call, in a loop of the script: %d differences, %d us", different(d, plain, N), (t1 - t0) / 100);

   // the product
   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      scalePlain(plain, a, 77, N);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, scale, a, d, 77);
   }
   t2 = micros();
   wrong = different(d, plain, N);
   for (int r = 0; r < 100; r++)
   {
      scaleAsm(d, a, 77, N);
   }
   t3 = micros();
   wrong = wrong + different(d, plain, N);
   printfln("an array of %d times 77 / 256: %d differences", N, wrong);
   printfln("   plain script %d us, vector function %d us, assembly %d us", (t1 - t0) / 100, (t2 - t1) / 100, (t3 - t2) / 100);

   // the largest
   int m1 = 0;
   int m2 = 0;
   int m3 = 0;
   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      m1 = largestPlain(a, N);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      m2 = vloop(N, largest, a);
   }
   t2 = micros();
   for (int r = 0; r < 100; r++)
   {
      m3 = largestAsm(a, N);
   }
   t3 = micros();
   printfln("the largest of %d: plain script %d, vector function %d, assembly %d", N, m1, m2, m3);
   printfln("   plain script %d us, vector function %d us, assembly %d us", (t1 - t0) / 100, (t2 - t1) / 100, (t3 - t2) / 100);

   // a count that is not a multiple of 8, in the middle of an array: the
   // vector function still gives the right numbers (through a copy, slower)
   addPlain(plain, &a[3], &b[5], 1001);
   vloop(1001, addSat, &a[3], &b[5], d);
   printfln("1001 numbers from the middle of the arrays: %d differences", different(d, plain, 1001));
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
