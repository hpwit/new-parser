// x ^ n with n computed by the script compiled to nothing: the result was
// x. Ints, floats and ffloats, negative powers, a power inside calls,
// indexes and other operations, registers in use around it.
external void emit(int v);

int g[8];
float fg = 1.5;
ffloat hg = 1.5;

int powOf(int x, int n)
{
   return x ^ n;
}

int add(int a, int b, int c)
{
   return a * 100 + b * 10 + c;
}

float fpow(float x, int n)
{
   float r = x ^ n;
   return r;
}

ffloat hpow(ffloat x, int n)
{
   return x ^ n;
}

int main()
{
   for (int n = -2; n < 12; n++)
   {
      emit(3 ^ n);
      emit(powOf(0 - 2, n));
      emit(powOf(1, n) + powOf(0 - 1, n) * 2);
   }
   for (int i = 0; i < 8; i++)
   {
      g[i] = 2 ^ i;
   }
   int sum = 0;
   for (int i = 0; i < 8; i++)
   {
      sum = sum + (g[i] ^ (i & 3));
      emit(sum);
   }
   int a = 2;
   int b = 3;
   emit(add(a ^ b, b ^ a, a ^ (b - 1)));
   emit(1000 - (a + (b * (a ^ (b ^ a)))) + (b ^ b));
   emit(g[b ^ (a - 1)]);
   emit(powOf(a ^ b, a) - (powOf(b, a) ^ a));
   for (int n = -3; n < 6; n++)
   {
      float f = fpow(fg, n) * 1000.0;
      emit((int)(f));
      float m = 2.0 + fg ^ n;
      emit((int)(m * 1000.0));
      float w = b ^ n;
      emit((int)(w * 1000.0));
      ffloat h = hpow(hg, n) * 1000;
      int k = h;
      emit((k + 2) / 5);
      ffloat e = hg ^ n + 1;
      k = e * 1000;
      emit((k + 2) / 5);
   }
   float c = 3.0;
   emit((int)(c ^ 2.0));
   emit((int)(c ^ (3)));
   uint8_t small = 5;
   emit(small ^ a);
   return 0;
}
