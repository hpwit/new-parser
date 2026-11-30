// int k[3] = {...} and structures in a function
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
int f(int k) { return k * 2;
} typedef struct pt pt;
struct pt { int x;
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
int main()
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
   printf("DONE\n");
   return 0;
}
