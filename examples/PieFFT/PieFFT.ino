// A Fourier transform (FFT) of 256 numbers in a script, with the ESP32-S3's
// vector instructions (PIE): 4 complex numbers at a time, their products by
// the instruction the chip has for it. It is written three ways, compared
// and timed:
//   - with vector functions: vint16 objects, as in a shader; the compiler
//     writes the PIE instructions
//   - the same in assembly, by hand (an __ASM__ function)
//   - in plain script, one number at a time
// The signal is two notes added together: the transform finds them back.
//
// For an ESP32-S3.
//
// What the script printed on an ESP32-S3 (the times change from board to
// board):
//
//   FFT of 256 numbers: 0 values differ between the vector functions and plain script, 0 between assembly and plain script
//   plain script 1033 us, vector functions 60 us, assembly 19 us
//   10 turns: strength 5996
//   37 turns: strength 2998

#include "script_executable.h"
#include "binding.h"

// what the script asks of the sketch: the time, and a sine
uint32_t scriptMicros()
{
   return micros();
}

float scriptSin(float x)
{
   return sinf(x);
}

char script[] = R"EOF(
#define N 256

s_int data[2 * N];           // N complex numbers: re, im, re, im...
s_int byHand[2 * N];
s_int slow[2 * N];
s_int signal[2 * N];
s_int other[2 * N];
s_int w[N];                  // the turns of the stages: N / 2 (cos, sin), times 32767
s_int wTwo[2 * N];           // those of the last two stages, as their 8 numbers read them
s_int wOne[2 * N];

// ------------------------------------------------- 1. vector functions
// A stage takes the numbers two by two, lo and hi, a half apart, and
// leaves lo / 2 + turn * hi and lo / 2 - turn * hi. A vint16 is 4 complex
// numbers here; cmulc(a, b, 16) is their product (a's conjugate times b)
// shifted right by 16, and x * 32767 >> 16 is x / 2 with the same shift.
//
// The halves 4 or more complex numbers apart: lo and hi are 8 numbers of
// each half, (wr, wi) their turn. vloop() runs it over a whole group.
vector void butterfly(vint16 lo, vint16 hi, int wr, int wi)
{
   vint16 t = cmulc(complex(wr, wi), hi, 16);
   vint16 half = lo * 32767 >> 16;
   lo = half + t;
   hi = half - t;
}

// The halves 2 apart: both are in the same 8 numbers (lo lo hi hi).
// swap(v, 4) exchanges them; lanes() says which of the 8 take the sum. turn
// has each group's turn, four times.
vector void butterflyTwo(vint16 v, vint16 turn)
{
   vint16 s = swap(v, 4);
   vint16 first = lanes(-1, -1, -1, -1, 0, 0, 0, 0);
   v = sel(first, (v * 32767 >> 16) + cmulc(turn, s, 16), (s * 32767 >> 16) - cmulc(turn, v, 16));
}

// The halves 1 apart (lo hi lo hi): turn has the turn of each pair, twice.
vector void butterflyOne(vint16 v, vint16 turn)
{
   vint16 s = swap(v, 2);
   vint16 first = lanes(-1, -1, 0, 0, -1, -1, 0, 0);
   v = sel(first, (v * 32767 >> 16) + cmulc(turn, s, 16), (s * 32767 >> 16) - cmulc(turn, v, 16));
}

// d: N complex numbers. Each stage halves the values. The result is in
// bit-reversed order.
void fftVector(s_int *d)
{
   int half = N / 2;
   int groups = 1;
   while (half >= 4)
   {
      int at = 0;
      for (int g = 0; g < groups; g++)
      {
         vloop(2 * half, butterfly, &d[at], &d[at + 2 * half], w[2 * g], w[2 * g + 1]);
         at = at + 4 * half;
      }
      half = half / 2;
      groups = groups * 2;
   }
   vloop(2 * N, butterflyTwo, d, wTwo);
   vloop(2 * N, butterflyOne, d, wOne);
}

// ------------------------------------------------------- 2. assembly
// data: n complex numbers, w: n / 2 (cos, sin) in bit-reversed order; n a
// power of two, 8 at least.
__ASM__ void fftPie(s_int *data, s_int *w, int n)
{
"entry a1,32"
"movi a8,1"
"slli a8,a8,15"
"addi a8,a8,-1"
"s32i a8,a1,0"
"mov a9,a1"
"ee.vldbc.16.ip q6,a9,0"
"ssai 16"
"srli a5,a4,1"
"movi a6,1"
"fft_stage:"
"bltui a5,4,fft_last"
"mov a8,a2"
"mov a9,a3"
"mov a10,a6"
"slli a12,a5,2"
"fft_group:"
"ee.vldbc.32.ip q5,a9,4"
"add a11,a8,a12"
"srli a13,a5,2"
"fft_inner:"
"ee.vld.128.ip q0,a11,0"
"ee.vld.128.ip q2,a8,0"
"ee.cmul.s16 q1,q5,q0,2"
"ee.cmul.s16 q1,q5,q0,3"
"ee.vmul.s16 q2,q2,q6"
"ee.vsubs.s16 q3,q2,q1"
"ee.vadds.s16 q4,q2,q1"
"ee.vst.128.ip q3,a11,16"
"ee.vst.128.ip q4,a8,16"
"addi a13,a13,-1"
"bnez a13,fft_inner"
"add a8,a8,a12"
"addi a10,a10,-1"
"bnez a10,fft_group"
"srli a5,a5,1"
"slli a6,a6,1"
"j fft_stage"
"fft_last:"
"mov a8,a2"
"mov a9,a3"
"srli a10,a4,3"
"fft_two:"
"ee.vld.128.ip q0,a8,16"
"ee.vld.128.ip q1,a8,-16"
"ee.vldbc.32.ip q2,a9,4"
"ee.vldbc.32.ip q3,a9,4"
"ee.vunzip.32 q0,q1"
"ee.vunzip.32 q0,q1"
"ee.vzip.32 q2,q3"
"ee.cmul.s16 q4,q2,q1,2"
"ee.cmul.s16 q4,q2,q1,3"
"ee.vmul.s16 q0,q0,q6"
"ee.vsubs.s16 q1,q0,q4"
"ee.vadds.s16 q0,q0,q4"
"ee.vzip.32 q0,q1"
"ee.vzip.32 q0,q1"
"ee.vst.128.ip q0,a8,16"
"ee.vst.128.ip q1,a8,16"
"addi a10,a10,-1"
"bnez a10,fft_two"
"mov a8,a2"
"mov a9,a3"
"srli a10,a4,3"
"fft_one:"
"ee.vld.128.ip q0,a8,16"
"ee.vld.128.ip q1,a8,-16"
"ee.vld.128.ip q2,a9,16"
"ee.vunzip.32 q0,q1"
"ee.cmul.s16 q4,q2,q1,2"
"ee.cmul.s16 q4,q2,q1,3"
"ee.vmul.s16 q0,q0,q6"
"ee.vsubs.s16 q1,q0,q4"
"ee.vadds.s16 q0,q0,q4"
"ee.vzip.32 q0,q1"
"ee.vst.128.ip q0,a8,16"
"ee.vst.128.ip q1,a8,16"
"addi a10,a10,-1"
"bnez a10,fft_one"
"retw.n"
}

// The (cos, sin) the stages need, times 32767: n / 2 of them, each at the
// place its number has with its bits in the other order (the order the
// stages read them in). Then the same for the last two stages of the vector
// functions, each turn as many times as their 8 numbers read it.
void makeTable(int n)
{
   int half = n / 2;
   for (int k = 0; k < half; k++)
   {
      int place = 0;
      int bits = k;
      int weight = half / 2;
      while (weight > 0)
      {
         if ((bits & 1) == 1)
         {
            place = place + weight;
         }
         bits = bits / 2;
         weight = weight / 2;
      }
      float angle = 6.2831853 * k / n;
      w[2 * place] = (int)(32767 * sin(angle + 1.5707963));
      w[2 * place + 1] = (int)(32767 * sin(angle));
   }
   for (int g = 0; g < n / 4; g++)
   {
      for (int i = 0; i < 4; i++)
      {
         wTwo[8 * g + 2 * i] = w[2 * g];
         wTwo[8 * g + 2 * i + 1] = w[2 * g + 1];
      }
   }
   for (int g = 0; g < n / 2; g++)
   {
      for (int i = 0; i < 2; i++)
      {
         wOne[4 * g + 2 * i] = w[2 * g];
         wOne[4 * g + 2 * i + 1] = w[2 * g + 1];
      }
   }
}

// ---------------------------------------------------- 3. plain script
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

// the same transform one number at a time, with the same arithmetic
void fftPlain(s_int *d, s_int *w, int n)
{
   int groups = 1;
   int n2 = n / 2;
   while (n2 > 0)
   {
      int ia = 0;
      for (int j = 0; j < groups; j++)
      {
         int c = w[2 * j];
         int s = w[2 * j + 1];
         for (int i = 0; i < n2; i++)
         {
            int m = ia + n2;
            int mr = d[2 * m];
            int mi = d[2 * m + 1];
            int tr = ((c * mr) + (s * mi)) >> 16;
            int ti = ((c * mi) - (s * mr)) >> 16;
            int ar = (d[2 * ia] * 32767) >> 16;
            int ai = (d[2 * ia + 1] * 32767) >> 16;
            d[2 * m] = limited(ar - tr);
            d[2 * m + 1] = limited(ai - ti);
            d[2 * ia] = limited(ar + tr);
            d[2 * ia + 1] = limited(ai + ti);
            ia++;
         }
         ia = ia + n2;
      }
      groups = groups * 2;
      n2 = n2 / 2;
   }
}

// where the result for k turns is: k with its bits in the other order
int placeOf(int k, int n)
{
   int place = 0;
   int weight = n / 2;
   while (weight > 0)
   {
      if ((k & 1) == 1)
      {
         place = place + weight;
      }
      k = k / 2;
      weight = weight / 2;
   }
   return place;
}

int root(int v)
{
   int r = 0;
   int bit = 1 << 15;
   while (bit > 0)
   {
      int trial = r + bit;
      if (trial * trial <= v)
      {
         r = trial;
      }
      bit = bit / 2;
   }
   return r;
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
   makeTable(N);
   for (int i = 0; i < N; i++)
   {
      float a = 6.2831853 * i / N;
      signal[2 * i] = (int)(6000 * sin(10 * a) + 3000 * sin(37 * a));
      signal[2 * i + 1] = 0;
   }

   // each transform 20 times, from a copy of the signal
   uint32_t t0 = micros();
   for (int r = 0; r < 20; r++)
   {
      for (int i = 0; i < 2 * N; i++)
      {
         slow[i] = signal[i];
      }
      fftPlain(slow, w, N);
   }
   uint32_t t1 = micros();
   for (int r = 0; r < 20; r++)
   {
      for (int i = 0; i < 2 * N; i++)
      {
         data[i] = signal[i];
      }
      fftVector(data);
   }
   uint32_t t2 = micros();
   for (int r = 0; r < 20; r++)
   {
      for (int i = 0; i < 2 * N; i++)
      {
         byHand[i] = signal[i];
      }
      fftPie(byHand, w, N);
   }
   uint32_t t3 = micros();
   for (int r = 0; r < 20; r++)
   {
      for (int i = 0; i < 2 * N; i++)
      {
         other[i] = signal[i];        // (the time of the copies alone, taken off each)
      }
   }
   uint32_t copies = micros() - t3;

   printfln("FFT of %d numbers: %d values differ between the vector functions and plain script, %d between assembly and plain script",
            N, different(data, slow, 2 * N), different(byHand, slow, 2 * N));
   printfln("plain script %d us, vector functions %d us, assembly %d us",
            (t1 - t0 - copies) / 20, (t2 - t1 - copies) / 20, (t3 - t2 - copies) / 20);

   // the notes found: the strength for k turns, k up to half of N
   for (int k = 0; k < N / 2; k++)
   {
      int p = placeOf(k, N);
      int re = data[2 * p];
      int im = data[2 * p + 1];
      int strength = 2 * root(re * re + im * im);
      if (strength > 200)
      {
         printfln("%d turns: strength %d", k, strength);
      }
   }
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
   bindFunction((char *)"float", (char *)"sin", (char *)"float x", (void *)scriptSin);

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
