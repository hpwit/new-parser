// int8_t members
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
typedef struct pt pt;
struct pt { int8_t a;
uint8_t b;
int8_t c;
int d;
};
pt g;
pt arr[3];
int sum(pt *p) { return p->a + p->c + p->d;
}
void set(pt *p, int v) { p->a = v;
p->c -= 3;
}
int main()
{
   g.a = -4;
   g.b = 200;
   g.c = 130;
   g.d = 1000;
   emit(g.a);
   emit(g.b);
   emit(g.c);
   emit(sum(&g));
   set(&g, 255);
   emit(g.a);
   emit(g.c);
   int i = 1;
   arr[i].a = -100;
   arr[i].c = 5;
   arr[i].a += -100;
   emit(arr[1].a);
   arr[2] = arr[1];
   emit(arr[2].a);
   pt l;
   l.a = -9;
   l.b = 7;
   l.c = -1;
   emit(l.a + l.c);
   emit(l.b);
   printf("DONE\n");
   return 0;
}
