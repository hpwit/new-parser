// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      13, 6, 14, 26, 14, 6, 25, 130};
   for (int i = 0; i < 8; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
