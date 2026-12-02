// 16-bit samples through a 32-tap filter, saturated
external void emit(int v);
s_int x[1056];
s_int y[1024];
s_int taps[32];
int sat(int v)
{
   return v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
}
void fir(int n)
{
   for (int i = 0; i < n; i++)
   {
      int s = 16384;
      for (int k = 0; k < 32; k++)
         s += x[i + k] * taps[k];
      y[i] = sat(s >> 15);
   }
}
void main()
{
   for (int i = 0; i < 1056; i++)
      x[i] = ((i * 7919) & 65535) - 32768;
   for (int k = 0; k < 32; k++)
      taps[k] = (k < 16 ? k : 31 - k) * 250;
   fir(1024);
   int h = 0;
   for (int i = 0; i < 1024; i++)
      h = h * 31 + y[i];
   emit(h);
}
