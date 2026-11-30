// p.x++, p->x += 5, arr[i].x++
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
typedef struct pt pt;
struct pt {int x;
uint8_t y;
float z;};
pt p;
pt q[3];
void f(pt *k) { k->x += 5;
k->x++;
k->y |= 3;
k->z *= 2;
}
int main()
{
   p.x = 3;
   p.x++;
   p.x += 4;
   p.x -= 1;
   p.x *= 3;
   p.x--;
   emit(p.x);
   p.y = 6;
   p.y &= 3;
   emit(p.y);
   p.z = 1.5;
   p.z += 1;
   p.z *= 2;
   emit((int)(p.z));
   int i = 1;
   q[i].x = 5;
   q[i].x++;
   q[i].x += 10;
   emit(q[1].x);
   q[i+1].y = 7;
   q[i+1].y -= 2;
   q[2].y--;
   emit(q[2].y);
   q[0].z = 2;
   q[0].z /= 4;
   emit((int)(q[0].z * 8));
   f(&p);
   emit(p.x);
   emit(p.y);
   emit((int)(p.z*2));
   pt l;
   l.x = 2;
   l.x++;
   l.x += 5;
   emit(l.x);
   printf("DONE\n");
   return 0;
}
