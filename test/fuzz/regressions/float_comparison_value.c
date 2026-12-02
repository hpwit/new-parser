// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      0, 1, 1, 0, 1, 0, 4, 1, 1, 0, 1, 1,
      1, 10, 30, 25, 1, 0, 10, 10, 1, 0, 7, 35,
      1, 1, 0, 0, 0, 1, 0, 1, 5, 0, 3, 2,
      3, 2, 8, 1, 0, 1, 3, 2, 3, 2, 7, 4,
      1, 0, 0, 1, 0, 1, 7, 3, 4, 0, 0, 1,
      0};
   for (int i = 0; i < 61; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
