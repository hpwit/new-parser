// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      1, 6, 7, 29, 0, -5, 9, 10, 28, 6, 14, 7,
      8, 5, 7, 4, 6, 14, 18, 7, 11, 13, 23, 44,
      3, 4, 5, 50, 1, 3, 5, 4, 1, 45, -3, 8,
      0, 7, 49};
   for (int i = 0; i < 39; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
