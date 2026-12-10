// The deepest expressions that fit the registers (one level more is now a compile error, "Expression too deep"): 9 levels in an indexed store, whose address waits in a6; 13 elsewhere, above x0 (or a parameter) kept in a2, which a 14th level overwrote.
#include <stdio.h>
#include <stdint.h>
static void emit(int v) { printf("EMIT %d\n", v); }
int t[4];
int g[3][4];
static int f(int a, int b) { return a - b; }
static int deep(int a, int b)
{
   int c = a + b;
   int d = (a & (b | (c + (a + (b * (c - (a + (b - (c & (a | (b + (c + a))))))))))));
   return d + a;
}
int main()
{
   int x0 = 3; int x1 = 7; int x2 = 11; int x3 = 13; int x4 = 17; int x5 = 19;
   int k = 2;
   t[k] = (x0 * (x1 - (x2 + (x3 - (x4 & (x5 | (x0 + (x1 + x2))))))));
   emit(t[k]);
   int i = 1; int j = 2;
   g[i][j] = (x0 * (x1 - (x2 + (x3 - (x4 & (x5 | (x0 + (x1 + x2))))))));
   emit(g[i][j]);
   int r = (x0 & (x1 | (x2 + (x3 + (x4 * (x5 - (x0 + (x1 - (x2 & (x3 | (x4 + (x5 + x0))))))))))));
   emit(r);
   emit((x0 & (x1 | (x2 + (x3 + (x4 * (x5 - (x0 + (x1 - (x2 & (x3 | (x4 + (x5 + x0)))))))))))));
   emit(f(x1, (x0 & (x1 | (x2 + (x3 + (x4 * (x5 - (x0 + (x1 - (x2 & (x3 | (x4 + (x5 + x0))))))))))))));
   emit(deep(5, 9));
   emit(x0);
   printf("DONE\n");
   return 0;
}
