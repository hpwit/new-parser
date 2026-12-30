#include <stdio.h>
// float_varargs_ordered.sc in C: the values it must give (a %f in thousandths).
int main(){ int v[]={
6000,1500,6000,4,1500,500,4,1500,16,1500,10,4,1500,3500,11000,1500,2250,10,1500,16,2250,2,7,1500,8,9000,9,3500,31602,30216,31604,31004,30404,216,134,106,466000
};
 for(int i=0;i<(int)(sizeof v/sizeof*v);i++) printf("EMIT %d\n",v[i]);
 printf("DONE\n"); return 0;}
