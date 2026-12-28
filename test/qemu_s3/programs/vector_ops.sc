external void emit(int v);
// Vector functions (src/shader.cpp): each operation against the same in C
// (vector_ops.c), on arrays that start on a multiple of 16 bytes and on
// others, for counts that are multiples of 8 and for others; the numbers
// around what a function writes must stay as they were.
#define N 1100

s_int rawA[N + 40];
s_int rawB[N + 40];
s_int rawD[N + 40];
s_int rawE[N + 40];

// how many bytes after p the next multiple of 16 is
__ASM__ int toSixteen(s_int *p)
{
"entry a1,32"
"neg a3,a2"
"movi a4,15"
"and a2,a3,a4"
"retw.n"
}

vector void addv(vint16 a, vint16 b, vint16 d)
{
   d = a + b;
}

vector void arith(vint16 a, vint16 b, vint16 d)
{
   d = (a - b) + (a * b);
}

vector void shifts(vint16 a, vint16 b, vint16 d, int k)
{
   int twice = k * 2;
   vint16 p = a * k >> 8;
   d = p + (a << 3) - (b >> 2) + (b * twice >> 11);
}

vector void logic(vint16 a, vint16 b, vint16 d, int m)
{
   d = ((a & b) | (~a & m)) - (a | 3);
}

vector void compare(vint16 a, vint16 b, vint16 d, int k)
{
   vint16 small = sel(a < b, a, b);
   d = (small >> 4) + ((a == b) & 5) + ((a >= k) & 16) + ((a != b) & 64) + ((a <= b) & 256) + ((a > b) & 1024);
}

vector void limits(vint16 a, vint16 b, vint16 d, int k)
{
   d = (vmin(a, b) >> 1) + (vmax(a, k) >> 2) + (clamp(b, -1000, 2000) >> 1) + (vabs(a) >> 3);
}

// two arrays written, each from the other; b is given a's new value
vector void both(vint16 a, vint16 b)
{
   a = a + b;
   b = a - b;
}

vector void products(vint16 a, vint16 b, vint16 d, vint16 e, int k, int m)
{
   d = cmul(a, b, 15);
   e = cmulc(a, complex(k, m), 14);
}

vector void swaps(vint16 a, vint16 b, vint16 d, vint16 e)
{
   d = (swap(a, 1) >> 1) + (swap(b, 2) >> 1);
   e = swap(a, 4) - lanes(1, 2, 3, 4, 5, 6, 7, 8);
}

vector void pairs(vint16 a, vint16 b, vint16 d)
{
   d = complex(a, b);
}

// only written
vector void fill(vint16 d, int k)
{
   d = lanes(0, 1, 2, 3, 4, 5, 6, 7) + k;
}

// more values at once than the 8 registers hold
vector void many(vint16 a, vint16 b, vint16 d, vint16 e)
{
   vint16 v1 = a * 3 >> 2;
   vint16 v2 = b * 5 >> 3;
   vint16 v3 = a * 7 >> 4;
   vint16 v4 = b * 9 >> 4;
   vint16 v5 = a * 11 >> 5;
   vint16 v6 = b * 13 >> 5;
   vint16 v7 = a * 15 >> 6;
   vint16 v8 = b * 17 >> 6;
   vint16 v9 = a * 19 >> 7;
   vint16 v10 = b * 21 >> 7;
   vint16 v11 = a * 23 >> 8;
   d = (v1 & v2) + (v3 | v4) - (v5 & v6) + (v7 | v8) - (v9 & v10) + v11;
   e = vmax(v1, v11) - vmin(v2, v10) + (v3 & v9) - (v4 | v8) + (v5 & v7) + v6;
}

// values kept from 8 numbers to the next
vector int spread(vint16 a)
{
   static vint16 high = -32768;
   static vint16 low = 32767;
   static vint16 total = 0;
   high = vmax(high, a);
   low = vmin(low, a);
   total = total + (a >> 6);
   return hmax(high) - hmin(low) + hsum(total) * 3;
}

vector int top(vint16 a)
{
   static vint16 best = -32768;
   best = vmax(best, a);
   return hmax(best);
}

vector void wide(vint16 a, vint16 b, vint16 d, vint16 e, vint16 f, int k, int m, int j)
{
   f = a + k;
   d = b - m;
   e = a * j >> 4;
}

s_int extra[64];
uint32_t seed = 7;

int any(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % n;
}

int sumOf(s_int *p, int n)
{
   int s = 0;
   for (int i = 0; i < n; i++)
   {
      s = s + p[i] * (i % 31 + 1);
   }
   return s;
}

int baseA;
int baseB;
int baseD;
int baseE;

// the arrays for a test: numbers up to `wide` either side of 0 in a and b,
// a mark everywhere in d and e
void prepare(int wide)
{
   for (int i = 0; i < N + 32; i++)
   {
      rawA[baseA + i] = any(2 * wide + 1) - wide;
      rawB[baseB + i] = any(2 * wide + 1) - wide;
      rawD[baseD + i] = 12345;
      rawE[baseE + i] = -4321;
   }
}

// one test: function `which` on n numbers, each array da, db, dd numbers
// after a multiple of 16 bytes
void check(int which, int n, int da, int db, int dd)
{
   int oa = baseA + 8 + da;
   int ob = baseB + 8 + db;
   int od = baseD + 8 + dd;
   int oe = baseE + 8 + dd;
   int wide = 16000;
   if (which < 6)
   {
      wide = 16383;
   }
   if (which == 0)
   {
      wide = 16383 * 2;
   }
   prepare(wide);
   int k = any(4001) - 2000;
   int m = any(30001) - 15000;
   if (which == 0)
   {
      vloop(n, addv, &rawA[oa], &rawB[ob], &rawD[od]);
   }
   if (which == 1)
   {
      vloop(n, arith, &rawA[oa], &rawB[ob], &rawD[od]);
   }
   if (which == 2)
   {
      vloop(n, shifts, &rawA[oa], &rawB[ob], &rawD[od], k);
   }
   if (which == 3)
   {
      vloop(n, logic, &rawA[oa], &rawB[ob], &rawD[od], m);
   }
   if (which == 4)
   {
      vloop(n, compare, &rawA[oa], &rawB[ob], &rawD[od], k);
   }
   if (which == 5)
   {
      vloop(n, limits, &rawA[oa], &rawB[ob], &rawD[od], k);
   }
   if (which == 6)
   {
      vloop(n, both, &rawA[oa], &rawB[ob]);
      emit(sumOf(&rawA[oa - 4], n + 8));
      emit(sumOf(&rawB[ob - 4], n + 8));
   }
   if (which == 7)
   {
      vloop(n, products, &rawA[oa], &rawB[ob], &rawD[od], &rawE[oe], m, k);
   }
   if (which == 8)
   {
      vloop(n, swaps, &rawA[oa], &rawB[ob], &rawD[od], &rawE[oe]);
   }
   if (which == 9)
   {
      vloop(n, pairs, &rawA[oa], &rawB[ob], &rawD[od]);
   }
   if (which == 10)
   {
      vloop(n, fill, &rawD[od], k);
   }
   if (which == 11)
   {
      vloop(n, many, &rawA[oa], &rawB[ob], &rawD[od], &rawE[oe]);
   }
   if (which == 12)
   {
      emit(vloop(n, spread, &rawA[oa]));
   }
   emit(sumOf(&rawD[od - 4], n + 8));
   emit(sumOf(&rawE[oe - 4], n + 8));
}

void main()
{
   baseA = toSixteen(rawA) / 2;
   baseB = toSixteen(rawB) / 2;
   baseD = toSixteen(rawD) / 2;
   baseE = toSixteen(rawE) / 2;
   for (int which = 0; which < 13; which++)
   {
      // on multiples of 16 bytes, multiples of 8 numbers
      check(which, 8, 0, 0, 0);
      check(which, 64, 0, 0, 0);
      check(which, 1096, 0, 0, 0);
      // elsewhere
      check(which, 8, 1, 0, 0);
      check(which, 136, 0, 0, 3);
      check(which, 256, 1, 1, 1);
      check(which, 1096, 5, 3, 0);
      // the functions that work on each number alone: any count
      if (which < 7 || which > 9)
      {
         check(which, 1, 0, 0, 0);
         check(which, 7, 0, 0, 0);
         check(which, 13, 2, 0, 1);
         check(which, 130, 0, 0, 0);
         check(which, 259, 0, 4, 0);
         check(which, 1001, 3, 0, 0);
      }
   }
   // a script's arrays start on multiples of 16 bytes, so a vector function
   // works on them as they are, without its buffers: here each 8 numbers
   // are read after the 8 before them were written, which the buffers
   // (read first, written after) would not show
   emit(toSixteen(rawA) + toSixteen(rawB) + toSixteen(rawD) + toSixteen(rawE));
   prepare(1000);
   vloop(64, addv, rawA, rawA, &rawA[8]);
   emit(sumOf(rawA, 80));
   // the same array read and written
   prepare(9000);
   vloop(64, addv, rawA, rawB, rawA);
   vloop(61, addv, &rawB[3], &rawA[1], &rawB[3]);
   emit(sumOf(rawA, 80));
   emit(sumOf(rawB, 80));
   // as it is declared: 8 numbers a call, the loop in the script; then 8
   // numbers that do not start on 16 bytes
   prepare(9000);
   for (int i = 0; i < 64; i = i + 8)
   {
      addv(&rawA[i], &rawB[i], &rawD[i]);
   }
   addv(&rawA[67], &rawB[70], &rawD[65]);
   emit(sumOf(rawD, 80));
   // a static stays from one call to the next; a vloop starts it again
   emit(top(rawA));
   emit(top(&rawA[8]));
   emit(vloop(8, top, &rawA[16]));
   emit(top(&rawA[24]));
   emit(vloop(21, top, &rawA[3]));
   // 5 arrays and 3 ints
   wide(rawA, rawB, rawD, rawE, extra, 3, -4, 5);
   vloop(48, wide, &rawA[8], &rawB[8], &rawD[8], &rawE[8], &extra[8], 7, 9, -11);
   emit(sumOf(rawD, 80));
   emit(sumOf(rawE, 80));
   emit(sumOf(extra, 64));
   // nothing to do
   prepare(100);
   vloop(0, addv, rawA, rawB, rawD);
   vloop(-8, addv, rawA, rawB, rawD);
   emit(sumOf(&rawD[baseD], N + 32));
}
