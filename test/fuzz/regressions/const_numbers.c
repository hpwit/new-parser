// const numbers as sizes, case values, hidden by variables; constant expressions
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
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
} typedef struct pt pt;
struct pt { int SIZE;
int y;
};
pt q;
int main()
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
   printf("DONE\n");
   return 0;
}
