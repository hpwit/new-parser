// 0b101 read as 0; character literals; ~x was ignored
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
uint8_t g[2];
uint32_t u;
int main()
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
   printf("DONE\n");
   return 0;
}
