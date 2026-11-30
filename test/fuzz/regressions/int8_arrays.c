// int8_t arrays in loops
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
int8_t v[40];
int8_t w[40];
uint8_t u[40];
int main()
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
   printf("DONE\n");
   return 0;
}
