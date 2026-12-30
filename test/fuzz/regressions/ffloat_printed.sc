// An ffloat given to printfln() printed 0, and one cast in the call,
// (float)(x) or (int)(x), its bits: it goes as a float now, and a cast ends
// the ffloat computation around it.
int k = 3;
ffloat y = 2.5;
ffloat t[4];
struct P { int a; ffloat v; };
P s;
ffloat half(ffloat v) { return v / 2; }
int twice(int v) { int q = v; for (int i=0;i<3;i++) q = q + 0; return q * 2; }
int main()
{
   ffloat x = 1.25;
   t[1] = 7.75; t[2] = -0.5;
   s.a = 4; s.v = 6.25;
   printfln("%f %f %d", t[1], t[k - 1], k);
   printfln("%d %f %d", s.a, s.v, twice(k));
   printfln("%f %f", half(x), half(y));
   printfln("%d %f %d", twice(4), half(half(y)), k);
   printfln("%d %d", (int)(x), (int)(y) + 1);
   printfln("%d %f", (int)(x) / 2 * 2, (float)(x) * 0.5);
   printfln("%f %d", x * y - 1, twice(twice(1)));
   int z = (int)(y) / 2 * 2;
   printfln("%d %d", z, x > 1.0);
   ffloat w = (float)(k) * 0.5 + x;
   printfln("%f", w);
   int j = 5 + twice(3) * (k + (int)(half(y) * 4));
   printfln("%d", j);
   float f = 7.5;
   printfln("%f %f", f, x);
   printfln("%d %f %f %d", k, x + y, -x, k + 1);
   printfln("%d %d %d %d %d %f %f", 1, 2, 3, 4, 5, x, y);
   return 0;
}
