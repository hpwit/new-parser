// Ways out at the start of a function that calls others: on RISC-V they save no register, and the arguments are where they came.
#include <stdio.h>
#include <stdint.h>
static void emit(int v) { printf("EMIT %d\n", v); }
int fib(int n)
{
   if (n < 2)
      return n;
   return fib(n - 1) + fib(n - 2);
}
int two(int a, int b, int c)
{
   if (a == 0)
      return b * 3 + c;
   if (b > a)
      return c - a;
   int r = two(a - 1, b, c + 1);
   return r + a * c;
}
int changed(int a, int b)
{
   a = a + b;
   if (a > 20)
      return a;
   if (b == 3)
      a = 7;
   int r = changed(a + b, b + 1);
   return r * 2 + a;
}
int late(int a, int b)
{
   if (a > 5)
      return b;
   if (a == 2)
      b = 9;
   else
      b = b + fib(a);
   return b + a;
}
int main()
{
   emit(fib(15));
   for (int i = 0; i < 6; i++)
   {
      emit(two(i, 3, i + 10));
      emit(changed(i, 1));
      emit(late(i + 1, i));
   }
   printf("DONE\n");
   return 0;
}
