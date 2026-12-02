// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      5555, 1500, 700, 60, 260, 40, 15, 1, -14, 60, 260, 40,
      150, 10, 300, 35, -16777216, 15, 62914560, -65536, 14, 15, -4, 15,
      -1, -4, -4, 0, 1};
   for (int i = 0; i < 29; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
