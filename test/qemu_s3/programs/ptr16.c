#include <stdio.h>
#include <stdint.h>
void emit(int v){printf("EMIT %d\n",v);}
uint16_t a[400], b[400]; uint16_t *pa, *pb; uint32_t seed=5;
int rnd(int n){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%n;}
int sumA(){int s=0; for(int h=0;h<400;h++) s+=a[h]*(h%37+1); return s;}
void span(int o,int x0,int x1,int c){for(int x=x0;x<x1;x++) pa[o+x]=c;}
void blit(int o,int p,int x0,int x1,int which){uint16_t *src=b; if(which==1) src=a; for(int x=x0;x<x1;x++) pa[o+x]=src[p+x];}
int main(){pa=a; pb=b; for(int h=0;h<400;h++) b[h]=h*977+3;
 for(int t=0;t<300;t++){int o=rnd(150); int x0=rnd(60); int x1=x0+rnd(200)-8; int c=rnd(65536); span(o,x0,x1,c); int p=rnd(150); int w=rnd(2); blit(o,p,x0,x1,w); if(t%20==19) emit(sumA());}
 for(int x=0;x<380;x++) pb[x]=pa[x+3];
 int s=0; for(int h=0;h<400;h++) s+=b[h]*(h+1); emit(s);
 printf("DONE\n"); return 0;}
