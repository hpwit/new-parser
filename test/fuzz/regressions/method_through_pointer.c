// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      10, 4, 7, 9, 8, 66, 55, 11, 22, 15, 1, 63,
      21, 32, 123, 9, 123, 5, 6, 6};
   for (int i = 0; i < 20; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
