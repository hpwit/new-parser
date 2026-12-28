#!/usr/bin/env python3
"""Writes programs/fft_pie.sc and programs/fft_pie.c: a 64-point FFT of 16-bit
complex numbers written as an __ASM__ function with the S3's PIE
instructions (ee.cmul.s16, ee.vzip.32, ee.vunzip.32...), and the same
computed in C one number at a time with the instructions' arithmetic. The
table of cosines and sines (in the bit-reversed order the stages read it
in) is written into both, so that neither needs sin().

Also programs/fft_vector.sc and .c: the same FFT written with vector
functions (vint16 objects: cmulc(), complex(), swap(), lanes()), on data
that starts on a multiple of 16 bytes and on data that does not. It must
give the same numbers as the C.

  ./make_fft.py          then ./run.py fft
"""
import math, os

HERE = os.path.dirname(os.path.abspath(__file__))
N = 64

def bitrev_pairs(w):
    """the complex numbers of w put in bit-reversed order"""
    n = len(w) // 2
    bits = n.bit_length() - 1
    out = list(w)
    for i in range(n):
        j = int(format(i, "0%db" % bits)[::-1], 2) if bits else 0
        out[2 * j], out[2 * j + 1] = w[2 * i], w[2 * i + 1]
    return out

w = []
for k in range(N // 2):
    w += [int(32767 * math.cos(2 * math.pi * k / N)), int(32767 * math.sin(2 * math.pi * k / N))]
w = bitrev_pairs(w)
table = ", ".join(str(v) for v in w)

FFT_ASM = '''// data: n complex numbers (re, im: 2 * n values), w: n / 2 (cos, sin) in
// bit-reversed order; both on addresses that are multiples of 16; n a power
// of two, 8 at least. Each stage halves the values. The result is in
// bit-reversed order.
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
'''

SC = '''external void emit(int v);
#define N %(n)d

// the (cos, sin) of the stages, times 32767, in bit-reversed order
s_int table[] = {%(table)s};
s_int rawData[2 * N + 8];   // 8 values more: room to start on a multiple of 16
s_int rawW[N + 8];
uint32_t seed = 11;

int rnd(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) %% n;
}

// how many bytes after p the next multiple of 16 is
__ASM__ int toSixteen(s_int *p)
{
"entry a1,32"
"neg a3,a2"
"movi a4,15"
"and a2,a3,a4"
"retw.n"
}

%(asm)s
int main()
{
   int d = toSixteen(rawData) / 2;
   int t = toSixteen(rawW) / 2;
   for (int i = 0; i < N; i++)
   {
      rawW[t + i] = table[i];
   }
   // three sets of numbers: any ones, a tone, a large step
   for (int round = 0; round < 3; round++)
   {
      for (int i = 0; i < N; i++)
      {
         int re = rnd(24000) - 12000;
         int im = rnd(24000) - 12000;
         if (round == 1)
         {
            re = ((i %% 8) < 4) ? 9000 : -9000;
            im = 0;
         }
         if (round == 2)
         {
            re = (i < N / 2) ? 30000 : -30000;
            im = (i %% 2) * 20000 - 10000;
         }
         rawData[d + 2 * i] = re;
         rawData[d + 2 * i + 1] = im;
      }
      fftPie(&rawData[d], &rawW[t], N);
      for (int i = 0; i < 2 * N; i++)
      {
         emit(rawData[d + i]);
      }
   }
   return 0;
}
'''

C = '''#include <stdio.h>
#include <stdint.h>
// fft_pie.sc's FFT one number at a time, with the arithmetic of its PIE
// instructions: ee.vmul.s16 and ee.cmul.s16 keep the low 16 bits of the
// product shifted right by 16, ee.vadds.s16 and ee.vsubs.s16 stop at the
// ends (QEMU's at -32767: QEMU_SAT).
#define N %(n)d
void emit(int v){printf("EMIT %%d\\n",v);}
int16_t table[] = {%(table)s};
int16_t data[2 * N];
uint32_t seed = 11;
int rnd(int n){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%%n;}
#ifdef QEMU_SAT
#define LOW -32767
#else
#define LOW -32768
#endif
static int16_t sat(int v){return v > 32767 ? 32767 : v < LOW ? LOW : v;}
static int16_t half(int16_t a){return (int16_t)(((int32_t)a * 32767) >> 16);}
static void fft(int16_t *d, const int16_t *w, int n)
{
   int ie = 1;
   for (int n2 = n / 2; n2 > 0; n2 >>= 1)
   {
      int ia = 0;
      for (int j = 0; j < ie; j++)
      {
         int32_t c = w[2 * j], s = w[2 * j + 1];
         for (int i = 0; i < n2; i++)
         {
            int m = ia + n2;
            int32_t mr = d[2 * m], mi = d[2 * m + 1];
            int16_t tr = (int16_t)((c * mr + s * mi) >> 16);
            int16_t ti = (int16_t)((c * mi - s * mr) >> 16);
            int16_t ar = half(d[2 * ia]), ai = half(d[2 * ia + 1]);
            d[2 * m] = sat(ar - tr);
            d[2 * m + 1] = sat(ai - ti);
            d[2 * ia] = sat(ar + tr);
            d[2 * ia + 1] = sat(ai + ti);
            ia++;
         }
         ia += n2;
      }
      ie <<= 1;
   }
}
int main(){
 for(int round=0;round<3;round++){
  for(int i=0;i<N;i++){
   int re=rnd(24000)-12000; int im=rnd(24000)-12000;
   if(round==1){re=((i%%8)<4)?9000:-9000; im=0;}
   if(round==2){re=(i<N/2)?30000:-30000; im=(i%%2)*20000-10000;}
   data[2*i]=re; data[2*i+1]=im;}
  fft(data,table,N);
  for(int i=0;i<2*N;i++) emit(data[i]);
 }
 printf("DONE\\n"); return 0;}
'''

FFT_VECTOR = '''// One stage of the FFT on halves 4 or more complex numbers apart: lo and hi
// are the two halves of a group, (wr, wi) the group's turn.
vector void butterfly(vint16 lo, vint16 hi, int wr, int wi)
{
   vint16 t = cmulc(complex(wr, wi), hi, 16);
   vint16 half = lo * 32767 >> 16;
   lo = half + t;
   hi = half - t;
}

// The halves 2 apart: both are in the same 8 numbers (lo lo hi hi); w has
// each group's turn, four times.
vector void butterflyTwo(vint16 v, vint16 w)
{
   vint16 s = swap(v, 4);
   vint16 first = lanes(-1, -1, -1, -1, 0, 0, 0, 0);
   v = sel(first, (v * 32767 >> 16) + cmulc(w, s, 16), (s * 32767 >> 16) - cmulc(w, v, 16));
}

// The halves 1 apart (lo hi lo hi): w has the turn of each pair, twice.
vector void butterflyOne(vint16 v, vint16 w)
{
   vint16 s = swap(v, 2);
   vint16 first = lanes(-1, -1, 0, 0, -1, -1, 0, 0);
   v = sel(first, (v * 32767 >> 16) + cmulc(w, s, 16), (s * 32767 >> 16) - cmulc(w, v, 16));
}

// data: N complex numbers (re, im). The result is in bit-reversed order.
void fftVector(s_int *data)
{
   int half = N / 2;
   int groups = 1;
   while (half >= 4)
   {
      int at = 0;
      for (int g = 0; g < groups; g++)
      {
         vloop(2 * half, butterfly, &data[at], &data[at + 2 * half], table[2 * g], table[2 * g + 1]);
         at = at + 4 * half;
      }
      half = half / 2;
      groups = groups * 2;
   }
   vloop(2 * N, butterflyTwo, data, wTwo);
   vloop(2 * N, butterflyOne, data, wOne);
}
'''

SC_VECTOR = '''external void emit(int v);
#define N %(n)d

// the (cos, sin) of the stages, times 32767, in bit-reversed order
s_int table[] = {%(table)s};
s_int rawData[2 * N + 16];
s_int wTwo[2 * N];
s_int wOne[2 * N];
uint32_t seed = 11;

int rnd(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) %% n;
}

// how many bytes after p the next multiple of 16 is
__ASM__ int toSixteen(s_int *p)
{
"entry a1,32"
"neg a3,a2"
"movi a4,15"
"and a2,a3,a4"
"retw.n"
}

%(vec)s
int main()
{
   int d = toSixteen(rawData) / 2;
   // the turns of the last two stages, as their 8 numbers read them
   for (int g = 0; g < N / 4; g++)
   {
      for (int i = 0; i < 4; i++)
      {
         wTwo[8 * g + 2 * i] = table[2 * g];
         wTwo[8 * g + 2 * i + 1] = table[2 * g + 1];
      }
   }
   for (int g = 0; g < N / 2; g++)
   {
      for (int i = 0; i < 2; i++)
      {
         wOne[4 * g + 2 * i] = table[2 * g];
         wOne[4 * g + 2 * i + 1] = table[2 * g + 1];
      }
   }
   // three sets of numbers: any ones, a tone, a large step; each on a
   // multiple of 16 bytes, then one number further
   for (int round = 0; round < 6; round++)
   {
      int kind = round / 2;
      int at = d + (round %% 2);
      for (int i = 0; i < N; i++)
      {
         int re = rnd(24000) - 12000;
         int im = rnd(24000) - 12000;
         if (kind == 1)
         {
            re = ((i %% 8) < 4) ? 9000 : -9000;
            im = 0;
         }
         if (kind == 2)
         {
            re = (i < N / 2) ? 30000 : -30000;
            im = (i %% 2) * 20000 - 10000;
         }
         rawData[at + 2 * i] = re;
         rawData[at + 2 * i + 1] = im;
      }
      fftVector(&rawData[at]);
      for (int i = 0; i < 2 * N; i++)
      {
         emit(rawData[at + i]);
      }
   }
   return 0;
}
'''

C_VECTOR = C.replace("fft_pie.sc's FFT", "fft_vector.sc's FFT").replace('''for(int round=0;round<3;round++){''', '''for(int turn=0;turn<6;turn++){ int round=turn/2;''')
assert C_VECTOR != C
open(os.path.join(HERE, "programs", "fft_vector.sc"), "w").write(SC_VECTOR % dict(n=N, table=table, vec=FFT_VECTOR))
open(os.path.join(HERE, "programs", "fft_vector.c"), "w").write(C_VECTOR % dict(n=N, table=table))
open(os.path.join(HERE, "programs", "fft_pie.sc"), "w").write(SC % dict(n=N, table=table, asm=FFT_ASM))
open(os.path.join(HERE, "programs", "fft_pie.c"), "w").write(C % dict(n=N, table=table))
print("programs/fft_pie.sc, fft_vector.sc and their .c written (%d points)" % N)
