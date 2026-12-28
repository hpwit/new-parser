#include <stdio.h>
#include <stdint.h>
// pie_asm.sc in C. (The sums go past 32767 but never under -32768, where
// QEMU's saturation stops one short of the chip's.)
void emit(int v){printf("EMIT %d\n",v);}
#define N 1024
int16_t a[N], b[N], d[N]; uint32_t seed=3;
int any(int n){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%n;}
int sumOf(int16_t *p,int n){int s=0; for(int i=0;i<n;i++) s+=p[i]*(i%31+1); return s;}
int largest(int16_t *p,int n){int m=p[0]; for(int i=1;i<n;i++) if(p[i]>m) m=p[i]; return m;}
int main(){
 for(int round=0;round<3;round++){
  for(int i=0;i<N;i++){a[i]=any(32000)-8000; b[i]=any(32000)-8000;}
  for(int i=0;i<N;i++){int v=a[i]+b[i]; if(v>32767)v=32767; if(v<-32768)v=-32768; d[i]=v;}
  emit(sumOf(d,N)); emit(0);
  int k=77-round*150;
  for(int i=0;i<N;i++) d[i]=(int16_t)((a[i]*k)>>8);
  emit(sumOf(d,N)); emit(0);
  emit(largest(a,N)); emit(largest(b,N)); emit(largest(b,16+round*64));
 }
 printf("DONE\n"); return 0;}
