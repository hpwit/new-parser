// do/while, break and continue in it
#include <stdio.h>
typedef short s_int;typedef float ffloat;
#include <stdint.h>
#include <stdbool.h>
static void emit(int v){printf("EMIT %d\n",v);}
float fl;
uint32_t u;
int f(int k) { do { k = k - 3;
if (k == 4) continue;
if (k < -20) break;
} while (k > 0);
return k;
}
int main()
{
   int i = 0;
   do { i++;
   }
   while (i < 3);
   emit(i);
   do i = i + 2;
   while (i < 10);
   emit(i);
   do { i--;
   }
   while (i > 100);
   emit(i);
   do { int j = 0;
   do { j++;
   if (j == 2) continue;
   emit(i * 10 + j);
   }
   while (j < 4);
   i = i - 5;
   }
   while (i > 0 && i < 50);
   emit(i);
   emit(f(10));
   emit(f(9));
   fl = 0;
   do { fl = fl + 0.5;
   }
   while (fl < 2.0);
   emit((int)(fl * 2));
   u = 5;
   do { u--;
   }
   while (u > 0);
   emit((int)(u + 0));
   i = 5;
   do { i--;
   }
   while (i);
   emit(i);
   i = 0;
   do { i++;
   if (i > 6) break;
   }
   while (1);
   emit(i);
   i = 0;
   do { if (i == 2) { i = i + 5;
   continue;
   }
   i++;
   }
   while (!(i > 6));
   emit(i);
   i = 0;
   do { for (int k = 0;
   k < 3;
   k++) { if (k == 1) break;
   i++;
   }
   while (i % 4 != 0) i++;
   }
   while (i < 9);
   emit(i);
   int a = 3;
   int c = 2;
   do { a--;
   }
   while (a && c);
   emit(a);
   ffloat ff = 0;
   do { ff = ff + 1;
   a++;
   }
   while (ff < 3);
   emit(a);
 int acc = 0;
   i = 0;
   do { acc += i * 3;
   i++;
   acc += i;
   acc -= 2;
   acc += i / 2;
   acc += 7 - i;
   acc += (i & 3);
   acc += (i | 8);
   acc += i % 5;
   acc += 1;
   acc -= i;
   acc += 3;
   acc -= 1;
   acc += i * i;
   acc -= i / 3;
   acc += 2;
   acc -= 5;
   }
   while (i != 12);
   emit(acc);
   printf("DONE\n");
   return 0;
}
