// local arrays of one name in two functions
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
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
int main()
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
   printf("DONE\n");
   return 0;
}
