// The # lines and the macros with parameters, as in C: nested, recursive, on several lines, with # ## and ..., #if with C's priorities, sizes.
// (the same text as the script)
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
static void emit(int v) { printf("EMIT %d\n", v); }
typedef int16_t s_int;
#define main scriptMain
#define SQ(x) ((x) * (x))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define ADD(a,b) ((a)+(b))
#define TWICE(f, x) f(f(x))
#define INC(x) ((x) + 1)
#define NOTHING()
#define SEVEN() 7
#define N 5
#define NN (N * N)
#define EMPTY
#define SWAP(t, a, b) \
   {                  \
      t kept = a;     \
      a = b;          \
      b = kept;       \
   }
#define NAME(a, b) a##b
#define EACH(i, n) for (int i = 0; i < (n); i++)
#define CALL(f, ...) f(__VA_ARGS__)
#define AT(y) grid[y]
int LOOP_A = 40;
#define LOOP_A LOOP_B + 1
#define LOOP_B LOOP_A
#define emitted(x) emit((x) + emitted)
#define LATER INC
#define LETTER(c) c
#define COMMENTED(x) (x /* the value */ + 1) // one more

int grid[3][4];
int emitted = 1000;
int NAME(count, er) = 3;

#ifdef N
int one = 1;
#else
int one = 2;
this is not read: "an open text, 'x
#endif
#ifndef N
#error N is known
#elif N == 4
int two = 1;
#elif N == 5 && defined(SQ) && !defined MISSING
int two = 2;
#elif this is not even looked at (
int two = 3;
#else
int two = 4;
#endif
#if 0
#if 1
/* #endif in a comment */
#else
#endif
int one = 7;
#endif

int sum(int a, int b, int c)
{
   return a * 100 + b * 10 + c;
}

int deepest(int n)
{
#if N > 100
   return 0;
#else
   if (n == 0)
      return 0;
   return INC(deepest(n - 1));
#endif
}

void scriptMain()
{
   int a = 3;
   int b = 4;
   emit(SQ(a + 1));
   emit(MAX(a, MAX(b, 2)));
   emit(MAX(MAX(9, a), MAX(b, SQ(2))));
   emit(ADD(sum(a, b, 1)
              , 5) - 5 + ADD (1, sum(1, 2, 3)));
   emit(TWICE(INC, a));
   emit(NN);
   NOTHING()
   emit(SEVEN());
   EMPTY emit(6); EMPTY
   SWAP(int, a, b)
   emit(a * 10 + b);
   emit(counter);
   EACH(i, 3)
   {
      EACH(j, 4)
         AT(i)[j] = i * 10 + j;
   }
   emit(AT(2)[3]);
   emit(AT(a - 3)[b]);
   emit(CALL(sum, 1, 2, 3));
   emit(LOOP_A);
   emitted(5);
   emit(LATER(1));
   emit(LETTER(')') + LETTER(','));
   emit(COMMENTED(5));
   emit(one * 10 + two);
   emit(deepest(4));
#undef N
#define N 6
   emit(NN);
#undef SQ
   int SQ = 12;
   emit(SQ);
#if (1 << 3 | 1) == 9 && 7 / 2 == 3 && -1 < 0 && (2 + 3 * 4 == 14) && !(5 % 3 == 1) && 0x10 == 16
   emit(1);
#else
   emit(2);
#endif
#if 1 || 1 && 0
   emit(3);
#endif
#if UNKNOWN
   emit(4);
#else
   emit(5);
#endif
#ifdef MISSING
   emit(6);
#endif
   int total = 0;
   for (int i = 0; i < 4; i++) total += MAX(i, 2);
   emit(total);
   if (MAX(a, b) == 4) emit(8); else emit(9);
}
#undef main
int main()
{
   scriptMain();
   printf("DONE\n");
   return 0;
}
