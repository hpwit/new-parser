// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      140, 87654321, 21, 75, 3460, 285, 257, 240, 140, 257, 2479, 50,
      -12, 402, 67, 107, 32, 136, 660274};
   for (int i = 0; i < 19; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
