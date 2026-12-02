// fixed-point FFT of 256 points: 16-bit arrays, 32-bit products, strides
external void emit(int v);
s_int re[256];
s_int im[256];
s_int cosT[128];
s_int sinT[128];
void tables()
{
   // the rotation by 2*pi/256, in Q30 steps of Q14 values
   int c = 16384;
   int s = 0;
   for (int i = 0; i < 128; i++)
   {
      cosT[i] = c;
      sinT[i] = s;
      int nc = (c * 16379 - s * 402 + 8192) >> 14;
      s = (s * 16379 + c * 402 + 8192) >> 14;
      c = nc;
   }
}
void fft()
{
   int j = 0;
   for (int i = 0; i < 255; i++)
   {
      if (i < j)
      {
         int t = re[i];
         re[i] = re[j];
         re[j] = t;
         t = im[i];
         im[i] = im[j];
         im[j] = t;
      }
      int m = 128;
      while (m <= j)
      {
         j -= m;
         m = m >> 1;
      }
      j += m;
   }
   int half = 1;
   int step = 128;
   while (half < 256)
   {
      for (int k = 0; k < half; k++)
      {
         int c = cosT[k * step];
         int s = sinT[k * step];
         for (int i = k; i < 256; i += half + half)
         {
            int p = i + half;
            int tr = (re[p] * c + im[p] * s) >> 15;
            int ti = (im[p] * c - re[p] * s) >> 15;
            int ar = re[i] >> 1;
            int ai = im[i] >> 1;
            re[p] = ar - tr;
            im[p] = ai - ti;
            re[i] = ar + tr;
            im[i] = ai + ti;
         }
      }
      half = half + half;
      step = step >> 1;
   }
}
void main()
{
   tables();
   for (int k = 0; k < 4; k++)
   {
      for (int i = 0; i < 256; i++)
      {
         re[i] = ((i * (k + 3) * 37) & 1023) * 20 - 10000;
         im[i] = 0;
      }
      fft();
      int h = 0;
      for (int i = 0; i < 256; i++)
         h = h * 31 + re[i] * 3 + im[i];
      emit(h);
   }
}
