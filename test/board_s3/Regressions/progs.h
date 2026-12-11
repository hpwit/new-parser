// Written by make_progs.py from test/fuzz/regressions: do not edit.
#pragma once
#include <stdint.h>

static const char s_argument_temporaries[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   M[ix(N[ix((895 + g1), 1), 0], 3), 1] = 1;
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_asm_functions[] = R"EOS(// __ASM__ functions (a label starting with b, which crashed the optimizer): integer arguments in a2..a7 and the result in a2, a float argument (its bits) and result (f2), a global through l32r @_name, a loop with a label, and min/max/minu/maxu, nsau, clamps, sext, mul16u/mul16s.
external void emit(int v);
int counter;

__ASM__ int addTwo(int a, int b)
{
"entry a1,32"
"add a2,a2,a3"
"retw.n"
}

__ASM__ void bump(int by)
{
"entry a1,32"
"l32r a4,@_counter"
"l32i a5,a4,0"
"add a5,a5,a2"
"s32i a5,a4,0"
"retw.n"
}

__ASM__ int sumTo(int n)
{
"entry a1,32"
"movi a3,0"
"back_sum:"
"add a3,a3,a2"
"addi a2,a2,-1"
"bnez a2,back_sum"
"mov a2,a3"
"retw.n"
}

__ASM__ float scale(float x, int k)
{
"entry a1,32"
"wfr f0,a2"
"float.s f1,a3,0"
"mul.s f2,f0,f1"
"retw.n"
}

__ASM__ int leadingZeros(uint32_t v)
{
"entry a1,32"
"nsau a2,a2"
"retw.n"
}

__ASM__ int smallest(int a, int b)
{
"entry a1,32"
"min a2,a2,a3"
"retw.n"
}

__ASM__ int largest(int a, int b)
{
"entry a1,32"
"max a2,a2,a3"
"retw.n"
}

__ASM__ uint32_t smallestU(uint32_t a, uint32_t b)
{
"entry a1,32"
"minu a2,a2,a3"
"retw.n"
}

__ASM__ uint32_t largestU(uint32_t a, uint32_t b)
{
"entry a1,32"
"maxu a2,a2,a3"
"retw.n"
}

__ASM__ int clampByte(int a)
{
"entry a1,32"
"clamps a2,a2,7"
"retw.n"
}

__ASM__ int asByte(int a)
{
"entry a1,32"
"sext a2,a2,7"
"retw.n"
}

__ASM__ uint32_t low16u(uint32_t a, uint32_t b)
{
"entry a1,32"
"mul16u a2,a2,a3"
"retw.n"
}

__ASM__ int low16s(int a, int b)
{
"entry a1,32"
"mul16s a2,a2,a3"
"retw.n"
}

void main()
{
   emit(addTwo(40, 2));
   counter = 5;
   bump(10);
   bump(7);
   emit(counter);
   emit(sumTo(10));
   int t = 0;
   for (int i = 0; i < 5; i++)
      t = t + addTwo(i, i * 10);
   emit(t);
   emit((int)(scale(1.25, 6) * 100));
   emit(leadingZeros(1));
   emit(leadingZeros(65535));
   emit(leadingZeros(0));
   emit(smallest(-5, 3));
   emit(largest(-5, 3));
   emit(smallestU(4000000000, 3));
   emit(largestU(4000000000, 3));
   emit(clampByte(300));
   emit(clampByte(-300));
   emit(clampByte(42));
   emit(asByte(200));
   emit(asByte(100));
   emit(low16u(70000, 3));
   emit(low16s(65535, 2));
}
)EOS";
static const char s_bit_operators_keep_registers[] = R"EOS(// & | << >> % each kept a register: a statement with several of them worked its way down from a15 to a6, where an array store keeps its address, and stored through a temporary (it hung).
external void emit(int v);
int t[4];
s_int s[4];
uint8_t bytes[4];

int pack(int r, int g, int b)
{
   return ((r & 255) << 16) | ((g & 255) << 8) | (b & 255);
}

void main()
{
   int a = 16691570;
   int b = 16624750;
   t[1] = ((((a >> 16) & 255) | ((b >> 16) & 255)) - (((a >> 16) & 255) & ((b >> 16) & 255)));
   emit(t[1]);
   int k = 2;
   t[k] = ((((a >> 8) & 255) | ((b >> 8) & 255)) - (((a >> 8) & 255) & ((b >> 8) & 255)));
   emit(t[k]);
   s[3] = (((a & 255) | (b & 255)) - ((a & 255) & (b & 255))) + (((a >> 4) & 15) << 4) + ((b >> 20) % 7);
   emit(s[3]);
   bytes[0] = ((a >> 3) & 31) | (((b >> 5) & 3) << 5) | (((a >> 9) & 1) << 7);
   emit(bytes[0]);
   t[0] = pack((a >> 16) & 255, (b >> 8) & 255, (a | b) & 255) + (((a % 1000) << 2) | ((b % 1000) >> 2));
   emit(t[0]);
   int r = ((((a >> 16) & 255) | ((b >> 16) & 255)) - (((a >> 16) & 255) & ((b >> 16) & 255))) * ((a & 7) + 1);
   emit(r);
   t[3] = ((((a >> 1) & 3) << 2) | (((b >> 2) & 3) << 4) | (((a >> 3) & 3) << 6) | (((b >> 4) & 3) << 8)) + (((a >> 5) % 5) | ((b >> 6) % 3));
   emit(t[3]);
   emit(a);
   emit(b);
   emit(k);
}
)EOS";
static const char s_bitwise_and[] = R"EOS(// binary &: a condition on its own, in expressions, after a shift, on globals and arrays, mixed with | and with comparisons (it used to be read as an address-of and crash the compiler).
external void emit(int v);
int font[3] = {31599, 11415, 29671};
int g;

int bit(int v, int n)
{
   return (v >> n) & 1;
}

void main()
{
   int bits = 45;
   if (bits & 1)
      emit(1);
   if (bits & 2)
      emit(2);
   while (bits & 1)
      bits = bits >> 1;
   emit(bits);
   emit(bits & 6);
   g = font[1] & 255;
   emit(g);
   int count = 0;
   for (int r = 0; r < 5; r++)
      for (int b = 0; b < 3; b++)
         if ((font[0] >> ((4 - r) * 3 + 2 - b)) & 1)
            count++;
   emit(count);
   emit(bit(font[2], 4) + bit(font[2], 5));
   emit((bits & 3) | 8);
   int a = 7;
   if ((a > 3) & (a < 9))
      emit(3);
   if ((a > 3) & (a > 9))
      emit(4);
   bool q = a & 4;
   if (q)
      emit(5);
   if ((a & 8) == 0)
      emit(6);
}
)EOS";
static const char s_call_argument_not_renamed[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0, int p1, int p2)
{
   p2 += M[ix(ext1(p2), 3), 0];
   return 7;
}

int f1()
{
   int l1 = ext1((g2 == 235 ? (172820 % (0 - (dv(g2) + 1))) : 1204));
   if ((f0(4, g0, l1) >= B[ix(l1, 6)]) || (f0(g2, g2, 87564) > g0))
   {
      if ((18 + (1357 - l1)) != (ext1(g2) / dv((13 > g2 ? 3 : l1))))
         l1 = l1;
      else
      {
         l1 += (13 > ext2(g1, 610) ? ext1((5 + g2)) : f0(f0(163252, 3, 256), (g1 + (0 - 14)), M[ix(0, 3), ix(l1, 4)]));
         l1 = l1;
      }
      for (int i2 = 0; i2 <= 2; i2++)
      {
         for (int i3 = 0; i3 <= 4; i3++)
         {
            l1 = f0((A[6] - g2), A[i2], ((nn((0 - 290)) % dv(189644)) + (15 < i3 ? 9 : 16)));
            l1 = g0;
         }
         int l4 = l1;
         int l5 = l1;
      }
   }
   else if (((g1 > g0) && (g0 > g2)) || (l1 > (g2 + 161253)))
   {
      int l6 = f0(g2, N[ix(g0, 4), 2], g1);
      for (int i7 = 0; i7 < 2; i7++)
      {
         l1 -= l1;
      }
      l1 = 19;
   }
   else if ((A[ix(l1, 8)] <= (g0 + 1626)) || (A[2] <= (g1 < g1 ? l1 : (0 - 221))))
   {
      l1 = ((g2 / dv((16 <= (0 - 49) ? 970 : 1))) + g2);
      int l8 = (nn(3) % dv(M[ix(g2, 3), ix(ext2(g2, l1), 4)]));
      for (int i9 = 0; i9 <= 4; i9++)
      {
         l8 = (M[ix(g0, 3), 0] * N[3, ix(g1, 5)]);
      }
   }
   else
   {
      l1 = M[ix(g0, 3), 3];
   }
   return (5 * M[ix(g2, 3), 0]);
}

int f2()
{
   emit(ext2((g2 >= g0 ? (nn(g2) % dv(g2)) : g0), ((g0 < g2 ? 18 : g0) + N[ix(14, 4), 2])));
   B[1] = B[5];
   return A[6];
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   g2 -= (1887 - (B[ix(g2, 6)] % (0 - (dv(N[ix(5, 4), 3]) + 1))));
   for (int i1 = 0; i1 <= 4; i1++)
   {
      emit(g0);
      emit(f1());
      B[ix(0, 6)] = g2;
   }
   N[ix(ext2(ext1(g2), A[4]), 4), 1] = 1811;
   for (int i2 = 0; i2 < 6; i2++)
   {
      int l3 = (0 - 285);
      g1 = i2;
      l3 -= g0;
   }
   N[3, 0] = A[ix(20, 8)];
   emit((N[0, 0] > A[5] ? (A[6] / dv(f0(1781, (0 - 200), 1285))) : M[1, ix(N[0, 1], 4)]));
   emit((0 - 9));
   A[ix(g1, 8)] = (0 - 137);
   emit(g2);
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_call_result_hoisted_from_loop[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0, int p1, int p2)
{
   return 1;
}

int f1(int p0, int p1, int p2, int p3, int p4, int p5)
{
   return 1;
}

int f2(int p0)
{
   return 1;
}

int f3()
{
   return 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   for (int i6 = 0; i6 <= 0; i6++)
   {
      N[ix(f3(), 4), 1] = 1;
   }
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_cast_left_operand[] = R"EOS(// a cast as the left operand of an operator: ((int)(a * 64.0)) & 63 lost the & (gave 672), and the same with + | >> << % - * / and comparisons.
external void emit(int v);
int tab[8] = {10, 11, 12, 13, 14, 15, 16, 17};
float gf;

void main()
{
   float a = 10.5;
   int k = 3;
   int v = ((int)(a * 64.0)) & 63;
   emit(v);
   emit(((int)(a * 64.0)) & 63);
   emit(((int)(a * 64.0)) + k);
   emit(((int)(a * 64.0)) | 1);
   emit(((int)(a * 64.0)) >> 2);
   emit(((int)(a * 64.0)) << 1);
   emit(((int)(a * 64.0)) % 64);
   emit(((int)(a * 64.0)) - 600);
   emit(((int)(a * 4.0)) * 3);
   emit(((int)(a * 4.0)) / 5);
   emit(k + (int)(a * 4.0));
   emit(((int)(a)) + ((int)(a * 2.0)));
   if (((int)(a * 4.0)) > 40)
      emit(1);
   if (((int)(a * 4.0)) == 42)
      emit(2);
   if (((int)(a * 4.0)) < 40)
      emit(3);
   emit(tab[((int)(a * 4.0)) & 7]);
   gf = 2.25;
   int w = ((int)(gf * 8.0)) & 15;
   emit(w);
   int s = 0;
   for (int i = 0; i < 4; i++)
      s = s + (((int)(gf * i)) & 3);
   emit(s);
}
)EOS";
static const char s_compound_assignment[] = R"EOS(// a[i] += x crashed the compiler, a[i]++ %= &= |= <<= >>= were refused; indexes with calls run once
external void emit(int v);
int a[4];
uint8_t b[4];
float f[4];
s_int si[4];
uint16_t w[4];
int g2[3][4];
int n;
int nx(){ n = n + 1;
return n - 1;
}
void main()
{
   int i = 1;
   a[0]=1;a[1]=10;a[2]=20;a[3]=30;
   a[i] += 5;
   emit(a[1]);
   a[i+1] -= 3 + i;
   emit(a[2]);
   a[3] *= i + 2;
   emit(a[3]);
   a[3] /= 4;
   emit(a[3]);
 a[i] %= 4;
   emit(a[1]);
   a[2] &= 12;
   emit(a[2]);
   a[2] |= 3 + 4;
   emit(a[2]);
   a[2] <<= 2;
   emit(a[2]);
   a[2] >>= 1 + i;
   emit(a[2]);
 b[0]=250;
   b[0] += 10;
   emit(b[0]);
   b[i] = 3;
   b[i]++;
   b[i]++;
   emit(b[1]);
   b[0]--;
   emit(b[0]);
 f[2] = 1.5;
   f[2] += 2;
   f[2] *= 2;
   f[2]++;
   emit((int)(f[2]*4));
   si[1] = -5;
   si[1] -= 3;
   emit(si[1]);
   si[1]--;
   emit(si[1]);
   w[3]=65535;
   w[3] += 2;
   emit(w[3]);
 g2[1][2] = 7;
   g2[1][i+1] += 3;
   emit(g2[1][2]);
   g2[1][2]++;
   emit(g2[1][2]);
 n = 0;
   a[0]=0;
   a[1]=0;
   a[2]=0;
   a[nx()] += 5;
   a[nx()]++;
   a[nx()] -= 7;
   emit(a[0]);
   emit(a[1]);
   emit(a[2]);
   emit(n);
 n = 1;
   g2[nx()][nx()] += 4;
   emit(g2[1][2]);
   emit(n);
 int k = 12;
   k %= 5;
   emit(k);
   k |= 8;
   emit(k);
   k &= 9;
   emit(k);
   k <<= 3;
   emit(k);
   k >>= 2;
   emit(k);
   k %= (i + 4);
   emit(k);
   k += -5;
   emit(k);
   k -= (i);
   emit(k);
 for (int j = 0;
   j < 3;
   j += 2) emit(j);
   for (k = 0;
   k < 9;
   k += 4) emit(k);
   for (a[0] = 0;
   a[0] < 3;
   a[0]++) emit(a[0]);
 int *p;
   p = a;
   p[1] = 4;
   p[1] += 2;
   emit(a[1]);
   p[1]++;
   emit(p[1]);
   *p = 3;
   *p += 4;
   emit(a[0]);
 a[a[0] - 6] -= a[1] * 2 + (i == 1);
   emit(a[1]);
}
)EOS";
static const char s_compound_assignment_struct[] = R"EOS(// p.x++, p->x += 5, arr[i].x++
external void emit(int v);
struct pt {int x;
uint8_t y;
float z;};
pt p;
pt q[3];
void f(pt *k) { k->x += 5;
k->x++;
k->y |= 3;
k->z *= 2;
}
void main()
{
   p.x = 3;
   p.x++;
   p.x += 4;
   p.x -= 1;
   p.x *= 3;
   p.x--;
   emit(p.x);
   p.y = 6;
   p.y &= 3;
   emit(p.y);
   p.z = 1.5;
   p.z += 1;
   p.z *= 2;
   emit((int)(p.z));
   int i = 1;
   q[i].x = 5;
   q[i].x++;
   q[i].x += 10;
   emit(q[1].x);
   q[i+1].y = 7;
   q[i+1].y -= 2;
   q[2].y--;
   emit(q[2].y);
   q[0].z = 2;
   q[0].z /= 4;
   emit((int)(q[0].z * 8));
   f(&p);
   emit(p.x);
   emit(p.y);
   emit((int)(p.z*2));
   pt l;
   l.x = 2;
   l.x++;
   l.x += 5;
   emit(l.x);
}
)EOS";
static const char s_const_numbers[] = R"EOS(// const numbers as sizes, case values, hidden by variables; constant expressions
external void emit(int v);
const int SIZE = 5;
const int H = 3, W = SIZE * 2 + 1;
const uint8_t MASK = 0x1F;
const float G = -2.5;
const float HALF = 0.5;
const bool YES = 1;
const int NEG = -7;
const uint32_t BIG = 4000000000;
const uint8_t tab[] = {1, 2, 3};
const s_int SS = -300;
const int SH = 1 << 4 | 1;
const int P = (SIZE + 1) * -2;
int dd[SIZE * 2 + 1];
int ee[H * 2][W - 8];
int arr[SIZE];
int g2[H][W];
const char *msg = "ab";
int len(const char *s) { int n = 0;
while (s[n] != 0) n++;
return n;
} int use(const int k, int SIZE) { return k * 10 + SIZE;
} struct pt { int SIZE;
int y;
};
pt q;
void main()
{
   emit(SIZE);
   emit(H + W);
   emit(MASK & 255);
   emit((int)(G * 2));
   emit((int)(HALF * 4 + G));
   emit(YES);
   emit(NEG);
   emit(NEG + 10);
   emit(BIG > 5);
   emit(tab[1]);
   emit(SS);
   emit(SH - 17 + 17 > 0);
   emit(P);
   for (int i = 0;
   i < SIZE;
   i++) arr[i] = i * SIZE;
   emit(arr[SIZE - 1]);
   g2[H - 1][W - 1] = 9;
   emit(g2[2][10]);
   emit(len(msg));
   emit(use(4, 2));
   q.SIZE = 12;
   emit(q.SIZE);
   const int loc = SIZE + arr[1];
   emit(loc);
   { int SIZE = 77;
   emit(SIZE);
   SIZE++;
   emit(SIZE);
   }
   emit(SIZE);
   switch (arr[1]) { case SIZE: emit(1);
   break;
   case H + 1: emit(2);
   break;
   default: emit(3);
   }
   switch (NEG) { case NEG: emit(4);
   break;
   default: emit(5);
   }
   int x = 10 - SIZE;
   emit(x);
   x = -SIZE;
   emit(x);
   x = SIZE-1;
   emit(x);
   emit(SIZE == 5 ? 8 : 9);
   dd[10] = 3;
   ee[5][2] = 4;
   emit(dd[10] + ee[5][2]);
   float f = SIZE * HALF;
   emit((int)(f * 2));
   const int lt[] = {SIZE, W, H};
   emit(lt[0] + lt[1] + lt[2]);
   emit(len("xyz"));
}
)EOS";
static const char s_copy_source_overwritten[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0)
{
   return 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   for (int i2 = 0; i2 <= 4; i2++)
   {
      for (int i3 = 0; i3 <= 0; i3++)
      {
         g2 -= ext2(B[1], f0(1));
      }
   }
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_dangling_else_chain[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   if (1 == 1)
      if ((1 == 3) && (1 <= 1))
      {
      }
      else if (16 == 1)
      {
      }
      else
      {
         M[1, 1] = 1;
      }
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_dangling_else_nested_if[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   if (g0 < 50)
      if (g0 > 50)
         emit(1);
      else
         emit(2);
   if (g0 > 50)
      if (g0 > 5)
         emit(3);
      else
         emit(4);
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_deepest_expressions[] = R"EOS(// The deepest expressions that fit the registers (one level more is now a compile error, "Expression too deep"): 9 levels in an indexed store, whose address waits in a6; 13 elsewhere, above x0 (or a parameter) kept in a2, which a 14th level overwrote.
external void emit(int v);
int t[4];
int g[3,4];
int f(int a, int b) { return a - b; }
int deep(int a, int b)
{
   int c = a + b;
   int d = (a & (b | (c + (a + (b * (c - (a + (b - (c & (a | (b + (c + a))))))))))));
   return d + a;
}
void main()
{
   int x0 = 3; int x1 = 7; int x2 = 11; int x3 = 13; int x4 = 17; int x5 = 19;
   int k = 2;
   t[k] = (x0 * (x1 - (x2 + (x3 - (x4 & (x5 | (x0 + (x1 + x2))))))));
   emit(t[k]);
   int i = 1; int j = 2;
   g[i,j] = (x0 * (x1 - (x2 + (x3 - (x4 & (x5 | (x0 + (x1 + x2))))))));
   emit(g[i,j]);
   int r = (x0 & (x1 | (x2 + (x3 + (x4 * (x5 - (x0 + (x1 - (x2 & (x3 | (x4 + (x5 + x0))))))))))));
   emit(r);
   emit((x0 & (x1 | (x2 + (x3 + (x4 * (x5 - (x0 + (x1 - (x2 & (x3 | (x4 + (x5 + x0)))))))))))));
   emit(f(x1, (x0 & (x1 | (x2 + (x3 + (x4 * (x5 - (x0 + (x1 - (x2 & (x3 | (x4 + (x5 + x0))))))))))))));
   emit(deep(5, 9));
   emit(x0);
}
)EOS";
static const char s_do_while[] = R"EOS(// do/while, break and continue in it
external void emit(int v);
float fl;
uint32_t u;
int f(int k) { do { k = k - 3;
if (k == 4) continue;
if (k < -20) break;
} while (k > 0);
return k;
}
void main()
{
   int i = 0;
   do { i++;
   }
   while (i < 3);
   emit(i);
   do i = i + 2;
   while (i < 10);
   emit(i);
   do { i--;
   }
   while (i > 100);
   emit(i);
   do { int j = 0;
   do { j++;
   if (j == 2) continue;
   emit(i * 10 + j);
   }
   while (j < 4);
   i = i - 5;
   }
   while (i > 0 && i < 50);
   emit(i);
   emit(f(10));
   emit(f(9));
   fl = 0;
   do { fl = fl + 0.5;
   }
   while (fl < 2.0);
   emit((int)(fl * 2));
   u = 5;
   do { u--;
   }
   while (u > 0);
   emit((int)(u + 0));
   i = 5;
   do { i--;
   }
   while (i);
   emit(i);
   i = 0;
   do { i++;
   if (i > 6) break;
   }
   while (1);
   emit(i);
   i = 0;
   do { if (i == 2) { i = i + 5;
   continue;
   }
   i++;
   }
   while (!(i > 6));
   emit(i);
   i = 0;
   do { for (int k = 0;
   k < 3;
   k++) { if (k == 1) break;
   i++;
   }
   while (i % 4 != 0) i++;
   }
   while (i < 9);
   emit(i);
   int a = 3;
   int c = 2;
   do { a--;
   }
   while (a && c);
   emit(a);
   ffloat ff = 0;
   do { ff = ff + 1;
   a++;
   }
   while (ff < 3);
   emit(a);
 int acc = 0;
   i = 0;
   do { acc += i * 3;
   i++;
   acc += i;
   acc -= 2;
   acc += i / 2;
   acc += 7 - i;
   acc += (i & 3);
   acc += (i | 8);
   acc += i % 5;
   acc += 1;
   acc -= i;
   acc += 3;
   acc -= 1;
   acc += i * i;
   acc -= i / 3;
   acc += 2;
   acc -= 5;
   }
   while (i != 12);
   emit(acc);
}
)EOS";
static const char s_enums[] = R"EOS(// enum values and types
external void emit(int v);
enum Color { RED, GREEN, BLUE = 10, WHITE, };
enum { A1 = 1 << 3, B1 = A1 + WHITE, C1 = -5, D1 };
enum Color gc;
Color gd;
int count[WHITE];
Color next_color(Color c) { if (c == RED) return GREEN;
return RED;
} int is(enum Color c) { return c == BLUE;
}
void main()
{
   gc = BLUE;
   gd = WHITE;
   emit(gc);
   emit(gd);
   emit(RED + GREEN);
   emit(A1);
   emit(B1);
   emit(C1);
   emit(D1);
   emit(next_color(RED));
   emit(next_color(GREEN));
   emit(is(BLUE));
   emit(is(RED));
   Color l = GREEN;
   emit(l);
   enum Color m = BLUE;
   emit(m);
   count[WHITE - 1] = 4;
   emit(count[10]);
   switch (m) { case RED: emit(1);
   break;
   case GREEN: emit(2);
   break;
   case BLUE: emit(3);
   break;
   case C1: emit(9);
   break;
   }
   for (int c = RED;
   c <= BLUE;
   c += GREEN) { if (c == 3) break;
   emit(c);
   }
}
)EOS";
static const char s_ffloat_arithmetic[] = R"EOS(// ffloat: literals and folded constants, * / % ^, negatives, division by zero, int/float conversions, functions, globals, arrays, comparisons -- raw Q16.16 bits against a C model.
external void emit(int v);
external void emitf(ffloat v);
ffloat g;
ffloat arr[4];

ffloat half(ffloat x)
{
   return x / 2;
}

ffloat lerp(ffloat a, ffloat b, ffloat t)
{
   return a + (b - a) * t;
}

int toInt(ffloat x)
{
   return x;
}

float toFloat(ffloat x)
{
   return x;
}

void main()
{
   ffloat m = 2.3/4 + 2;
   emitf(m);
   ffloat k = m * 0.5;
   emitf(k);
   emitf(k / m);
   emitf(m * m);
   emitf(m ^ 3);
   ffloat neg = -7.25;
   emitf(neg);
   emitf(neg * 3);
   emitf(neg / 3);
   emitf(neg / -0.5);
   emit(toInt(neg));
   emit(toInt(m));
   int i = 5;
   emitf(m + i);
   emitf(i / 2);
   ffloat z = 1 / 3.0;
   emitf(z);
   emitf(half(m));
   emitf(lerp(1, 3, 0.25));
   g = m - 0.75;
   emitf(g);
   for (int j = 0; j < 4; j++)
      arr[j] = j * 0.5 + m;
   emitf(arr[3] - arr[1]);
   if (m > 2.5)
      emit(1);
   if (m < 2.5)
      emit(2);
   if (2.6 > m)
      emit(3);
   if (neg <= -7.25)
      emit(4);
   int r = (i < m) ? 10 : 20;
   emit(r);
   float f = toFloat(m);
   emit((int)(f * 1000));
   ffloat back = f;
   emitf(back);
   ffloat acc = 0;
   for (int j = 1; j <= 10; j++)
      acc = acc + 1.0 / j;
   emitf(acc);
   emitf(m % 1);
   emitf(neg % 2);
   ffloat big = 30000.5;
   emitf(big);
   emitf(big / 1000);
   emitf(m / 0);
}
)EOS";
static const char s_ffloat_control[] = R"EOS(// ffloat: for/while with ffloat conditions, += -= *= /= ++ --, 2D arrays, abs, a float function, a division between calls -- raw Q16.16 bits against a C model.
external void emit(int v);
external void emitf(ffloat v);
ffloat grid[3, 4];

float twice(float x)
{
   return x * 2;
}

ffloat scale(ffloat v, int n)
{
   return v * n + 0.125;
}

void main()
{
   ffloat x;
   int steps = 0;
   for (x = 0; x < 2; x = x + 0.25)
      steps++;
   emit(steps);
   emitf(x);
   ffloat y = 10;
   while (y > 0.5)
      y = y / 3;
   emitf(y);
   ffloat a = 1.5;
   a += 0.25;
   emitf(a);
   a -= 3;
   emitf(a);
   a *= -2.5;
   emitf(a);
   a /= 4;
   emitf(a);
   a++;
   emitf(a);
   a--;
   a--;
   emitf(a);
   for (int r = 0; r < 3; r++)
      for (int c = 0; c < 4; c++)
         grid[r, c] = r * 1.5 - c * 0.25;
   emitf(grid[2, 3]);
   emitf(grid[1, 0] + grid[0, 2]);
   ffloat n = -3.75;
   emitf(abs(n));
   float t = twice(n);
   emit((int)(t * 100));
   emitf(0x10 / -0.25);
   emitf(scale(a, 3) / scale(1.25, 2) + scale(0.5, 4) * 2);
   int k = 7;
   ffloat w = k / 2 + n;
   emitf(w);
}
)EOS";
static const char s_ffloat_fast_paths[] = R"EOS(// ffloat fast paths: division with divisors below/above 128.0 (two 8-bit quou rounds vs bit loop), by zero, by integer literals (quos), integer multipliers on either side (mull) -- raw Q16.16 bits against a C model.
external void emit(int v);
external void emitf(ffloat v);
int iarr[3];

ffloat divide(ffloat a, ffloat b)
{
   return a / b;
}

void main()
{
   ffloat a = 1000.123;
   ffloat sizes[6];
   sizes[0] = 0.003;
   sizes[1] = 1.7;
   sizes[2] = 127.99;
   sizes[3] = 128;
   sizes[4] = 5000.5;
   sizes[5] = -300.25;
   for (int k = 0; k < 6; k++)
   {
      emitf(divide(a, sizes[k]));
      emitf(divide(-a, sizes[k]));
      emitf(divide(0.5, sizes[k]));
   }
   emitf(divide(30000, -0.75));
   int zero = 0;
   int n = 7;
   emitf(a / zero);
   emitf(a / n);
   emitf(a / 7);
   emitf(a / -7);
   emitf(-a / 3);
   emitf(a * n);
   emitf(n * a);
   emitf(a * -3);
   emitf(-2 * a);
   iarr[1] = 9;
   emitf(a * iarr[1]);
   emitf(a / iarr[1]);
   for (int i = 0; i < 3; i++)
   {
      ffloat t = i * 0.5 + 1;
      emitf(t * i / 3);
   }
}
)EOS";
static const char s_ffloat_int_divisor_and_trunc[] = R"EOS(// ffloat / int divisor (variable, array element, call, uint8_t) is a quos with a check for 0 (saturates like ___ffdiv); ffloat -> int truncates toward zero with srai + extui ..,0,16 -- raw Q16.16 bits and ints against a C model.
external void emit(int v);
external void emitf(ffloat v);
int iarr[4];
uint8_t small;

int pick(int k)
{
   return iarr[k];
}

void main()
{
   iarr[0] = 0;
   iarr[1] = 7;
   iarr[2] = -3;
   iarr[3] = 144;
   small = 12;
   ffloat vals[5];
   vals[0] = 1000.123;
   vals[1] = -0.75;
   vals[2] = 0;
   vals[3] = -31000.5;
   vals[4] = 2.5;
   for (int i = 0; i < 5; i++)
   {
      ffloat a = vals[i];
      for (int k = 0; k < 4; k++)
      {
         int n = iarr[k];
         emitf(a / n);
         emitf(a / iarr[k]);
         emitf(a / pick(k));
         emitf(-a / n + 1);
      }
      emitf(a / small);
      int t = a;
      emit(t);
      int u = a * 3 - 0.5;
      emit(u);
   }
   ffloat neg[6];
   neg[0] = -0.00002;
   neg[1] = -1;
   neg[2] = -1.5;
   neg[3] = -32768;
   neg[4] = -32767.99;
   neg[5] = 32767.99;
   for (int k = 0; k < 6; k++)
   {
      int v = neg[k];
      emit(v);
   }
   int zero = 0;
   ffloat q = -5;
   emitf(q / zero);
   emitf(0 / zero);
}
)EOS";
static const char s_ffloat_pow2_divisor[] = R"EOS(// ffloat / +-2^k literal is a shift truncated toward zero (srai, extui ..,0,k or srli for k > 16, add, srai, neg for a negative divisor) instead of quos -- 2..2^30, 1 and -1, negative, tiny (raw -1) and extreme dividends, raw Q16.16 bits against a C model.
external void emitf(ffloat v);

void main()
{
   ffloat vals[8];
   vals[0] = 1000.123;
   vals[1] = -1000.123;
   vals[2] = -0.00002;
   vals[3] = 0.00002;
   vals[4] = -32768;
   vals[5] = 32767.99;
   vals[6] = -3.5;
   vals[7] = 0;
   for (int i = 0; i < 8; i++)
   {
      ffloat a = vals[i];
      emitf(a / 1);
      emitf(a / -1);
      emitf(a / 2);
      emitf(a / -2);
      emitf(a / 8);
      emitf(a / 128);
      emitf(a / -128);
      emitf(a / 1024);
      emitf(a / 65536);
      emitf(a / -65536);
      emitf(a / 131072);
      emitf(a / 1048576);
      emitf(a / 1073741824);
      emitf(a / 0x4000);
      emitf((a + 1) / 4 - a / 16);
   }
}
)EOS";
static const char s_ffloat_sar_and_constants[] = R"EOS(// ffloat multiplies share SAR (ssai 16 dropped while SAR is known to be 16): variable shifts (ssl / wsr sar) and calls between multiplies must make the next multiply set it again; constants built as movi + slli (4.0, 0.75, -2048.0, -32768.0...) -- raw Q16.16 bits against a C model.
external void emit(int v);
external void emitf(ffloat v);

int shifty(int v, int n)
{
   return (v << n) + (v >> n);
}

void main()
{
   ffloat x = 3.25;
   ffloat y = -1.75;
   int n = 5;
   int m = 3;
   for (int i = 0; i < 3; i++)
   {
      ffloat p = x * y;
      int s = i << n;
      ffloat q = p * x;
      int t = 4000 >> m;
      ffloat r = q * y;
      emit(s);
      emit(t);
      emitf(p);
      emitf(q);
      emitf(r);
      ffloat u = x * y + (x >> m) * y;
      emitf(u);
      ffloat w = x * x;
      int z = shifty(i + 1, m);
      w = w * y;
      emit(z);
      emitf(w);
      ffloat chain = x * y * x * 0.5 * y;
      emitf(chain);
      x = x + 0.5;
   }
   ffloat c[10];
   c[0] = 4;
   c[1] = 0.75;
   c[2] = -1.5;
   c[3] = 1024;
   c[4] = -2048;
   c[5] = -32768;
   c[6] = 2047.5;
   c[7] = 0.5;
   c[8] = 3;
   c[9] = -0.25;
   for (int k = 0; k < 10; k++)
   {
      emitf(c[k]);
      emitf(c[k] * x);
   }
   if (x * y <= 4)
      emit(1);
   else
      emit(0);
}
)EOS";
static const char s_ffloat_struct[] = R"EOS(// ffloat struct members: += and comparisons in a method, a struct array, a member in a cast expression -- raw Q16.16 bits against a C model.
external void emit(int v);
external void emitf(ffloat v);
struct mover
{
   ffloat x, v, lim;
   int hits;
   void step()
   {
      x += v;
      if (x >= lim - 0.5)
      {
         x = lim - 0.5;
         v = -v;
         hits++;
      }
      if (x < 1.25)
      {
         x = 1.25;
         v = -v;
         hits++;
      }
   }
   mover()
   {
      x = 2;
      v = 0.7;
      lim = 10.3;
      hits = 0;
   }
};
mover ms[2];
void main()
{
   ms[1].v = -1.35;
   for (int k = 0; k < 40; k++)
   {
      ms[0].step();
      ms[1].step();
   }
   emitf(ms[0].x);
   emitf(ms[1].x);
   emitf(ms[0].v);
   emit(ms[0].hits);
   emit(ms[1].hits);
   emit((int)(2 * ms[0].x - 3));
}
)EOS";
static const char s_five_args_nested[] = R"EOS(// Fifth arguments of an outer and a nested five-argument call shared one stack slot.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
int f(int a, int b, int c, int d, int e)
{
   return a + 2 * b + 3 * c + 4 * d + 5 * e;
}
void main()
{
   emit(f(f(ext1(1), 2, 3, 4, ext2(1, 2)), ext1(3), 4, f(1, 2, 3, 4, 5), ext1(9)));
}
)EOS";
static const char s_float_comparison_value[] = R"EOS(// the value of a comparison of floats (bool b = x > 2.0), and of && || over them, (x > 1.0) == 1
external void emit(int v);

float x_0=1.5;
float y_0=2.5;
uint32_t u_0=0xF0000000;
void t0()
{
   bool b = x_0 > 2.0;
   emit(b); b = x_0 < y_0;
   emit(b); b = x_0 >= 1.5;
   emit(b); b = x_0 <= 1.0;
   emit(b); b = x_0 == 1.5;
   emit(b); b = x_0 != 1.5;
   emit(b); int k = (x_0 < y_0) + 3;
   emit(k);
   emit(x_0 < y_0);
   emit((x_0 > y_0) | (y_0 > x_0)); b = x_0 > 1.0 && y_0 > 3.0;
   emit(b); b = x_0 > 1.0 || y_0 > 3.0;
   emit(b); b = !(x_0 > 2.0);
   emit(b); b = u_0 > 5;
   emit(b); float f = x_0 < y_0;
   emit((int)(f*10.0)); f = 2.0 * (x_0 < y_0) + 1.0;
   emit((int)(f*10.0)); f = (y_0 < x_0) ? 1.5 : 2.5;
   emit((int)(f*10.0)); int i = 3; b = i > 2.5;
   emit(b); b = i < x_0;
   emit(b);
}

int g_1(bool a, int b) { return a*10+b; }
bool le_1(float a, float b) { return a <= b; }
float x_1=1.5;
void t1()
{
   emit(g_1(x_1 > 1.0, x_1 < 1.0));
   emit(g_1(le_1(1.0, 2.0), le_1(2.0, 1.0))); bool a[3]; a[1] = x_1 > 1.0; a[2] = x_1 < 1.0;
   emit(a[1]);
   emit(a[2]); if ((x_1 > 1.0) == 1) emit(7); while (le_1(x_1, 3.0)) x_1 += 1.0;
   emit((int)(x_1*10.0));
}

struct S2 {float x; bool t; bool in(float a) { t = a < x; return a < x && a > 0.0; } };
S2 g_2;
void t2()
{
   g_2.x=2.0;
   emit(g_2.in(1.0));
   emit(g_2.t);
   emit(g_2.in(3.0));
   emit(g_2.t);
   emit(g_2.in(-1.0));
   emit(g_2.t);
}

bool big_3(float x) { return x > 2.0; }
void t3()
{
   if (big_3(1.5)) emit(1); else emit(0); if (big_3(2.5)) emit(1); else emit(0); if (!big_3(1.5)) emit(5); bool b = big_3(1.5);
   emit(b);
}

struct S4 {float x; bool big() { return x > 2.0; } };
S4 g_4;
void t4()
{
   g_4.x=1.5; if (g_4.big()) emit(2); else emit(3); g_4.x=3.0; if (g_4.big()) emit(2); else emit(3);
}

struct S5 {int x; bool big() { return x > 2; } };
S5 g_5;
void t5()
{
   g_5.x=1; if (g_5.big()) emit(2); else emit(3); g_5.x=3; if (g_5.big()) emit(2); else emit(3); if (!g_5.big()) emit(7); else emit(8); bool b=g_5.big();
   emit(b);
}

float x_6;
bool big_6() { return x_6 > 2.0; }
void t6()
{
   x_6=1.5; if (big_6()) emit(1); else emit(0); x_6=2.5; if (big_6()) emit(1); else emit(0);
}

struct S7 {float x; bool big() { if (x > 2.0) return true; return false; } };
S7 g_7;
void t7()
{
   g_7.x=1.5; if (g_7.big()) emit(2); else emit(3); g_7.x=3.0; if (g_7.big()) emit(2); else emit(3);
}

struct S8 {float x; bool big() { bool b = x > 2.0; return b; } float y() { return x*2.0; } };
S8 g_8;
void t8()
{
   g_8.x=1.5; if (g_8.big()) emit(2); else emit(3); g_8.x=3.0; if (g_8.big()) emit(2); else emit(3); if (g_8.y() > 5.0) emit(7); if (g_8.x > 2.0) emit(4);bool b = g_8.x > 2.0;
   emit(b); b = g_8.x > 9.0;
   emit(b);
}

float x_9=1.5;
float y_9=2.5;
void t9()
{
   bool b = x_9 > 1.0 && y_9 > 3.0;
   emit(b);
}

float x_10=1.5;
float y_10=2.5;
void t10()
{
   bool b = x_10 > 1.0 || y_10 > 3.0;
   emit(b); b = x_10 > 2.0 || y_10 > 3.0;
   emit(b);
}

float x_11=1.5;
float y_11=2.5;
void t11()
{
   int k = (x_11 > y_11) | (y_11 > x_11);
   emit(k);
}

float x_12=1.5;
float y_12=2.5;
void t12()
{
   if ((x_12 > 1.0) == 1) emit(7); else emit(8);
}

float x_13=1.5;
float y_13=2.5;
void t13()
{
   int k = (x_13 < y_13)+(x_13 < y_13)*2;
   emit(k); k = 5 - (x_13<y_13);
   emit(k);
}

float x_14=1.5;
float y_14=2.5;
int i_14=3;
void t14()
{
   bool b = x_14 > 1.0 && i_14 > 3;
   emit(b); b = i_14 > 2 && x_14 > 2.0;
   emit(b); b = i_14 > 2 && x_14 > 1.0;
   emit(b); if (x_14 > 1.0 && y_14 > 3.0) emit(1); else emit(0);
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
   t7();
   t8();
   t9();
   t10();
   t11();
   t12();
   t13();
   t14();
}
)EOS";
static const char s_float_context_bitwise[] = R"EOS(// << >> & | between integers in a float expression: the shift was dropped, & and | were done after the conversion
external void emit(int v);

float A_0(int i, int j) { return 1.0 / (float)((((i + j) * (i + j + 1)) >> 1) + i + 1); }
void t0()
{
   emit((int)(A_0(2,3)*100000.0));
}

float A_1(int i, int j) { return (float)((((i + j) * (i + j + 1)) >> 1)); }
void t1()
{
   emit((int)(A_1(2,3)*100.0));
}

float A_2(int i, int j) { return (float)((i*j) >> 1); }
void t2()
{
   emit((int)(A_2(5,3)*100.0));
}

void t3()
{
   int a=13; float f = a >> 1;
   emit((int)(f*10.0)); f = a << 1;
   emit((int)(f*10.0)); f = (a & 6);
   emit((int)(f*10.0)); f = a | 2;
   emit((int)(f)); f = a % 4;
   emit((int)(f)); f = ~a;
   emit((int)(f));
}

void t4()
{
   int a=13;
   emit((int)((float)(a >> 1)*10.0));
   emit((int)((float)(a << 1)*10.0));
}

void t5()
{
   int a=13;
   emit((int)((float)(a & 6)*10.0));
   emit((int)((float)(a | 2)*10.0));
   emit((int)((float)(a % 4)*10.0));
}

void t6()
{
   int a=13; float g=0.5; float f = g * (a >> 1);
   emit((int)(f*100.0)); f = g + (a>>2);
   emit((int)(f*10.0));
}

uint32_t u_7=0xF0000000;
int s_7=-8;
void t7()
{
   emit((int)(u_7) >> 4);
   emit((uint32_t)(s_7) >> 28);
   emit((u_7 >> 4) >> 2);
   emit((s_7 << (u_7 >> 28)) >> 2);
   emit((u_7 + s_7) >> 28);
   emit((u_7 & s_7) >> 28);
   emit((s_7 | 1) >> 1); float f = u_7 >> 28;
   emit((int)(f)); f = (int)(u_7) >> 28;
   emit((int)(f));
   emit((int)((float)(s_7 >> 1))); f = s_7 >> 1;
   emit((int)(f)); f = 2.0 * (s_7 >> 1) + (s_7 & 12);
   emit((int)(f)); if (f > (s_7 >> 2)) emit(1); else emit(0);
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
   t7();
}
)EOS";
static const char s_float_modulo[] = R"EOS(// % between integers in an expression stored in a float: it gave the left value (float f = 57 % 13 was 57); now the integer remainder, then a float, as in C.
external void emit(int v);
float g;
float ga[3];
uint32_t u = 4000000001;

float half(float x)
{
   return x / 2;
}

void main()
{
   int i = 57;
   int k = 13;
   float f = i % 13;
   emit((int)(f * 1000));
   g = i % k;
   emit((int)(g * 1000));
   ga[1] = 100 % (k - 6);
   emit((int)(ga[1] * 1000));
   float s = 40 + (i % k) * 8 + 4;
   emit((int)(s * 1000));
   float n = (i + 9) % (k * 2);
   emit((int)(n * 1000));
   float neg = -i % k;
   emit((int)(neg * 1000));
   float big = u % 1000;
   emit((int)(big * 1000));
   float mix = 1.5 + i % 10;
   emit((int)(mix * 1000));
   emit((int)(half(i % 7) * 1000));
   int plain = i % k;
   emit(plain);
   for (int t = 0; t < 20; t++)
   {
      float w = (t * 7) % 5;
      emit((int)(w * 10));
   }
}
)EOS";
static const char s_for_in_array[] = R"EOS(// for (x in a) / for (int x : a) over arrays sized by their initializer (int a[] = {...}), break, continue, nested, existing variable
external void emit(int v);
int arr[] = {5, 6, 7, 8};
uint8_t small[] = {200, 100, 3};
float fl[] = {1.5, -2.25, 4.0};
int tbl[6] = {1, 2, 3};
int g;
int sum(int k)
{
   int s = 0;
   for (v in arr)
      s = s + v * k;
   return s;
}
void main()
{
   for (i in arr)
      emit(i);
   for (int x : arr) { emit(x * 10); }
   for (int b in small) emit(b);
   for (f in fl) { emit(f * 4); }
   for (x in arr)
   {
      if (x == 6) continue;
      if (x == 8) break;
      emit(x + 100);
   }
   for (a in arr)
      for (b in small)
         emit(a * 1000 + b);
   g = 0;
   for (g in tbl) emit(g);
   emit(g);
   emit(sum(3));
   int n = 0;
   for (y in tbl) { n = n + y; }
   emit(n);
}
)EOS";
static const char s_for_in_structs[] = R"EOS(// struct array initializers in C layout ({...} per element, padding, {} as zeros) and for (p in structs): p is the element itself, writes included
external void emit(int v);
struct st { int h; int g; };
struct mix { uint8_t a; float f; uint16_t w; int n; };
st arr[] = {{1, 2}, {3, 4}, {5, -6}};
mix mx[] = {{7, 1.5, 300, -9}, {255, -0.25, 65535, 100000}, {}};
st filled[3];
int p = 77;
void main()
{
   for (p in arr) emit(p.g);
   for (st q : arr) { emit(q.h * 100 + q.g); }
   emit(p);
   for (m in mx)
   {
      emit(m.a);
      emit(m.f * 100);
      emit(m.w);
      emit(m.n);
   }
   for (int i = 0; i < 3; i++) { filled[i].h = i + 1; filled[i].g = (i + 1) * 10; }
   for (e in filled) e.g = e.g + e.h;
   for (e in filled) emit(e.g);
   for (a in arr)
      for (b in arr)
         emit(a.h * 10 + b.h);
}
)EOS";
static const char s_global_char_pointers[] = R"EOS(// a global char * given a string is a pointer, as in C: it held the characters themselves, so reading it as a pointer, word + 3 and word = "zz" went wrong
external void emit(int v);
char *word = "pointer";
char arr[] = "abc";
char fixed[8] = "xy";
char *other;
int len(char *s)
{
   int n = 0;
   while (s[n] != 0)
      n++;
   return n;
}
void main()
{
   emit(word[0]);
   emit(len(word));
   char *w = word + 3;
   emit(w[0]);
   emit(arr[1]);
   emit(len(arr));
   emit(fixed[1]);
   other = word;
   emit(other[1]);
   word = "zz";
   emit(word[0]);
   emit(len(word));
   emit(other[2]);
   emit(len("hello"));
}
)EOS";
static const char s_global_initializers[] = R"EOS(// The first global initializer was stored before its address was loaded, and initializers were not protected across calls.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
int g = 3 + ext1(4);
int h = ext1(1) * 10 + ext1(2);
int k = 7;
void main()
{
   emit(g);
   emit(h);
   emit(k);
}
)EOS";
static const char s_held_arguments_a10[] = R"EOS(// Temporaries ran out into a10: -120 waited there while dv(g0) loaded its argument over it.
external void emit(int v);
int g0;
int g2;
int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   return v;
}
int dv(int v)
{
   return nn(v) % 7 + 1;
}
int f2(int p0, int p1, int p2, int p3, int p4, int p5)
{
   return p0 + 2 * p1 + 3 * p2 + 4 * p3 + 5 * p4 + 6 * p5;
}
void main()
{
   g0 = 9;
   g2 = 4;
   emit(f2(1, 1, f2(((0 - 120) / dv(g0)), 15, (3 / dv(g2)), (nn(g0) % dv(g2)), g0, (nn(g0) % dv(607))), ((493 % (0 - (dv(g2) + 1))) / dv((210 / dv(1721)))), 1, 1));
}
)EOS";
static const char s_hex_initializers[] = R"EOS(// hex numbers in initializers (uint8_t/int arrays, negative, sized by their values and struct values) and hex case labels: they were stored as 0
external void emit(int v);
uint8_t font[16] = {0x18, 0x00, 0x38, 0x18, 0x18, 0x18, 0x3C, 0x00, 0xE0, 0x60, 0x6C, 0x76, 0x66, 0x66, 0xE6, 0xff};
int words[] = {0x10, -0x20, 0x7FFF, 0xABCDEF, 12};
struct pt
{
   int x;
   uint8_t c;
};
pt pts[] = {{0x100, 0xA5}, {-0x3, 0x0f}};
char *word = "hi";

int glyphrow(char *t, int k, int row)
{
   int c = t[k];
   return font[(c - 104) * 8 + row];
}

void main()
{
   for (int i = 0; i < 16; i++)
      emit(font[i]);
   for (w in words)
      emit(w);
   for (p in pts)
   {
      emit(p.x);
      emit(p.c);
   }
   for (int row = 0; row < 8; row++)
   {
      int bits = glyphrow(word, 0, row);
      int n = 0;
      for (int col = 0; col < 8; col++)
         if ((bits & (128 >> col)) != 0)
            n++;
      emit(n);
   }
   for (int i = 14; i < 19; i++)
   {
      switch (i)
      {
      case 0x10:
         emit(100);
         break;
      case 0x0F:
         emit(200);
         break;
      case 18:
         emit(300);
         break;
      default:
         emit(1);
      }
   }
}
)EOS";
static const char s_index_2d_inside_index[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   A[ix(N[1, ix(1, 1)], 8)] = 1;
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_index_call_2d[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   N[ix(1, 4), 1] = 1;
   emit(M[1, ext1(0)]);
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_int8_arrays[] = R"EOS(// int8_t arrays in loops
external void emit(int v);
int8_t v[40];
int8_t w[40];
uint8_t u[40];
void main()
{
   for (int i = 0;
   i < 40;
   i++) { v[i] = i * 13 - 100;
   }
   for (int i = 0;
   i < 40;
   i++) w[i] = v[i];
   for (int i = 0;
   i < 40;
   i++) u[i] = v[i];
   int s = 0;
   for (int i = 0;
   i < 40;
   i++) s = s * 3 + w[i] + u[i];
   emit(s);
   for (int i = 0;
   i < 40;
   i++) w[i] = v[i] > 0;
   s = 0;
   for (int i = 0;
   i < 40;
   i++) s += w[i];
   emit(s);
}
)EOS";
static const char s_int8_struct[] = R"EOS(// int8_t members
external void emit(int v);
struct pt { int8_t a;
uint8_t b;
int8_t c;
int d;
};
pt g;
pt arr[3];
int sum(pt *p) { return p->a + p->c + p->d;
}
void set(pt *p, int v) { p->a = v;
p->c -= 3;
}
void main()
{
   g.a = -4;
   g.b = 200;
   g.c = 130;
   g.d = 1000;
   emit(g.a);
   emit(g.b);
   emit(g.c);
   emit(sum(&g));
   set(&g, 255);
   emit(g.a);
   emit(g.c);
   int i = 1;
   arr[i].a = -100;
   arr[i].c = 5;
   arr[i].a += -100;
   emit(arr[1].a);
   arr[2] = arr[1];
   emit(arr[2].a);
   pt l;
   l.a = -9;
   l.b = 7;
   l.c = -1;
   emit(l.a + l.c);
   emit(l.b);
}
)EOS";
static const char s_large_frame_pointer_store[] = R"EOS(// a char * local stored in a large frame (a1 + 184): its address was an addi past 127, refused by the assembler
external void emit(int v);
char *colors[] = {"red", "green", "blue"};
int length(char *s) { int n = 0; while (s[n] != 0) n++; return n; }
void main()
{
   int v0 = 0;
   int v1 = 1;
   int v2 = 2;
   int v3 = 3;
   int v4 = 4;
   int v5 = 5;
   int v6 = 6;
   int v7 = 7;
   int v8 = 8;
   int v9 = 9;
   int v10 = 10;
   int v11 = 11;
   int v12 = 12;
   int v13 = 13;
   int v14 = 14;
   int v15 = 15;
   int v16 = 16;
   int v17 = 17;
   int v18 = 18;
   int v19 = 19;
   int v20 = 20;
   int v21 = 21;
   int v22 = 22;
   int v23 = 23;
   int v24 = 24;
   int v25 = 25;
   int v26 = 26;
   int v27 = 27;
   int v28 = 28;
   int v29 = 29;
   int shortest = 100;
   for (int i = 0; i < 3; i++)
   {
      char *c = colors[i];
      emit(c[0]);
      if (length(c) < shortest)
         shortest = length(c);
   }
   emit(shortest + v29);
   for (c2 in colors)
      emit(length(c2) + v28);
}
)EOS";
static const char s_local_arrays_same_name[] = R"EOS(// local arrays of one name in two functions
external void emit(int v);
int t[3];
int u[2];
int f(int k) { int t[4];
int loc[2] = {k, 3};
t[0] = k;
t[3] = k * 2;
int s = 0;
for (int i = 0;
i < 4;
i++) { if (i == 0 || i == 3) s += t[i];
} return s + loc[0] + loc[1];
} int g(int k) { int loc[] = {1, 2, 3};
loc[1] += k;
t[2] = 50;
{ int t[2] = {8, 9};
t[1]++;
loc[0] += t[1];
{ int t = 5;
t++;
loc[0] += t;
} loc[2] += t[0];
} return loc[0] * 100 + loc[1] * 10 + loc[2] + t[2];
}
void main()
{
   t[0] = 7;
   t[2] = 1;
   emit(f(5));
   emit(t[0]);
   emit(g(1));
   emit(t[2]);
   uint8_t loc[3] = {200, 100, 50};
   loc[0] += 60;
   emit(loc[0]);
   emit(loc[2]);
   for (int t = 0;
   t < 2;
   t++) emit(t);
   int t[2] = {4, 5};
   emit(t[0] + t[1]);
   t[0]++;
   t[1] *= 3;
   emit(t[0] + t[1]);
   if (t[0]) { int loc[1] = {6};
   emit(loc[0] + t[0]);
   }
   emit(loc[1]);
   emit(f(2));
}
)EOS";
static const char s_local_initializers[] = R"EOS(// int k[3] = {...} and structures in a function
external void emit(int v);
int f(int k) { return k * 2;
} struct pt { int x;
uint8_t y;
float z;
};
int sum(int n) { int t[4] = {1, 2, 3, 4};
t[0] = t[0] + n;
int s = 0;
for (int i = 0;
i < 4;
i++) s += t[i];
t[3] = 100;
return s;
} int len(char *s) { int n = 0;
while (s[n] != 0) n++;
return n;
}
void main()
{
   int v = 3;
   int k[3] = {1, v, f(v) + 1};
   emit(k[0]);
   emit(k[1]);
   emit(k[2]);
   int m[] = {10, 20, 30, 40,};
   emit(m[3]);
   int z[40] = {5};
   int s = 0;
   for (int i = 0;
   i < 40;
   i++) s += z[i];
   emit(s);
   int e[6] = {};
   for (int i = 0;
   i < 6;
   i++) e[i] += i;
   emit(e[5]);
   uint8_t b[4] = {250, 300 - 45, 0x1F};
   emit(b[0] + b[1] + b[2] + b[3]);
   float fl[2] = {1.5, -2.25};
   emit((int)(fl[0] * 4));
   emit((int)(fl[1] * 4));
   int g[2][3] = {{1, 2, 3}, {4, 5, 6}};
   emit(g[1][0] * 10 + g[0][2]);
   int h[3][2] = {{1}, {2, 3}};
   emit(h[0][1]);
   emit(h[1][0]);
   emit(h[1][1]);
   emit(h[2][1]);
   int w[2][2] = {1, 2, 3, 4};
   emit(w[1][0]);
   s_int si[3] = {-1, -300, 7};
   emit(si[0] + si[1]);
   int8_t i8[3] = {-1, 100, -128};
   emit(i8[2]);
   pt p = {1, 2, 2.5};
   emit(p.x + p.y);
   emit((int)(p.z * 2));
   pt q = {7};
   emit(q.x);
   emit(q.y);
   pt a[3] = {{1, 2, 0.5}, {v, 4}};
   emit(a[1].x + a[1].y);
   emit(a[0].y);
   emit(a[2].x);
   emit(sum(1));
   emit(sum(10));
   for (int r = 0;
   r < 2;
   r++) { int t[2] = {r, r * 5};
   emit(t[1]);
   t[1] = 99;
   }
   char *n[2] = {"abc", "de"};
   emit(len(n[0]));
   emit(len(n[1]));
   int c1[2] = {v > 2 ? 4 : 5, 6};
   emit(c1[0]);
   bool fg[3] = {1, 0, v == 3};
   emit(fg[0] + fg[1] * 2 + fg[2] * 4);
   int o[2] = {-5, ~v};
   emit(o[0]);
   emit(o[1]);
   uint32_t u[2] = {4000000000, 1};
   emit(u[0] > 7);
   int nested[1 + 2] = {k[1], m[k[0]], g[1][2]};
   emit(nested[0] + nested[1] + nested[2]);
}
)EOS";
static const char s_logical_and_or[] = R"EOS(// 4 && 2 was 0 (computed as &), a || b gave the bits
external void emit(int v);
int g;
float fl;
uint8_t arr[3];
bool bb;
int cnt;
int hit(int v){ cnt = cnt + 1;
return v;
}
void main()
{
   int a=4;
   int c=2;
   int z=0;
   g=8;
   fl=0.5;
   arr[1]=4;
   emit(a && c);
   emit(a && z);
   emit(z || c);
   emit(z || z);
   emit(a || c);
   emit(a && c && g);
   emit((a && c) + 1);
   emit((a || z) * 5);
 if (a && c) emit(1);
   if (a && z) emit(2);
   if (z || c) emit(3);
   if (!z && a) emit(4);
   if (!a || !z) emit(5);
   if (a && !z && c > 1) emit(6);
   if ((a || z) && (z || c)) emit(7);
   if (fl && a) emit(8);
   if (arr[1] && a > 3) emit(9);
   if (a > 3 && arr[2 - 1]) emit(10);
 int n = 0;
   while (n < 5 && a) { n++;
   a = a - 1;
   }
   emit(n);
   a = 4;
   for (int i = 0;
   a && i < 10;
   i++) { a--;
   emit(i);
   }
   a = 4;
 bool b = a && c;
   emit(b);
   bb = c || z;
   emit(bb);
   if (bb && a) emit(11);
   int t = (a && c) ? 5 : 6;
   emit(t);
   t = a && z ? 5 : 6;
   emit(t);
   emit(a && c == 2);
   emit((a & 4) && (c & 2));
   if ((a & 4) && (c & 1)) emit(99);
   emit(a == 4 && c == 2);
   emit((a == 4 || z) && c);
 cnt = 0;
   if (z && hit(1)) emit(50);
   if (a && hit(2) && hit(4)) emit(51);
   emit(cnt);
}
)EOS";
static const char s_long_branch[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0, int p1, int p2)
{
   for (int i1 = 0; i1 < 2; i1++)
   {
      M[ix((1 % dv((nn(1) % dv(1)))), 1), 1] = 1;
   }
   return 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   f0(1, 1, 1);
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_long_if_equality[] = R"EOS(// An if with == or != against a constant and a long body (the far-branch form) ran its body exactly when the condition was false.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
int A[8];
int a;
void main()
{
   a = 3;
   if (a != 1)
   {
      A[0] = A[3] + ext1(0) * 2;
      A[1] = A[4] + ext1(1) * 3;
      A[2] = A[5] + ext1(2) * 4;
      A[3] = A[6] + ext1(3) * 5;
      A[4] = A[7] + ext1(4) * 6;
      A[5] = A[0] + ext1(5) * 7;
      A[6] = A[1] + ext1(6) * 8;
      A[7] = A[2] + ext1(7) * 9;
      A[0] = A[3] + ext1(8) * 10;
      A[1] = A[4] + ext1(9) * 11;
      emit(1);
   }
   if (a == 1)
   {
      A[0] = A[3] + ext1(0) * 2;
      A[1] = A[4] + ext1(1) * 3;
      A[2] = A[5] + ext1(2) * 4;
      A[3] = A[6] + ext1(3) * 5;
      A[4] = A[7] + ext1(4) * 6;
      A[5] = A[0] + ext1(5) * 7;
      A[6] = A[1] + ext1(6) * 8;
      A[7] = A[2] + ext1(7) * 9;
      A[0] = A[3] + ext1(8) * 10;
      A[1] = A[4] + ext1(9) * 11;
      emit(2);
   }
   if (a == 3)
   {
      A[0] = A[3] + ext1(0) * 2;
      A[1] = A[4] + ext1(1) * 3;
      A[2] = A[5] + ext1(2) * 4;
      A[3] = A[6] + ext1(3) * 5;
      A[4] = A[7] + ext1(4) * 6;
      A[5] = A[0] + ext1(5) * 7;
      A[6] = A[1] + ext1(6) * 8;
      A[7] = A[2] + ext1(7) * 9;
      A[0] = A[3] + ext1(8) * 10;
      A[1] = A[4] + ext1(9) * 11;
      emit(3);
   }
   for (int i = 0; i < 8; i++)
      emit(A[i]);
}
)EOS";
static const char s_loop_equality_condition[] = R"EOS(// A for loop whose condition is != or == against a constant looped while it was false.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
void main()
{
   for (int i = 0; i != 5; i++)
      emit(i);
   int n = 0;
   for (int j = 0; j == 0; j++)
      n = n + 1;
   emit(n);
}
)EOS";
static const char s_many_literals[] = R"EOS(// More than 16 literal-pool constants: the harness used to drop every initialized-data record past the 16th, so they read back 0.
external void emit(int v);
int h(int v)
{
   return v + 100000 + 100007 + 100014 + 100021 + 100028 + 100035 + 100042 + 100049 + 100056 + 100063 + 100070 + 100077 + 100084 + 100091 + 100098 + 100105 + 100112 + 100119 + 100126 + 100133 + 100140 + 100147 + 100154 + 100161 + 100168 + 100175 + 100182 + 100189 + 100196 + 100203 + 100210 + 100217 + 100224 + 100231 + 100238 + 100245 + 100252 + 100259 + 100266 + 100273;
}
void main()
{
   emit(h(1));
   emit(186516);
}
)EOS";
static const char s_method_results[] = R"EOS(// a method's returned value, in every kind of expression: the caller read an empty node left in front of the call
external void emit(int v);

struct S0 {int x; int f(int a) { return x+a; } };
S0 s_0[3];
S0 g_0;
void t0()
{
   s_0[1].x=5; g_0.x=1; if (s_0[1].f(2) > 6) emit(1); else emit(2); int i=1; while (s_0[i].f(i) < 8) { s_0[i].x++;
   emit(s_0[i].x); } emit(g_0.f(1) + s_0[1].f(2)*3);
   emit(3 - g_0.f(2));
   emit(-g_0.f(4)); if (g_0.f(0) == 1 && s_0[1].f(0) > 3) emit(9);
}

struct S1 {int x; int f(int a) { return x+a; } int h(int a, int b) { return x*a+b; } };
S1 s_1[3];
S1 g_1;
void t1()
{
   s_1[1].x=5; g_1.x=3;
   emit(g_1.f(s_1[1].f(2)));
   emit(g_1.h(g_1.f(1), s_1[1].h(2, g_1.f(3))));
   emit(s_1[g_1.f(-2)].f(1));
   emit(g_1.f(1)*g_1.f(2)-g_1.f(3));
}

struct S2 {int x; int f(int a_2) { return x+a_2; } };
S2 g_2;
int a_2[10];
void t2()
{
   g_2.x=3; a_2[g_2.f(1)] = 7;
   emit(a_2[4]); a_2[2]=g_2.f(5);
   emit(a_2[2]); a_2[g_2.f(0)] += g_2.f(2);
   emit(a_2[3]);
   emit(a_2[g_2.f(1)]);
}

struct S3 {int x; int f(int a) { return x+a; } };
void t3()
{
   S3 g; g.x=3;
   emit(g.f(1)); int r = g.f(2) + 1;
   emit(r); S3 k; k.x=10; r = k.f(g.f(1));
   emit(r); r += g.f(1);
   emit(r);
}

struct S4 {int x; int f(int a) { return x+a; } };
S4 g_4;
int t_4(int a) { return g_4.f(a); }
int u_4(int a) { return g_4.f(a) + g_4.f(1); }
void t4()
{
   g_4.x=3;
   emit(t_4(4));
   emit(u_4(4));
}

struct S5 {int x; int f(int a) { return x+a; } };
S5 g_5;
void t5()
{
   g_5.x=3; int r = g_5.f(1) > 3 ? g_5.f(10) : g_5.f(20);
   emit(r);
   emit(g_5.f(1) > 4 ? g_5.f(10) : g_5.f(20));
}

struct S6 {int x; int f(int a) { return x+a; } };
S6 g_6;
void t6()
{
   g_6.x=3; switch (g_6.f(1)) { case 4: emit(44); break; default: emit(0); } for (int i = g_6.f(0); i < g_6.f(3); i += g_6.f(-2)) emit(i);
}

struct S7 {float x; float f(float a) { return x*a; } bool big() { return x > 2.0; } };
S7 s_7[2];
S7 g_7;
void t7()
{
   g_7.x=1.5; s_7[1].x=4.0; float r = g_7.f(2.0) + s_7[1].f(0.5);
   emit((int)(r*10.0)); if (s_7[1].f(2.0) > 7.5) emit(1); if (g_7.big()) emit(2); else emit(3); if (!g_7.big()) emit(5); if (s_7[1].big()) emit(4); bool b = s_7[1].big();
   emit(b);
   emit((int)(g_7.f(g_7.f(2.0))*10.0)); r = -g_7.f(2.0);
   emit((int)(r));
}

struct S8 {int x; void add(int a) { x = x+a; } int get() { return x; } void twice(int a) { add(a); add(a); } int sq() { return get()*get(); } };
S8 s_8[2];
S8 g_8;
void t8()
{
   g_8.add(3); s_8[1].add(5); s_8[1].add(g_8.get());
   emit(s_8[1].get());
   emit(s_8[0].get()); g_8.twice(2);
   emit(g_8.get());
   emit(g_8.sq());
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
   t7();
   t8();
}
)EOS";
static const char s_method_results_2[] = R"EOS(// a method's returned value, with loops, live temporaries, methods calling methods, an index that is a method call
external void emit(int v);

struct S0 {int x; int inc() { x = x+1; return x; } };
S0 g_0;
void t0()
{
   g_0.inc(); g_0.inc();
   emit(g_0.inc());
   emit(g_0.x);
}

struct S1 {int x; int f(int a) { return x+a; } };
S1 g_1;
void t1()
{
   g_1.x=3; int s=0; for (int i=0;i<5;i++) { int t = g_1.f(i); s += t * i; } emit(s);
}

struct S2 {int x; int f(int a, int b) { return x+a*b; } };
S2 g_2;
int id_2(int a) { return a; }
void t2()
{
   g_2.x=3; int a=1; int b=2;
   emit(a + b*(id_2(5) + g_2.f(a, b)*(id_2(2) + g_2.f(b, id_2(3)))));
}

struct S3 {int x; int dbl() { return x*2; } int quad() { return dbl()*2; } int mix(int a) { if (dbl() > a) return dbl() + a; return quad(); } };
S3 s_3[2];
void t3()
{
   s_3[1].x=3;
   emit(s_3[1].quad());
   emit(s_3[1].mix(2));
   emit(s_3[1].mix(100)); int i=1;
   emit(s_3[i].mix(5) - s_3[i].dbl());
}

struct S4 {int x; int f(int a) { return x+a; } };
S4 s_4[3];
S4 g_4;
void t4()
{
   g_4.x=3; s_4[1].x=5;
   emit(g_4.f(-2));
   emit(s_4[g_4.f(-2)].x); int k = g_4.f(-2);
   emit(s_4[k].f(1));emit(s_4[g_4.f(-2)].f(1));
}

struct S5 {int x; int f(int a) { return x+a; } };
S5 s_5[3];
int id_5(int a) { return a; }
void t5()
{
   s_5[1].x=5;
   emit(s_5[id_5(1)].x);
   emit(s_5[id_5(1)].f(1));
}

struct S6 {float x; float y; float z; float hit(float ox, float oy, float oz, float dx, float dy, float dz) { return x*100.0+y*10.0+z - ox*dx - oy*dy - oz*dz; } };
S6 s_6[2];
void t6()
{
   s_6[1].x=5.0; s_6[1].y=1.0; s_6[1].z=2.0;
   emit((int)(s_6[1].hit(1.0,2.0,3.0,4.0,5.0,6.0)*1000.0));
}

struct S7 {int x; int f(int a0,int a1,int a2,int a3,int a4,int a5) { return x+a0*1+a1*10+a2*100+a3*1000+a4*10000+a5*100000; } };
S7 s_7[2];
void t7()
{
   s_7[1].x=5;
   emit(s_7[1].f(1,2,3,4,5,6));
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
   t7();
}
)EOS";
static const char s_method_through_pointer[] = R"EOS(// p->f() and p[i].f(): `this` was the pointer's own address
external void emit(int v);

struct S0 {int x; int f(int a) { return x+a; } };
S0 s_0[2];
int t_0(S0 *p, int k) { return p->f(k) + p->x; }
void t0()
{
   s_0[1].x=4;
   emit(t_0(&s_0[1],2));
}

struct S1 {int x; int f(int a) { return x+a; } };
S1 s_1[2];
void t1()
{
   s_1[1].x=4; S1 *p; p = &s_1[1];
   emit(p->x);
   emit(p->f(3));
}

struct S2 {int x; void f(int a) { x = a; } };
S2 s_2[2];
void t_2(S2 *p) { p->f(9); }
void t2()
{
   t_2(&s_2[1]);
   emit(s_2[1].x); S2 *p; p = &s_2[0]; p->f(8);
   emit(s_2[0].x);
}

struct S3 {int x; int y; void set(int a, int b) { x=a; y=b; } int sum() { return x+y; } };
S3 s_3[4];
int tot_3(S3 *p, int n) { int t=0; for (int i=0;i<n;i++) { t += p[i].sum(); } return t; }
void fill_3(S3 *p, int n) { for (int i=0;i<n;i++) p[i].set(i, i*10); }
void t3()
{
   fill_3(s_3, 4);
   emit(tot_3(s_3,4));
   emit(tot_3(&s_3[2],2)); S3 *p; p = &s_3[1];
   emit(p->sum());
   emit(p[1].sum()); p->set(7,8);
   emit(s_3[1].x + s_3[1].y); if (p->sum() == 15) emit(1); int k=1;
   emit(p[k+1].sum()+p->sum()*2);
}

struct S4 {int x; int get() { return x; } };
S4 a_4[3];
int f_4(S4 *p) { return p->get() + p[1].get()*10; }
void t4()
{
   a_4[0].x=1; a_4[1].x=2; a_4[2].x=3;
   emit(f_4(a_4));
   emit(f_4(&a_4[1]));
}

struct S5 {uint8_t r; uint8_t g; uint8_t b; int get() { return r*100+g*10+b; } };
S5 a_5[3];
int f_5(S5 *p, int i) { return p[i].get(); }
void t5()
{
   a_5[1].r=1; a_5[1].g=2; a_5[1].b=3; a_5[2].b=9;
   emit(f_5(a_5,1));
   emit(f_5(a_5,2));
   emit(f_5(&a_5[1],0));
}

struct S6 {int x; int get() { return x; } };
S6 a_6[3];
S6 *gp_6;
void t6()
{
   a_6[1].x=5; a_6[2].x=6; gp_6 = &a_6[1];
   emit(gp_6->get());
   emit(gp_6[1].get()); int i=1;
   emit(gp_6[i].get());
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
}
)EOS";
static const char s_narrow_locals[] = R"EOS(// uint8_t, uint16_t, s_int, int8_t locals, parameters and casts keep their size
external void emit(int v);
uint8_t gb;
uint16_t gw;
int8_t gi;
int8_t ga[4];
int8_t gt[] = {-1, 100, -128, 127};
int f8(uint8_t k) { return k;
} int f16(int z, uint16_t k) { return k;
} int fs(s_int k) { return k;
} int fi(int8_t k) { return k + 1;
} int two(int8_t a, uint8_t b) { int8_t c = a + b;
return c;
} int id(int k) { return k;
} int8_t neg(int k) { int8_t r = -k;
return r;
}
void main()
{
   int big = 300;
   int nn = -7;
   uint8_t a = 250;
   a = a + 10;
   emit(a);
   a = big;
   emit(a);
   a = nn;
   emit(a);
   a++;
   emit(a);
   a = 255;
   a++;
   emit(a);
   a--;
   emit(a);
   a += 3;
   emit(a);
   a *= 100;
   emit(a);
   a <<= 3;
   emit(a);
   a = a >> 1;
   emit(a);
   a = ~a;
   emit(a);
   a = big & 255;
   emit(a);
   a = big % 7;
   emit(a);
   a = big / 2;
   emit(a);
   a = (big > 3);
   emit(a);
 uint16_t w = 65530;
   w = w + 10;
   emit(w);
   w--;
   w = w - 5;
   emit(w);
   w = 70000;
   emit(w);
   w = w * w;
   emit(w);
   s_int s = 32767;
   s = s + 1;
   emit(s);
   s = 40000;
   emit(s);
   s--;
   emit(s);
   s = -s;
   emit(s);
 int8_t i = 127;
   i = i + 1;
   emit(i);
   i = 200;
   emit(i);
   i--;
   emit(i);
   i = -5;
   emit(i);
   emit(i * 2);
   emit(i / 2);
   emit(i >> 1);
   i = i * 30;
   emit(i);
   i = big;
   emit(i);
   emit(i < 0);
   if (i > 50) emit(1);
   else emit(2);
   i = -128;
   i--;
   emit(i);
   emit(-i);
 gi = -3;
   emit(gi);
   gi = gi - 126;
   emit(gi);
   gi++;
   emit(gi);
   gi += 100;
   emit(gi);
   ga[1] = -7;
   emit(ga[1]);
   ga[2] = big;
   emit(ga[2]);
   ga[1] -= 3;
   emit(ga[1]);
   ga[1]--;
   emit(ga[1]);
   for (int k = 0;
   k < 4;
   k++) emit(gt[k]);
   int sum = 0;
   for (int k = 0;
   k < 4;
   k++) sum += gt[k] * (k + 1);
   emit(sum);
 emit(f8(big));
   emit(f8(300));
   emit(f8(nn));
   emit(f16(1, big * 300));
   emit(fs(40000));
   emit(fs(nn));
   emit(fi(200));
   emit(fi(nn));
   emit(two(100, 100));
   emit(two(id(-3), id(2)));
   emit(f16(id(1), 70000));
   emit(f8(id(2) + 255));
   emit(neg(5));
   emit(neg(200));
 emit((uint8_t)(big));
   emit((int8_t)(200));
   emit((uint16_t)(nn));
   emit((s_int)(40000));
   emit((int8_t)(big + nn));
   emit((uint8_t)(a) + 1);
 for (uint8_t q = 0;
   q < 4;
   q++) emit(q);
   for (uint8_t q = 250;
   q < 255;
   q++) emit(q);
   uint8_t lim = 3;
   for (uint8_t q = 0;
   q < lim;
   q++) emit(q);
   for (uint8_t q = 3;
   q > 0;
   q--) emit(q);
   int cnt = 0;
   for (uint8_t q = 200;
   q < big;
   q++) { cnt++;
   if (cnt > 100) { emit(q);
   break;
   }
   }
   for (int8_t q = -2;
   q <= 2;
   q++) emit(q);
   for (uint8_t q = 0;
   q < 10;
   q++) { q = q + 2;
   emit(q);
   }
 int8_t *p;
   p = ga;
   p[3] = -9;
   emit(p[3]);
   emit(ga[3]);
   emit(*p == ga[0]);
}
)EOS";
static const char s_negative_initializers[] = R"EOS(// negative values in global array initializers (int, uint8_t, float, signs and parentheses): they used to be stored as 0, so a direction table {0, -1, 0, 1} moved nowhere.
external void emit(int v);
int dxs[4] = {0, -1, 0, 1};
int dys[4] = {-1, 0, 1, 0};
int big[3] = {-300000, 300000, - 2};
int wrapped[2] = {-(3), +4};
uint8_t bytes[3] = {-1, 200, -56};
float f[3] = {-1.5, 2.25, -0.125};

void main()
{
   int x = 5;
   int y = 5;
   for (int d = 0; d < 4; d++)
   {
      x = x + dxs[d] * (d + 1);
      y = y + dys[d] * (d + 2);
      emit(x * 100 + y);
   }
   for (int i = 0; i < 3; i++)
      emit(big[i]);
   emit(wrapped[0]);
   emit(wrapped[1]);
   for (int i = 0; i < 3; i++)
      emit(bytes[i]);
   for (int i = 0; i < 3; i++)
      emit((int)(f[i] * 1000));
}
)EOS";
static const char s_nested_call_a10_temp[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0()
{
   return 1;
}

int f1()
{
   return 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   int l1 = 1;
   for (int i2 = 0; i2 <= 2; i2++)
   {
      emit(l1);
      l1 += M[1, ix(((1 % dv(1)) / dv((1 % (0 - (dv(1) + 1))))), 4)];
   }
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_nested_call_a10_temp_11082[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0)
{
   int l1 = B[2];
   l1 += (nn(g0) % dv(M[ix(M[1, 0], 3), 2]));
   if (g2 == M[0, ix(768, 4)])
   {
      int l2 = g2;
   }
   l1 = p0;
   return (nn(N[0, ix(A[ix(g2, 8)], 5)]) % (0 - (dv(p0) + 1)));
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   int l1 = ((g0 + (nn(16) % dv(432))) + A[3]);
   emit((l1 - (0 - 219)));
   l1 += (((l1 == 1475 ? 5 : (0 - 130)) % dv((nn(g1) % dv(l1)))) - (g0 - (nn(l1) % (0 - (dv(l1) + 1)))));
   l1 -= g0;
   emit(((f0((0 - 91)) + A[3]) - (g2 - (l1 + 4))));
   for (int i2 = 0; i2 <= 4; i2++)
   {
      l1 = (((i2 < 4 ? 6 : l1) * (i2 / dv(l1))) % (0 - (dv(2) + 1)));
      emit(g0);
   }
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_nested_call_arguments[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0, int p1)
{
   return (p0 - p1);
}

int f1(int p0, int p1, int p2)
{
   return ((p0 * 100) + ((p1 * 10) + p2));
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   emit(f0(f0(5, 1), 8));
   emit(f1(f0(f1(1, f0(9, 2), 3), 5), f0(8, 1), 7));
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_number_literals[] = R"EOS(// 0b101 read as 0; character literals; ~x was ignored
external void emit(int v);
uint8_t g[2];
uint32_t u;
void main()
{
   { int a=0b101;
   emit(a);
   emit(0b11110000);
   emit(-0b11);
   emit(0b1 + 0b10);
   }
   { int c='a';
   emit(c);
   emit('\n');
   emit('0' + 3);
   emit('\\');
   emit('\'');
   emit(' ');
   if (c == 'a') emit(1);
   switch (c) { case 'b': emit(2);
   break;
   case 'a': emit(3);
   break;
   }
   }
   { int a=5;
   emit(~a);
   emit(~5);
   emit(~0);
   emit(255 & ~a);
   emit((a & ~4) | 16);
   emit(~a + 1);
   emit(~(a + 2));
   g[0] = ~a;
   emit(g[0]);
   u = ~a;
   emit((int)(u >> 4));
   emit(~g[0] & 15);
   emit(~~a);
   emit(-~a);
   }
}
)EOS";
static const char s_pointer_arithmetic[] = R"EOS(// pointers read as values and moved by whole elements: a local copy of a global pointer (it held the global's own address), p + n / n + p / p - n / p += n / p - q in elements (they moved by bytes), for uint8_t/uint16_t/int/float/struct pointers and arrays
external void emit(int v);
uint16_t buf[8];
uint8_t bytes[8];
int ints[6];
float fl[4];
struct pt
{
   int x;
   uint8_t c;
};
pt pts[4];
uint16_t *gp;
int *gi;
pt *gs;
char *word = "pointer";

int sum3(uint16_t *p)
{
   return p[0] + p[1] + p[2];
}

uint16_t *advance(uint16_t *p, int n)
{
   return p + n;
}

int sumBytes(uint8_t *p, int n)
{
   int s = 0;
   for (int i = 0; i < n; i++)
      s = s + p[i];
   return s;
}

void main()
{
   for (int i = 0; i < 8; i++)
   {
      buf[i] = 100 + i;
      bytes[i] = 10 + i;
   }
   for (int i = 0; i < 6; i++)
      ints[i] = 1000 * i;
   for (int i = 0; i < 4; i++)
   {
      fl[i] = i * 1.5;
      pts[i].x = 50 + i;
      pts[i].c = 200 + i;
   }
   gp = buf;
   gi = ints;
   gs = pts;

   uint16_t *d = gp;
   emit(d[2]);
   d[3] = 77;
   emit(buf[3]);
   uint16_t *p = gp + 2;
   emit(p[0]);
   p = p + 1;
   emit(p[0]);
   p = p - 2;
   emit(p[0]);
   p += 3;
   emit(p[0]);
   p -= 1;
   emit(p[0]);
   p++;
   emit(p[0]);
   emit(p - gp);
   emit(gp + 5 - p);
   p = 1 + gp;
   emit(p[0]);
   p = gp + 1 + 1;
   emit(p[0]);
   int k = 4;
   p = gp + k;
   emit(p[0]);
   p = buf + 6;
   emit(p[0]);
   gp = gp + 1;
   emit(gp[0]);
   gp = buf;

   int *q = gi + 3;
   emit(q[0]);
   emit(q - gi);
   float *f = fl + 2;
   emit(f[0] * 10);
   uint8_t *b = bytes + 5;
   emit(b[0]);
   emit(sumBytes(bytes + 2, 3));
   emit(sumBytes(b, 2));

   pt *s;
   s = gs + 2;
   emit(s[0].x);
   emit(s[0].c);
   s = s + 1;
   emit(s[0].x);
   emit(s - gs);
   emit(gs[2].x);

   emit(sum3(gp));
   emit(sum3(gp + 4));
   uint16_t *a = advance(gp, 5);
   emit(a[0]);
   emit(advance(buf, 2) - buf);

   char *w = word + 3;
   emit(w[0]);
   emit(w[1]);
}
)EOS";
static const char s_promoted_local_call_argument[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0)
{
   return 1;
}

int f1(int p0, int p1)
{
   return 1;
}

int f2(int p0, int p1, int p2, int p3, int p4)
{
   p4 += nn(nn(p3));
   return p4;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   int l8 = ext1(1);
   int l9 = 1;
   N[ix((l8 / dv(f2(l9, l9, g2, 1867, 959))), 4), 1] = 1;
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_promoted_locals_across_calls[] = R"EOS(// Locals kept in registers by promoteFrameSlots(): float locals in f3..f12 saved/restored around every call (script calls, host calls, ___div) inside loops, int locals in a4..a7 across calls and recursion, more float locals than free registers, carry()'s m and k read only in an inner loop before the calls (only the save around each call keeps them, wobble() overwrites f3/f4), a float passed to a function -- results against a C model.
external void emit(int v);

float scale(float v, int k)
{
   float a = v * 2;
   float b = a / k;
   return b + 0.5;
}

int depth(int n, int acc)
{
   int x = n * 3;
   int y = acc + x;
   if (n == 0)
      return y;
   int r = depth(n - 1, y);
   return r + x - y;
}

float wobble(float v)
{
   float a = v;
   float b = 0.5;
   for (int i = 0; i < 4; i++)
      a = a * b + 1;
   return a;
}

float carry(int n)
{
   float m = 1.25;
   float k = 0.5;
   float r = 0;
   for (int i = 0; i < n; i++)
   {
      for (int j = 0; j < 4; j++)
         r = r * k + m;
      r = r + wobble(r);
      emit((int)(r * 1000));
   }
   return r;
}

void main()
{
   float p = 1.5;
   float q = -2.25;
   float r = 0;
   float s = 0.75;
   float t = 3;
   float u = 0;
   float v = 10;
   float w = -1;
   float x = 0.125;
   float y = 7;
   float z = 0;
   float m = 1.25;
   int count = 0;
   int total = 0;
   for (int i = 1; i < 12; i++)
   {
      r = p * q * m + s * m - m * m + m;
      u = scale(r, i);
      emit((int)(u * 1000));
      z = r / i + t;
      p = p + 0.25;
      q = q - z / 8;
      emit((int)(q * 1000));
      v = v / 2 + w * x;
      y = y - v;
      count++;
      total = total + depth(i % 4, count);
      emit(total);
      emit((int)((p + q + r + s + t + u + v + w + x + y + z) * 100));
   }
   emit(count);
   emit((int)(carry(5) * 1000));
}
)EOS";
static const char s_signed_modulo[] = R"EOS(// `%` was always unsigned: -7 % 3 gave 0 instead of -1.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
int a;
int b;
void main()
{
   a = 0 - 7;
   b = 3;
   emit(a % b);
   emit(7 % (0 - 3));
   emit((0 - 7) % (0 - 3));
   emit(a / b);
}
)EOS";
static const char s_signed_shift_right[] = R"EOS(// >> on a negative int keeps the sign, as in C (-54 >> 1 is -27, it gave 2147483621); uint32_t still shifts in zeros.
external void emit(int v);
int g[4] = {-54, 54, -1, -1000000};
uint32_t ug;
int gi;

int half(int v)
{
   return v >> 1;
}

void main()
{
   int m = -54;
   int n = 3;
   emit(m >> 1);
   int r = m >> 2;
   emit(r);
   emit(m >> n);
   emit((m - 10) >> 2);
   emit((m * 3) >> 3);
   emit(half(-7));
   emit(g[0] >> 1);
   emit(g[3] >> 10);
   emit(g[2] >> 31);
   emit((g[3] >> 4) & 255);
   gi = -100;
   gi = gi >> 2;
   emit(gi);
   if ((m >> 1) < 0)
      emit(1);
   emit(54 >> 2);
   uint32_t u = 4000000000;
   emit(u >> 4);
   emit((u + 1) >> 8);
   ug = 3000000000;
   ug = ug >> 1;
   emit(ug);
   emit((ug * 2) >> 28);
   uint8_t b = 200;
   emit(b >> 3);
   uint16_t w = 60000;
   emit(w >> 4);
   int s = 0;
   for (int i = -8; i < 8; i++)
      s = s * 3 + (i >> 1);
   emit(s);
}
)EOS";
static const char s_six_args_calls_in_args[] = R"EOS(// An argument kept in a15 across a call made for another argument was not saved: calls were not seen as reading their argument registers.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
int f(int a, int b, int c, int d, int e, int g)
{
   return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * g;
}
void main()
{
   emit(f(ext1(1), 2, 3, 4, f(1, 1, 1, 1, 1, ext1(2)), ext2(5, 1)));
}
)EOS";
static const char s_six_args_live_temp[] = R"EOS(// A temporary in a15 (y) was overwritten by the sixth argument of a call in the same expression.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
int f(int a, int b, int c, int d, int e, int g)
{
   return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * g;
}
int y;
void main()
{
   y = 1000;
   emit(y + f(1, 2, 3, 4, 5, 6));
}
)EOS";
static const char s_six_args_nested[] = R"EOS(// A six-argument call nested in another overwrote the outer call's arguments held in a14/a15.
external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);
int f(int a, int b, int c, int d, int e, int g)
{
   return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * g;
}
void main()
{
   emit(f(f(1, 2, 3, 4, 5, 6), 7, 8, 9, 10, 11));
}
)EOS";
static const char s_stack_parameters[] = R"EOS(// parameters past the sixth: a float one was lost, narrow ones read at the wrong place, nested calls overwrote them
external void emit(int v);

float f_0(float a0,float a1,float a2,float a3,float a4,float a5,float a6) { return a0*1.0+a1*2.0+a2*3.0+a3*4.0+a4*5.0+a5*6.0+a6*7.0; }
void t0()
{
   emit((int)(f_0(1.0,2.0,3.0,4.0,5.0,6.0,7.0)));
}

int f_1(int a0,int a1,int a2,int a3,int a4,int a5,int a6,int a7) { return a0*1+a1*10+a2*100+a3*1000+a4*10000+a5*100000+a6*1000000+a7*10000000; }
void t1()
{
   emit(f_1(1,2,3,4,5,6,7,8));
}

struct S2 {float x; float m;};
S2 b_2[5];
void set_2(int i, float x, float y, float z, float vx, float vy, float vz, float m) { b_2[i].x = x+y+z+vx+vy+vz; b_2[i].m = m; }
void t2()
{
   set_2(1,1.0,2.0,3.0,4.0,5.0,6.0,7.5);
   emit((int)(b_2[1].x));
   emit((int)(b_2[1].m*10.0));
}

float f_3(float a0,float a1,float a2,float a3,float a4,float a5,float a6,float a7) { float s = 0; for (int i=0;i<3;i++) s += a6*a7 + a0; a7 = 2.0; return s*a7+a1-a2+a3-a4+a5; }
void t3()
{
   emit((int)(f_3(1.0,2.0,3.0,4.0,5.0,6.0,7.0,8.0)*10.0));
}

float f_4(int a0,float a1,int a2,float a3,int a4,float a5,int a6,float a7,int a8) { return a0+a1*2.0+a2*3+a3*4.0+a4*5+a5*6.0+a6*7+a7*8.0+a8*9; }
void t4()
{
   emit((int)(f_4(1,2.0,3,4.0,5,6.0,7,8.0,9)));
}

float f_5(float a0,float a1,float a2,float a3,float a4,float a5,float a6,float a7) { return a0+a1*2.0+a2*3.0+a3*4.0+a4*5.0+a5*6.0+a6*7.0+a7*8.0; }
void t5()
{
   emit((int)(f_5(f_5(1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0),2.0,f_5(1.0,0.0,0.0,0.0,0.0,0.0,0.0,1.0),4.0,5.0,6.0,7.0,8.0)));
}

struct S6 {float x; float f(float a0,float a1,float a2,float a3,float a4,float a5,float a6) { return x+a0+a1*2.0+a2*3.0+a3*4.0+a4*5.0+a5*6.0+a6*7.0; } int g(int a0,int a1,int a2,int a3,int a4,int a5,int a6) { return a0+a1*2+a2*3+a3*4+a4*5+a5*6+a6*7; }};
S6 k_6;
void t6()
{
   k_6.x=100.0;
   emit((int)(k_6.f(1.0,2.0,3.0,4.0,5.0,6.0,7.0)));
   emit(k_6.g(1,2,3,4,5,6,7));
}

int f_7(int a0,int a1,int a2,int a3,int a4,int a5,int a6,int a7) { return a0+a1*2+a2*3+a3*4+a4*5+a5*6+a6*7+a7*8; }
void t7()
{
   emit(f_7(f_7(1,1,1,1,1,1,1,1),2,f_7(1,0,0,0,0,0,0,1),4,5,6,7,8));
   emit(f_7(1,2,3,4,5,6,f_7(1,2,3,4,5,6,7,8),f_7(8,7,6,5,4,3,2,1)));
}

int a_8[3];
int f_8(int a0,int a1,int a2,int a3,int a4,int a5,int *p,int a7) { return p[1]+a7; }
void t8()
{
   a_8[1]=42;
   emit(f_8(1,2,3,4,5,6,a_8,8));
}

int8_t a_9[3];
int f_9(int a0,int a1,int a2,int a3,int a4,int a5,uint8_t u,int8_t s) { return u+s; }
void t9()
{
   a_9[1]=42;
   emit(f_9(1,2,3,4,5,6,300,200));
}

float acc_10(int n, float a, float b, float c, float d, float e, float f, float g, int m) { float s = 0; for (int i=0;i<n;i++) { if ((i & 1) == 0) s += f*g; else s -= a; g += 1.0; m--; } return s + b*c + d - e + m; }
void t10()
{
   float t=0; for (int k=0;k<4;k++) t += acc_10(k+2, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, k);
   emit((int)(t));
}

int id_11(int x) { return x; }
float fid_11(float x) { return x; }
float h_11(float a, float b, float c, float d, float e, float f, float g, float k) { float s = fid_11(g) + id_11(3); s += fid_11(k)*g; return s + fid_11(a)*b + g - k; }
void t11()
{
   emit((int)(h_11(1.0,2.0,3.0,4.0,5.0,6.0,fid_11(7.0),fid_11(8.0))));
   emit((int)(h_11(fid_11(1.0),2.0,3.0,id_11(4),5.0,6.0,h_11(1.0,1.0,1.0,1.0,1.0,1.0,2.0,3.0),8.0)));
}

int t_12(int a, int b, int c, int d, int e, int f, int g, int h) { int s=0; for (int i=0;i<3;i++) s += a+g; return s+h; }
void t12()
{
   emit(t_12(1,2,3,4,5,6,7,8));
}

int t_13(int a, int b, int c, int d, int e, int f, int g, int h) { g = g + 1; h += g; a += h; return a*g; }
void t13()
{
   emit(t_13(1,2,3,4,5,6,7,8));
}

int t_14(uint8_t a, int8_t b, uint16_t c, s_int d, int e, uint32_t f, uint8_t g, s_int h, int8_t i, uint16_t j, float k, int l) { return a+b+c+d+e+f+g*3+h*5+i*7+j*11+(int)(k)*13+l*17; }
void t14()
{
   emit(t_14(1,-2,3,-4,5,6,7,-8,-9,60000,11.0,12));
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
   t7();
   t8();
   t9();
   t10();
   t11();
   t12();
   t13();
   t14();
}
)EOS";
static const char s_store_invalidates_reload[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

int f0(int p0)
{
   return 1;
}

int f1(int p0, int p1, int p2, int p3, int p4)
{
   return 1;
}

int f2(int p0)
{
   return 1;
}

int f3(int p0, int p1)
{
   return 1;
}

int f4(int p0, int p1)
{
   return 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   if (1 <= 1)
   {
      if ((1 != 1) || (1 > 1))
      {
      }
      else
         for (int i2 = 0; i2 <= 0; i2++)
         {
            int l3 = 1;
         }
   }
   else if (1 == 1)
   {
   }
   else if ((1 >= 1) || ((1 != 1) && (1 != 1)))
   {
   }
   else if (((1 != 1) || (1 == 1)) || (1 >= 1))
   {
      int l11 = 1;
   }
   int l13 = 1;
   l13 -= l13;
   A[1] = (1 * l13);
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_string_arrays[] = R"EOS(// char *names[] = {"red", ...}: an array of pointers (it used to be an array of char), stored at load, for (s in names), a char passed as a number
external void emit(int v);
char *names[] = {"red", "green", "blue"};
char *more[4];
int len(char *s)
{
   int n = 0;
   while (s[n] != 0)
      n++;
   return n;
}
void main()
{
   more[0] = "abc";
   more[3] = names[2];
   for (int i = 0; i < 3; i++)
      emit(len(names[i]));
   char *t = names[1];
   emit(t[0]);
   emit(t[4]);
   char *m = more[0];
   emit(m[1]);
   emit(len(more[3]));
   for (s in names)
      emit(s[0]);
   for (char *s : names) { emit(len(s) * 10); }
}
)EOS";
static const char s_string_escapes[] = R"EOS(// A string's escapes: \" did not end the string but the compile ("invalid character |92|"), and only \n was decoded; now \" \\ \t \r \e as in C and in a character literal, an unknown one kept as written.
external void emit(int v);
char *s = "a\"b\\c\td\re";
char *k = "q\zq";
char *n = "x\ny";

int length(char *p)
{
   int i = 0;
   while (p[i] != 0)
   {
      i++;
   }
   return i;
}

void main()
{
   for (int i = 0; i < length(s); i++)
   {
      emit(s[i]);
   }
   emit(length(s));
   emit(length(k));
   emit(k[1]);
   emit(k[2]);
   emit(length(n));
   emit(n[1]);
   emit(n[2]);
   char *e = "\e[0m";
   emit(e[0]);
   emit(length(e));
}
)EOS";
static const char s_string_struct_fields[] = R"EOS(// char * struct fields: strings in a struct array's initializer and in a single struct's, assigned, passed as char *, through for (i in shop)
external void emit(int v);
struct item
{
   char *name;
   int price;
   uint8_t stock;
};
item shop[] = {{"apple", 3, 10}, {"kiwi", 25, 0}, {"melon", 120, 2}};
item spare[2];
item best = {"plum", 4, 9};
int len(char *s)
{
   int n = 0;
   while (s[n] != 0)
      n++;
   return n;
}
void main()
{
   spare[1].name = "fig";
   spare[1].price = 7;
   for (i in shop)
   {
      char *n = i.name;
      emit(len(n));
      emit(n[0]);
      emit(i.price + i.stock);
   }
   char *f = spare[1].name;
   emit(f[1]);
   emit(len(shop[2].name));
   for (i in shop)
      if (i.stock == 0)
         i.name = "sold out";
   for (i in shop)
      emit(len(i.name) * 100);
   emit(len(best.name));
   emit(best.price * 10 + best.stock);
   char *k = shop[1].name;
   emit(len(k));
}
)EOS";
static const char s_struct_member_increment[] = R"EOS(// ++/-- on an int struct member inside a method stepped by 4 (the member
// is read through `this`, marked like a pointer), so hits counted 4 per ++.
external void emit(int v);
struct counter
{
   int hits;
   int down;
   void bump()
   {
      hits++;
      down--;
   }
   counter()
   {
      hits = 0;
      down = 100;
   }
};
counter cs[2];
void main()
{
   cs[0].bump();
   cs[0].bump();
   cs[1].bump();
   emit(cs[0].hits);
   emit(cs[0].down);
   emit(cs[1].hits);
}
)EOS";
static const char s_switch_braced_bodies_and_blocks[] = R"EOS(// switch with braced case bodies declaring their own locals, and a bare { } block.
external void emit(int v);
int h(int v)
{
   int x = 1;
   switch (v)
   {
   case 1:
   {
      int t = v * 7;
      x = t + 1;
      break;
   }
   case 2:
   {
      int t = 100;
      {
         int u = t + v;
         x = u;
      }
      break;
   }
   default:
   {
      int t = -1;
      x = t;
   }
   }
   return x;
}
void main()
{
   for (int v = 0; v < 4; v++)
      emit(h(v));
   int a = 5;
   {
      int a2 = a * 2;
      a = a2 + 1;
   }
   emit(a);
}
)EOS";
static const char s_switch_break_continue_in_loop[] = R"EOS(// switch in loops: break leaves the switch, continue goes to the enclosing loop.
external void emit(int v);
void main()
{
   int sum = 0;
   for (int i = 0; i < 12; i++)
   {
      switch (i % 4)
      {
      case 0:
         continue;
      case 1:
         sum = sum + 1;
         break;
      case 2:
         if (i > 8)
            break;
         sum = sum + 100;
      default:
         sum = sum + 1000;
      }
      sum = sum + 10000;
   }
   emit(sum);
   int n = 0;
   while (n < 100)
   {
      switch (n)
      {
      case 7:
         n = 1000;
         break;
      default:
         n = n + 1;
      }
   }
   emit(n);
}
)EOS";
static const char s_switch_fallthrough_default_middle[] = R"EOS(// switch: fallthrough between cases, default in the middle falling into later cases, beqi and beq (large/negative) case values.
external void emit(int v);
int classify(int v)
{
   int r = 0;
   switch (v)
   {
   case 1:
      r = 10;
      break;
   case 2:
   case 3:
      r = 20;
      break;
   default:
      r = 99;
   case -5:
      r = r + 30;
   case 1000:
      r = r + 1;
      break;
   case 70000:
      r = 7;
   }
   return r;
}
void main()
{
   for (int i = -6; i < 5; i++)
      emit(classify(i));
   emit(classify(1000));
   emit(classify(70000));
   emit(classify(-70000));
}
)EOS";
static const char s_switch_many_cases[] = R"EOS(// A switch of 8 cases or more finds its case by halving the sorted values: values in and out of the B4CONST table, 0, negatives, large ones, cases out of order, fall through, default in the middle or absent, nested.
external void emit(int v);

int big(int v)
{
   int r = 0;
   switch (v)
   {
   case 300000:
      r = 1;
      break;
   case -7:
      r = 2;
      break;
   case 0:
      r = 3;
      break;
   case 256:
      r = 4;
   case 5:
      r = r + 5;
      break;
   default:
      r = 99;
      break;
   case 1000:
      r = 6;
      break;
   case -1:
      r = 7;
      break;
   case 10:
      r = 8;
      break;
   case 11:
      r = 9;
      break;
   case 12:
      r = 10;
      break;
   case 13:
      r = 11;
      break;
   case 4096:
      r = 12;
      break;
   case -100000:
      r = 13;
      break;
   case 64:
      r = 14;
      break;
   case 63:
      r = 15;
      break;
   case 65:
      r = 16;
      break;
   case 2:
      r = 17;
      break;
   }
   return r;
}

int noDefault(int v)
{
   int r = -1;
   switch (v * 2)
   {
   case 2:
      r = 1;
      break;
   case 4:
      r = 2;
      break;
   case 6:
      r = 3;
      break;
   case 8:
      r = 4;
      break;
   case 20:
      r = 5;
      break;
   case 22:
      r = 6;
      break;
   case 24:
      r = 7;
      break;
   case 26:
      r = 8;
      break;
   }
   return r;
}

int nested(int a, int b)
{
   int r = 0;
   switch (a)
   {
   case 1:
   case 2:
   case 3:
   case 4:
      switch (b)
      {
      case 1: r = 10; break;
      case 2: r = 20; break;
      case 3: r = 30; break;
      case 4: r = 40; break;
      case 5: r = 50; break;
      case 6: r = 60; break;
      case 7: r = 70; break;
      case 8: r = 80; break;
      case 9: r = 90; break;
      }
      r = r + a;
      break;
   case 5: r = 5; break;
   case 6: r = 6; break;
   case 7: r = 7; break;
   case 8: r = 8; break;
   default: r = -a; break;
   }
   return r;
}

void main()
{
   int values[24] = {300000, -7, 0, 256, 5, 1000, -1, 10, 11, 12, 13, 4096, -100000, 64, 63, 65, 2, 1, 3, -2, 299999, 300001, 66, -100001};
   for (int i = 0; i < 24; i++)
   {
      emit(big(values[i]));
   }
   int sum = 0;
   for (int v = -20; v < 400; v++)
   {
      sum = sum * 3 + big(v);
   }
   emit(sum);
   for (int v = -2; v < 16; v++)
   {
      emit(noDefault(v));
   }
   for (int a = 0; a < 10; a++)
   {
      for (int b = 0; b < 11; b++)
      {
         emit(nested(a, b));
      }
   }
}
)EOS";
static const char s_switch_nested_switch[] = R"EOS(// switch inside a case of another switch; break and return from the inner one.
external void emit(int v);
int g(int a, int b)
{
   switch (a)
   {
   case 0:
      switch (b)
      {
      case 0:
         return 1;
      case 1:
         break;
      default:
         return 3;
      }
      return 4;
   case 1:
      return 5 + b;
   }
   return -1;
}
void main()
{
   for (int a = 0; a < 3; a++)
      for (int b = 0; b < 3; b++)
         emit(g(a, b));
}
)EOS";
static const char s_switch_no_default_and_empty[] = R"EOS(// switch: no case matching and no default, and an empty switch body.
external void emit(int v);
int f(int v)
{
   int r = 5;
   switch (v)
   {
   case 4:
      r = 1;
   }
   switch (v)
   {
   }
   return r;
}
void main()
{
   emit(f(4));
   emit(f(3));
}
)EOS";
static const char s_switch_value_from_call_and_types[] = R"EOS(// switch on a call's result, on a uint8_t global, with #define'd and hex case values.
external void emit(int v);
#define MODE_A 3
#define MODE_B 12
int pick(int x)
{
   return x * 3;
}
uint8_t small;
int gl;
void main()
{
   for (int x = 0; x < 6; x++)
   {
      switch (pick(x) + 1)
      {
      case 1:
         emit(100);
         break;
      case 4:
         emit(400);
         break;
      case 16:
         emit(1600);
         break;
      default:
         emit(pick(x));
      }
   }
   small = 255;
   switch (small)
   {
   case 255:
      emit(1);
      break;
   case -1:
      emit(2);
      break;
   }
   gl = MODE_B;
   switch (gl)
   {
   case MODE_A:
      emit(30);
      break;
   case MODE_B:
      emit(120);
      break;
   }
   int y = 0x10;
   switch (y)
   {
   case 0x10:
      emit(16);
      break;
   }
}
)EOS";
static const char s_ternary_float_branches[] = R"EOS(// a branch of ?: that is an int in a float expression, or the other way
external void emit(int v);

int a_0=13;
void t0()
{
   float f = a_0 > 5 ? a_0 : 2;
   emit((int)(f));
}

int a_1=13;
void t1()
{
   float f = a_1 > 5 ? a_1 >> 1 : 2;
   emit((int)(f)); 
}

int a_2=13;
void t2()
{
   float f = a_2 > 5 ? a_2 + 1 : 2;
   emit((int)(f)); f = a_2 > 50 ? a_2 + 1 : a_2 * 2;
   emit((int)(f));
}

int a_3=13;
float x_3=2.5;
void t3()
{
   float f = x_3 > 2.0 ? a_3 + 1 : 2;
   emit((int)(f)); int i = x_3 > 2.0 ? a_3 >> 1 : 3;
   emit(i); f = a_3 > 5 ? x_3 : a_3;
   emit((int)(f*10.0)); f = a_3 < 5 ? x_3 : a_3;
   emit((int)(f*10.0));
}

void main()
{
   t0();
   t1();
   t2();
   t3();
}
)EOS";
static const char s_ternary_precedence[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   emit((g0 < g1 ? 1 : 2));
   emit((g0 > g1 ? 1 : 2));
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_ternary_result_register[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   A[1] = (((0 < 1) && (1 < 2) ? 1 : 1) * 6);
   emit((((g0 < g1) && (g1 < g2) ? 3 : 4) + 100));
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_ternary_store_address[] = R"EOS(external void emit(int v);
external int ext1(int v);
external int ext2(int a, int b);

int A[8];
uint8_t B[6];
int M[3, 4];
uint8_t N[4, 5];
int g0;
int g1;
int g2;

int nn(int v)
{
   if (v < 0)
      v = 0 - v;
   if (v < 0)
      v = 0;
   return v;
}

int ix(int v, int n)
{
   return nn(v) % n;
}

int dv(int v)
{
   return nn(v) % 7 + 1;
}

void main()
{
   g0 = 11;
   g1 = 22;
   g2 = 33;
   for (int z0 = 0; z0 < 8; z0++)
      A[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 6; z0++)
      B[z0] = ((z0 * 7) + 4);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         M[z0, z1] = ((z1 * 7) + 4);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         N[z0, z1] = ((z1 * 7) + 4);
   g2 = ((g0 > g1 ? 1 : 3) * 6);
   emit(g0);
   emit(g1);
   emit(g2);
   for (int z0 = 0; z0 < 8; z0++)
      emit(A[z0]);
   for (int z0 = 0; z0 < 6; z0++)
      emit(B[z0]);
   for (int z0 = 0; z0 < 3; z0++)
      for (int z1 = 0; z1 < 4; z1++)
         emit(M[z0, z1]);
   for (int z0 = 0; z0 < 4; z0++)
      for (int z1 = 0; z1 < 5; z1++)
         emit(N[z0, z1]);
}
)EOS";
static const char s_uint32_literal_comparison[] = R"EOS(// uint32_t compared with a number was a signed comparison
external void emit(int v);
uint32_t g;
uint32_t ar[3];
void main()
{
   uint32_t a=4000000000;
   g=a;
   ar[1]=a;
   int r=0;
   if (a>5) r=r+1;
   if (a<5) r=r+2;
   if (a>=1) r=r+4;
   if (a<1) r=r+8;
   if (a<=7) r=r+16;
   if (a>0) r=r+32;
   if (g>255) r=r+64;
   if (ar[1] > 100) r=r+128;
   if (a == 5) r=r+256;
   if (a != 5) r=r+512;
   emit(r);
   r = 0;
   a = 3;
   if (a>5) r=r+1;
   if (a<5) r=r+2;
   if (a>=1) r=r+4;
   if (a<1) r=r+8;
   if (a<=7) r=r+16;
   if (a>0) r=r+32;
   if (a>=3) r=r+64;
   if (a<3) r=r+128;
   emit(r);
   bool q = a > 2;
   emit(q);
   for (uint32_t i=0;i<3;i++) emit((int)(i+0));
   for (uint32_t i=5;i>=1;i--) emit((int)(i+0));
   a = 2;
   while (a < 6) { a++;
   }
   emit((int)(a+0));
   while (a > 0) { a--;
   }
   emit((int)(a+0));
   a = 4294967295;
   int w = 0;
   while (a > 10 && w < 3) { w++;
   a = a - 1;
   }
   emit(w);
}
)EOS";
static const char s_unsigned_equality[] = R"EOS(// == and != between uint32_t values: the compiler asked for bequ/bneu, which Xtensa doesn't have (an assembler error, 'Opcode bneu not found', for if (rand(4) == 0)); with < and >= still unsigned.
external void emit(int v);
uint32_t u;
uint32_t v;
int i;
void main()
{
   u = 7;
   v = 4000000000;
   i = -1;
   for (int k = 0; k < 10; k++)
   {
      if (u == 7)
         emit(1);
      if (u != 7)
         emit(2);
      if (v == 4000000000)
         emit(3);
      if (v != u)
         emit(4);
      if (u < v)
         emit(5);
      if (v >= u)
         emit(6);
      if (u == k)
         emit(7);
      u = u + 1;
      v = v - 1;
   }
}
)EOS";
static const char s_unsigned_index_shift[] = R"EOS(// w[k] >> 2 with k unsigned (or a uint32_t argument) was an unsigned shift
external void emit(int v);

int w_0[256];
void t0()
{
   uint32_t p=0x10000000; w_0[16]=-100;
   emit(w_0[p >> 24] >> 2);
   emit((w_0[p>>24]*3)>>2);
   emit(w_0[p >> 24] / 3); if (w_0[p>>24] < 5) emit(1); else emit(0);
   emit(w_0[p >> 24] % 7);
}

int w_1[256];
void t1()
{
   uint32_t p=16; w_1[16]=-100;
   emit(w_1[p] >> 2);
   emit(w_1[p] / 3); if (w_1[p] < 5) emit(1); else emit(0);
}

int f_2(uint32_t k) { return -100; }
void t2()
{
   uint32_t p=16;
   emit(f_2(p) >> 2);
   emit(f_2(p) / 3);
   emit((f_2(p>>1)*3)>>2);
}

s_int w_3[256];
int lv_3;
void t3()
{
   for (int i=0;i<256;i++) w_3[i]=i*100-9000; lv_3=250; uint32_t p=0xF0000000; int mix=0; mix += (w_3[p >> 24] * lv_3) >> 8;
   emit(mix); p = 0x10000000; mix += (w_3[p>>24]*lv_3)>>8;
   emit(mix);
}

s_int w_4[256];
int lv_4;
void t4()
{
   for (int i=0;i<256;i++) w_4[i]=i*100-9000; lv_4=250; uint32_t p=0x10000000;
   emit((w_4[p >> 24] * lv_4)>>8);
   emit((w_4[3] * lv_4)>>8); int q = w_4[p>>24];
   emit(q);
   emit((q*lv_4)>>8);
   emit(w_4[p >> 24] * lv_4);
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
}
)EOS";

struct Program
{
    const char *name, *script;
    int count;    // values emitted
    uint32_t hash; // of them
};
static const Program programs[] = {
    {"argument_temporaries", s_argument_temporaries, 49, 2069631336u},
    {"asm_functions", s_asm_functions, 19, 1754386347u},
    {"bit_operators_keep_registers", s_bit_operators_keep_registers, 10, 932669692u},
    {"bitwise_and", s_bitwise_and, 10, 2430894837u},
    {"call_argument_not_renamed", s_call_argument_not_renamed, 62, 372661857u},
    {"call_result_hoisted_from_loop", s_call_result_hoisted_from_loop, 49, 3856455868u},
    {"cast_left_operand", s_cast_left_operand, 17, 322645076u},
    {"compound_assignment", s_compound_assignment, 44, 542457768u},
    {"compound_assignment_struct", s_compound_assignment_struct, 10, 3258947926u},
    {"const_numbers", s_const_numbers, 32, 3295617438u},
    {"copy_source_overwritten", s_copy_source_overwritten, 49, 302907269u},
    {"dangling_else_chain", s_dangling_else_chain, 49, 2069631336u},
    {"dangling_else_nested_if", s_dangling_else_nested_if, 50, 2374216527u},
    {"deepest_expressions", s_deepest_expressions, 7, 919951230u},
    {"do_while", s_do_while, 21, 2601798239u},
    {"enums", s_enums, 18, 631193487u},
    {"ffloat_arithmetic", s_ffloat_arithmetic, 30, 2057505975u},
    {"ffloat_control", s_ffloat_control, 16, 1498867397u},
    {"ffloat_fast_paths", s_ffloat_fast_paths, 33, 573604291u},
    {"ffloat_int_divisor_and_trunc", s_ffloat_int_divisor_and_trunc, 103, 1245321905u},
    {"ffloat_pow2_divisor", s_ffloat_pow2_divisor, 120, 1932760403u},
    {"ffloat_sar_and_constants", s_ffloat_sar_and_constants, 48, 2148702917u},
    {"ffloat_struct", s_ffloat_struct, 6, 877200987u},
    {"five_args_nested", s_five_args_nested, 1, 411u},
    {"float_comparison_value", s_float_comparison_value, 61, 1517769470u},
    {"float_context_bitwise", s_float_context_bitwise, 29, 797381798u},
    {"float_modulo", s_float_modulo, 30, 97229397u},
    {"for_in_array", s_for_in_array, 37, 156100987u},
    {"for_in_structs", s_for_in_structs, 31, 114619472u},
    {"global_char_pointers", s_global_char_pointers, 11, 2066308819u},
    {"global_initializers", s_global_initializers, 3, 17833u},
    {"held_arguments_a10", s_held_arguments_a10, 1, 222u},
    {"hex_initializers", s_hex_initializers, 38, 3306154971u},
    {"index_2d_inside_index", s_index_2d_inside_index, 49, 3544533553u},
    {"index_call_2d", s_index_call_2d, 50, 969974320u},
    {"int8_arrays", s_int8_arrays, 2, 1733053164u},
    {"int8_struct", s_int8_struct, 10, 3597009985u},
    {"large_frame_pointer_store", s_large_frame_pointer_store, 7, 2053583436u},
    {"local_arrays_same_name", s_local_arrays_same_name, 13, 1433620310u},
    {"local_initializers", s_local_initializers, 36, 1006030441u},
    {"logical_and_or", s_logical_and_or, 33, 2077316922u},
    {"long_branch", s_long_branch, 49, 3882804840u},
    {"long_if_equality", s_long_if_equality, 10, 2505764724u},
    {"loop_equality_condition", s_loop_equality_condition, 6, 30569567u},
    {"many_literals", s_many_literals, 2, 124355839u},
    {"method_results", s_method_results, 39, 4111230077u},
    {"method_results_2", s_method_results_2, 16, 97548237u},
    {"method_through_pointer", s_method_through_pointer, 20, 3641005732u},
    {"narrow_locals", s_narrow_locals, 97, 1034983869u},
    {"negative_initializers", s_negative_initializers, 15, 2500747580u},
    {"nested_call_a10_temp", s_nested_call_a10_temp, 52, 437984620u},
    {"nested_call_a10_temp_11082", s_nested_call_a10_temp_11082, 56, 3561524791u},
    {"nested_call_arguments", s_nested_call_arguments, 51, 2899029889u},
    {"number_literals", s_number_literals, 24, 2983227756u},
    {"pointer_arithmetic", s_pointer_arithmetic, 32, 2347160590u},
    {"promoted_local_call_argument", s_promoted_local_call_argument, 49, 2950621032u},
    {"promoted_locals_across_calls", s_promoted_locals_across_calls, 51, 3577520804u},
    {"signed_modulo", s_signed_modulo, 4, 1921u},
    {"signed_shift_right", s_signed_shift_right, 20, 4188936313u},
    {"six_args_calls_in_args", s_six_args_calls_in_args, 1, 337u},
    {"six_args_live_temp", s_six_args_live_temp, 1, 1092u},
    {"six_args_nested", s_six_args_nested, 1, 282u},
    {"stack_parameters", s_stack_parameters, 19, 2672201002u},
    {"store_invalidates_reload", s_store_invalidates_reload, 49, 329145703u},
    {"string_arrays", s_string_arrays, 13, 1458005971u},
    {"string_escapes", s_string_escapes, 18, 296959030u},
    {"string_struct_fields", s_string_struct_fields, 17, 1858983649u},
    {"struct_member_increment", s_struct_member_increment, 3, 5954u},
    {"switch_braced_bodies_and_blocks", s_switch_braced_bodies_and_blocks, 5, 367114u},
    {"switch_break_continue_in_loop", s_switch_break_continue_in_loop, 2, 2952325u},
    {"switch_fallthrough_default_middle", s_switch_fallthrough_default_middle, 14, 4190080863u},
    {"switch_many_cases", s_switch_many_cases, 153, 1069499658u},
    {"switch_nested_switch", s_switch_nested_switch, 9, 237700762u},
    {"switch_no_default_and_empty", s_switch_no_default_and_empty, 2, 68u},
    {"switch_value_from_call_and_types", s_switch_value_from_call_and_types, 9, 3181524887u},
    {"ternary_float_branches", s_ternary_float_branches, 8, 1001926246u},
    {"ternary_precedence", s_ternary_precedence, 51, 345630417u},
    {"ternary_result_register", s_ternary_result_register, 50, 3763235077u},
    {"ternary_store_address", s_ternary_store_address, 49, 3596516131u},
    {"uint32_literal_comparison", s_uint32_literal_comparison, 14, 1345025847u},
    {"unsigned_equality", s_unsigned_equality, 41, 3975283135u},
    {"unsigned_index_shift", s_unsigned_index_shift, 18, 667545938u},
};
