// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      3, 3, 60, 121, 12, 8, 12, 5, 1, 5, 6, 6,
      5, 6, 480000, 654326};
   for (int i = 0; i < 16; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
