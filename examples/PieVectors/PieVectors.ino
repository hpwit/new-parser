// Three functions written with the ESP32-S3's vector instructions (PIE) in
// a script, 8 numbers at a time: a sum that stops at the ends, a product,
// the largest of an array. Each is next to the same loop in plain script:
// the results are compared and both are timed.
//
// For an ESP32-S3 (the other chips do not have these instructions).
//
// What it printed on an ESP32-S3 (the times change from board to board):
//
//   sum of two arrays of 1024, saturated: 0 differences; PIE 5 us, plain script 111 us
//   an array of 1024 times 77 / 256: 0 differences; PIE 5 us, plain script 39 us
//   the largest of 1024: PIE 31287, plain script 31287; PIE 4 us, plain script 30 us

#include "script_executable.h"
#include "binding.h"

// what the script asks of the sketch: the time
uint32_t scriptMicros()
{
   return micros();
}

char script[] = R"EOF(
#define N 1024

s_int rawA[N + 8];
s_int rawB[N + 8];
s_int rawD[N + 8];
s_int plain[N];

// how many bytes after p the next multiple of 16 is
__ASM__ int toSixteen(s_int *p)
{
"entry a1,32"
"neg a3,a2"
"movi a4,15"
"and a2,a3,a4"
"retw.n"
}

// d[i] = a[i] + b[i], stopping at 32767 and -32768 instead of wrapping
// round; n a multiple of 8
__ASM__ void addSat(s_int *d, s_int *a, s_int *b, int n)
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

// d[i] = a[i] * k / 256 (k from -32768 to 32767); n a multiple of 8
__ASM__ void scale(s_int *d, s_int *a, int k, int n)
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

// the largest of a[0] to a[n - 1]; n a multiple of 8, 16 at least. The 8
// candidates left at the end are written to the stack and compared one by
// one: the stack is not always on a multiple of 16, so the address is
// rounded up first (the 48 bytes asked for by entry leave the room).
__ASM__ int largest(s_int *a, int n)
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

// the same three in plain script
void addPlain(s_int *d, s_int *a, s_int *b, int n)
{
   for (int i = 0; i < n; i++)
   {
      int v = a[i] + b[i];
      if (v > 32767)
      {
         v = 32767;
      }
      if (v < -32768)
      {
         v = -32768;
      }
      d[i] = v;
   }
}

void scalePlain(s_int *d, s_int *a, int k, int n)
{
   for (int i = 0; i < n; i++)
   {
      d[i] = (a[i] * k) >> 8;
   }
}

int largestPlain(s_int *a, int n)
{
   int m = a[0];
   for (int i = 1; i < n; i++)
   {
      if (a[i] > m)
      {
         m = a[i];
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

// how many of the n values of d and e are not the same
int different(s_int *d, s_int *e, int n)
{
   int count = 0;
   for (int i = 0; i < n; i++)
   {
      if (d[i] != e[i])
      {
         count++;
      }
   }
   return count;
}

int main()
{
   int oa = toSixteen(rawA) / 2;
   int ob = toSixteen(rawB) / 2;
   int od = toSixteen(rawD) / 2;
   for (int i = 0; i < N; i++)
   {
      rawA[oa + i] = any(32000) - any(32000);
      rawB[ob + i] = any(32000) - any(32000);
   }

   uint32_t t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      addSat(&rawD[od], &rawA[oa], &rawB[ob], N);
   }
   uint32_t t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      addPlain(plain, &rawA[oa], &rawB[ob], N);
   }
   uint32_t t2 = micros();
   printfln("sum of two arrays of %d, saturated: %d differences; PIE %d us, plain script %d us",
            N, different(&rawD[od], plain, N), (t1 - t0) / 100, (t2 - t1) / 100);

   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      scale(&rawD[od], &rawA[oa], 77, N);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      scalePlain(plain, &rawA[oa], 77, N);
   }
   t2 = micros();
   printfln("an array of %d times 77 / 256: %d differences; PIE %d us, plain script %d us",
            N, different(&rawD[od], plain, N), (t1 - t0) / 100, (t2 - t1) / 100);

   int m1 = 0;
   int m2 = 0;
   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      m1 = largest(&rawA[oa], N);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      m2 = largestPlain(&rawA[oa], N);
   }
   t2 = micros();
   printfln("the largest of %d: PIE %d, plain script %d; PIE %d us, plain script %d us",
            N, m1, m2, (t1 - t0) / 100, (t2 - t1) / 100);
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
