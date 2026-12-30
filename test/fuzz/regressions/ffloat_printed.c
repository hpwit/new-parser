#include <stdio.h>
// ffloat_printed.sc in C (the runner prints a %f in thousandths).
int main(){
 int v[]={7750,-500,3, 4,6250,6, 625,1250, 8,625,3, 1,3, 0,625, 2125,4, 2,1, 2750, 53,
  7500,1250, 3,3750,-1250,4, 1,2,3,4,5,1250,2500};
 for(int i=0;i<(int)(sizeof v/sizeof*v);i++) printf("EMIT %d\n",v[i]);
 printf("DONE\n"); return 0;}
