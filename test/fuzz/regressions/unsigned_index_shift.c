// What the .sc gives compiled as C++.
#include <stdio.h>
int main()
{
   static const int v[] = {
      -25, -75, -33, 1, -2, -25, -33, 1, -25, -33, -75, 14648,
      7421, -7227, -8497, -7400, -7227, -1850000};
   for (int i = 0; i < 18; i++)
      printf("EMIT %d\n", v[i]);
   printf("DONE\n");
   return 0;
}
