// A pointer parameter after the sixth argument was read with the load of
// what it points to: an `s_int *` or a `uint8_t *` lost its upper bytes,
// and the function crashed.
external void emit(int v);

s_int b[16];
uint8_t c[8];
int g[4];
float f[4];
ffloat h[4];
char text[8];

int all(int a1, int a2, int a3, int a4, int a5, int a6, s_int *p, uint8_t *q, int *r, float *s, ffloat *t, char *u, s_int last)
{
   p[0] = p[0] + 1;
   float w = s[1] * 10.0;
   ffloat y = t[1] * 100;
   int z = y;
   return a1 + a6 + p[1] * 10 + q[2] * 100 + r[1] * 1000 + (int)(w) * 10000 + z * 100000 + u[1] + last;
}

int through(int a1, int a2, int a3, int a4, int a5, int a6, s_int *p, uint8_t *q)
{
   return all(a6, a5, a4, a3, a2, a1, p, &q[1], g, f, h, text, -3) + p[0];
}

int main()
{
   for (int i = 0; i < 16; i++)
   {
      b[i] = i;
   }
   for (int i = 0; i < 8; i++)
   {
      c[i] = i;
      text[i] = 48 + i;
   }
   g[1] = 5;
   f[1] = 0.5;
   h[1] = 0.25;
   emit(all(1, 2, 3, 4, 5, 6, b, c, g, f, h, text, 9));
   emit(all(1, 2, 3, 4, 5, 6, &b[2], &c[1], &g[0], f, h, &text[2], -9));
   emit(through(1, 2, 3, 4, 5, 6, &b[4], c));
   emit(b[0] * 100 + b[2] * 10 + b[4]);
   return 0;
}
