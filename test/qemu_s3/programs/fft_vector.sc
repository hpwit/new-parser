external void emit(int v);
#define N 64

// the (cos, sin) of the stages, times 32767, in bit-reversed order
s_int table[] = {32767, 0, 0, 32767, 23169, 23169, -23169, 23169, 30272, 12539, -12539, 30272, 12539, 30272, -30272, 12539, 32137, 6392, -6392, 32137, 18204, 27244, -27244, 18204, 27244, 18204, -18204, 27244, 6392, 32137, -32137, 6392, 32609, 3211, -3211, 32609, 20787, 25329, -25329, 20787, 28897, 15446, -15446, 28897, 9511, 31356, -31356, 9511, 31356, 9511, -9511, 31356, 15446, 28897, -28897, 15446, 25329, 20787, -20787, 25329, 3211, 32609, -32609, 3211};
s_int rawData[2 * N + 16];
s_int wTwo[2 * N];
s_int wOne[2 * N];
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

// One stage of the FFT on halves 4 or more complex numbers apart: lo and hi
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
      int at = d + (round % 2);
      for (int i = 0; i < N; i++)
      {
         int re = rnd(24000) - 12000;
         int im = rnd(24000) - 12000;
         if (kind == 1)
         {
            re = ((i % 8) < 4) ? 9000 : -9000;
            im = 0;
         }
         if (kind == 2)
         {
            re = (i < N / 2) ? 30000 : -30000;
            im = (i % 2) * 20000 - 10000;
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
