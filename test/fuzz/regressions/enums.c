// enum values and types
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
typedef enum Color { RED, GREEN, BLUE = 10, WHITE, } Color;
enum { A1 = 1 << 3, B1 = A1 + WHITE, C1 = -5, D1 };
enum Color gc;
Color gd;
int count[WHITE];
Color next_color(Color c) { if (c == RED) return GREEN;
return RED;
} int is(enum Color c) { return c == BLUE;
}
int main()
{
   gc = BLUE;
   gd = WHITE;
   emit(gc);
   emit(gd);
   emit(RED + GREEN);
   emit(A1);
   emit(B1);
   emit(C1);
   emit(D1);
   emit(next_color(RED));
   emit(next_color(GREEN));
   emit(is(BLUE));
   emit(is(RED));
   Color l = GREEN;
   emit(l);
   enum Color m = BLUE;
   emit(m);
   count[WHITE - 1] = 4;
   emit(count[10]);
   switch (m) { case RED: emit(1);
   break;
   case GREEN: emit(2);
   break;
   case BLUE: emit(3);
   break;
   case C1: emit(9);
   break;
   }
   for (int c = RED;
   c <= BLUE;
   c += GREEN) { if (c == 3) break;
   emit(c);
   }
   printf("DONE\n");
   return 0;
}
