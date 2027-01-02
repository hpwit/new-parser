#include <stdio.h>
static void emit(int v){printf("EMIT %d\n",v);}
static int ext1(int v){return v * 3 + 1;}
int total;
float pace;
int calls;

int key()
{
   calls++;
   return calls * 3;
}

void step(float dt, int ms)
{
   pace = pace + dt * 4.0;
   total = total + ms;
}

int main()
{
   int last = 0;
   int clock = 0;
   int c1 = 1;
   int c2 = 2;
   int c3 = 3;
   int c4 = 4;
   int c5 = 5;
   int c6 = 6;
   int c7 = 7;
   for (int n = 0; n < 6; n++)
   {
      clock = clock + 30 + n;
      int ms = clock - last;
      last = clock;
      float dt = ms * 0.5;
      int k = key();
      if (k == 100)
      {
         break;
      }
      c1 = c1 + k;
      c2 = c2 + c1;
      c3 = c3 - c2;
      c4 = c4 + c3;
      c5 = c5 + c4 + n;
      c6 = c6 + c5 * 3;
      c7 = c7 + c6;
      int tap = ext1(n + c7) & 1;
      step(dt, ms);
      emit(tap);
      emit((int)(pace * 8.0));
      emit((int)(dt * 16.0));
   }
   emit(total);
   emit(c1 + c2 + c3 + c4);
   emit(c5 + c6 + c7);
   printf("DONE\n");
   return 0;
}
