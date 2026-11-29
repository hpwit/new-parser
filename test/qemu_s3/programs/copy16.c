#include <stdio.h>
#include <stdint.h>
void emit(int v){printf("EMIT %d\n",v);}
uint16_t a[400], b[400]; int16_t c[300]; uint32_t seed=7;
int rnd(int n){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%n;}
void blit(int o,int p,int x0,int x1){for(int x=x0;x<x1;x++) a[o+x]=b[p+x];}
int sumA(){int s=0; for(int h=0;h<400;h++) s+=a[h]*(h%37+1); return s;}
int main(){
 for(int h=0;h<400;h++) b[h]=h*977+3;
 for(int t=0;t<400;t++){int o=rnd(150),p=rnd(150),x0=rnd(60); int x1=x0+rnd(200)-8; blit(o,p,x0,x1); if(t%20==19) emit(sumA());}
 for(int x=3;x<290;x++) c[x]=a[x];
 for(int x=0;x<250;x++) a[x+7]=c[x+1];
 int s=0; for(int h=0;h<300;h++) s+=c[h]*(h+1); emit(s); emit(sumA());
 printf("DONE\n"); return 0;}
