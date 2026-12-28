external void emit(int v);
#define N 64

// the (cos, sin) of the stages, times 32767, in bit-reversed order
s_int table[] = {32767, 0, 0, 32767, 23169, 23169, -23169, 23169, 30272, 12539, -12539, 30272, 12539, 30272, -30272, 12539, 32137, 6392, -6392, 32137, 18204, 27244, -27244, 18204, 27244, 18204, -18204, 27244, 6392, 32137, -32137, 6392, 32609, 3211, -3211, 32609, 20787, 25329, -25329, 20787, 28897, 15446, -15446, 28897, 9511, 31356, -31356, 9511, 31356, 9511, -9511, 31356, 15446, 28897, -28897, 15446, 25329, 20787, -20787, 25329, 3211, 32609, -32609, 3211};
s_int rawData[2 * N + 8];   // 8 values more: room to start on a multiple of 16
s_int rawW[N + 8];
uint32_t seed = 11;

int rnd(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % n;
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

// data: n complex numbers (re, im: 2 * n values), w: n / 2 (cos, sin) in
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
            re = ((i % 8) < 4) ? 9000 : -9000;
            im = 0;
         }
         if (round == 2)
         {
            re = (i < N / 2) ? 30000 : -30000;
            im = (i % 2) * 20000 - 10000;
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
