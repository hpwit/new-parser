// 4 && 2 was 0 (computed as &), a || b gave the bits
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
int g;
float fl;
uint8_t arr[3];
bool bb;
int cnt;
int hit(int v){ cnt = cnt + 1;
return v;
}
int main()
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
   printf("DONE\n");
   return 0;
}
