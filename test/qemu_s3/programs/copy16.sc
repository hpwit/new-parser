external void emit(int v);
uint16_t a[400];
uint16_t b[400];
s_int c[300];
uint32_t seed = 7;

int rnd(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % n;
}

// a row of a sprite onto a picture: both offsets and the bounds vary
void blit(int o, int p, int x0, int x1)
{
   for (int x = x0; x < x1; x++) a[o + x] = b[p + x];
}

int sumA()
{
   int s = 0;
   for (int h = 0; h < 400; h++)
      s = s + a[h] * (h % 37 + 1);
   return s;
}

int main()
{
   for (int h = 0; h < 400; h++)
      b[h] = h * 977 + 3;
   for (int t = 0; t < 400; t++)
   {
      int o = rnd(150);
      int p = rnd(150);
      int x0 = rnd(60);
      int x1 = x0 + rnd(200) - 8;
      blit(o, p, x0, x1);
      if (t % 20 == 19) emit(sumA());
   }
   // x alone, x + E, into a signed array, numbers as bounds
   for (int x = 3; x < 290; x++) c[x] = a[x];
   for (int x = 0; x < 250; x++) a[x + 7] = c[x + 1];
   int s = 0;
   for (int h = 0; h < 300; h++) s = s + c[h] * (h + 1);
   emit(s);
   emit(sumA());
}
