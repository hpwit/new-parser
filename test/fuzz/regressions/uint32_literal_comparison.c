// uint32_t compared with a number was a signed comparison
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
uint32_t g;
uint32_t ar[3];
int main()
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
   printf("DONE\n");
   return 0;
}
