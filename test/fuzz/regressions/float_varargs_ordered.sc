// A float among the values of printfln() ended the ordering of its
// arguments: the routine of an ffloat division, or of a power, computed for
// one of them wrote over the next, already in its register. Calls and powers
// mixed in the arguments of functions and methods.
external void emit(int v);
ffloat z = 3.0; int k = 4; float g = 9.0;
struct S { int a; int f(int p, int q) { return a * 10000 + p * 100 + q; } int h(ffloat p, int q) { int w = p; return a * 10000 + w * 100 + q; } };
S s;
int one(int v) { int q = v; for (int i = 0; i < 4; i++) { q = q + i; } return q; }
float fone(float v) { float q = v; for (int i = 0; i < 4; i++) { q = q + 0.5; } return q; }
int six(int a, int b, int c, int d, int e, int f) { return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6; }
float mix(float a, int b, float c) { return a * 100.0 + b * 10 + c; }
int main(){ float r = 1.5; ffloat x = 1.5; int n = 2;
 printfln("%f %f", g / r, r);
 printfln("%f %d %f", g / r, k, r);
 printfln("%f %d %f", x / z, k, r);
 printfln("%d %f", k ^ n, r);
 printfln("%d %d %f", one(k), k, r);
 printfln("%f %f %f", fone(r), fone(g), r);
 printfln("%f %d %f %d %f %d", r ^ n, one(k), r, k ^ n, x ^ n, n);
 printfln("%d %f %d %f %d %f", one(1), r, one(2), g, one(3), fone(r));
 s.a = 3;
 emit(s.f(k ^ n, n)); emit(s.f(n, k ^ n)); emit(s.f(k ^ n, n ^ n)); emit(s.f(one(k), k)); emit(s.h(x / z * 8, k));
 emit(six(k ^ n, n ^ k, n, k ^ 2, one(n ^ n), n ^ 3));
 emit(six(1, 2, 3, 4, k ^ n, k)); emit(six(k ^ n, 2, 3, 4, 5, 6));
 printfln("%f", mix(r ^ n, k ^ n, g ^ n));
 return 0; }
