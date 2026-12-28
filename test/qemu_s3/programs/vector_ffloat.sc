external void emit(int v);
// Vector functions with numbers that have a point (src/shader.cpp): vffloat
// is 8 of them, 16 bits each, 256 for 1; ffloat is the script's own. Each
// function against the same in C (vector_ffloat.c), which computes with the
// whole numbers the arrays hold.
#define N 64

s_int a[N + 8];
s_int b[N + 8];
s_int n[N + 8];
s_int d[N + 8];
s_int e[N + 8];

vector void gain(vffloat in, vffloat out)
{
   out = in * 0.75 + 1.5;
}

// k is the script's ffloat: read by the 8 numbers as 256 times its value
vector void mix(vffloat x, vffloat y, vffloat out, ffloat k)
{
   ffloat rest = 1 - k;
   out = x * k + y * rest;
}

vector void products(vffloat x, vffloat y, vint16 count, vffloat out, vint16 whole)
{
   vffloat p = x * y;            // two numbers with a point: the product comes back to 256 for 1
   vffloat q = x * count;        // by whole numbers: as it is
   out = p + q - 0.5;
   whole = x + 0.5;              // to whole numbers: rounded down
}

vector void choose(vffloat x, vffloat y, vint16 count, vffloat out)
{
   vffloat big = sel(x > y, x, y);
   vffloat limited = clamp(big, -2.5, 3.25);
   out = sel(count > 1, limited, vmin(x, 0.5) + count);
}

vector void ramp(vffloat out, ffloat step)
{
   out = lanes(0, 0.125, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875) * step + 1;
}

vector ffloat peak(vffloat x)
{
   static vffloat best = -128;
   best = vmax(best, vabs(x));
   return hmax(best);
}

vector ffloat total(vffloat x)
{
   static vffloat sum = 0.5;
   sum = sum + (x >> 4);
   return hsum(sum);
}

vector int wholePeak(vffloat x)
{
   static vffloat best = -100.5;
   best = vmax(best, x);
   return hmax(best);
}

uint32_t seed = 5;

int any(int limit)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % limit;
}

int sumOf(s_int *p, int count)
{
   int s = 0;
   for (int i = 0; i < count; i++)
   {
      s = s + p[i] * (i % 31 + 1);
   }
   return s;
}

void prepare()
{
   for (int i = 0; i < N + 8; i++)
   {
      a[i] = any(4001) - 2000;
      b[i] = any(4001) - 2000;
      n[i] = any(7) - 3;
      d[i] = 1234;
      e[i] = -4321;
   }
}

// an ffloat as 256 times its value: its whole part, then its 256ths
void emitPoint(ffloat v)
{
   int whole = v;
   ffloat part = v - whole;
   ffloat scaled = part * 256;
   int parts = scaled;
   emit(whole * 256 + parts);
}

void main()
{
   prepare();
   gain(a, d);
   emit(sumOf(d, N + 8));
   vloop(N, gain, a, d);
   emit(sumOf(d, N + 8));
   vloop(61, gain, &a[3], &d[1]);
   emit(sumOf(d, N + 8));

   prepare();
   vloop(N, mix, a, b, d, 0.25);
   emit(sumOf(d, N + 8));
   ffloat g = 0.5;
   vloop(N, mix, a, b, e, g);
   emit(sumOf(e, N + 8));
   mix(&a[8], &b[8], d, g * 1.5);
   emit(sumOf(d, N + 8));

   prepare();
   vloop(N, products, a, b, n, d, e);
   emit(sumOf(d, N + 8));
   emit(sumOf(e, N + 8));

   prepare();
   vloop(N, choose, a, b, n, d);
   emit(sumOf(d, N + 8));

   prepare();
   vloop(N, ramp, d, 1.5);
   emit(sumOf(d, N + 8));

   prepare();
   emitPoint(vloop(N, peak, a));
   emitPoint(vloop(21, peak, &b[2]));
   emitPoint(vloop(N, total, a));
   emit(vloop(N, wholePeak, a));
   emit(vloop(N, wholePeak, n));
}
