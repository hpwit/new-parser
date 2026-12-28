#include <stdio.h>
#include <stdint.h>
// ffloat_pointer_argument.sc in C.
void emit(int v){printf("EMIT %d\n",v);}
int16_t b[16]; int g[4];
int main(){
 for(int i=0;i<16;i++) b[i]=i*3+1;
 g[1]=1000; int k=5;
 emit(b[2]); emit(b[k]+b[k+1]); emit(b[k-2]+b[k+1]+g[1]); emit((int)(b[5]/2.0*4)); emit(b[7]);
 printf("DONE\n"); return 0;}
