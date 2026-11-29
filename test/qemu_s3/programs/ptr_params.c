#include <stdio.h>
#include <stdint.h>
void emit(int v){printf("EMIT %d\n",v);}
uint16_t a[400],b[400]; int16_t c[400]; uint32_t seed=11;
int rnd(int n){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%n;}
void fillp(int k,uint16_t*p,int o,int x0,int x1,int v){int e=k*2; for(int x=x0;x<x1;x++)p[o+x]=v; emit(e);}
void copyp(uint16_t*d,uint16_t*s,int o,int q,int n){int z=5; for(int x=0;x<n;x++)d[o+x]=s[q+x]; emit(z+n);}
void two(int n){uint16_t*p=a; for(int x=0;x<n;x++)p[x]=7; p=b; for(int x=0;x<n;x++)p[x]=9; if(n>10){uint16_t*q=a; for(int x=2;x<n-3;x++)q[x]=p[x+1];}}
int sum(){int s=0; for(int h=0;h<400;h++) s+=a[h]*(h%37+1)+b[h]*(h%11+3)+c[h]; return s;}
int main(){for(int h=0;h<400;h++){a[h]=h*31;b[h]=h*977+3;c[h]=h-200;}
for(int t=0;t<120;t++){int o=rnd(100);int x0=rnd(60)-5;if(o+x0<0)x0=0;int x1=x0+rnd(180)-20;int v=rnd(65536);
fillp(t,a,o,x0,x1,v);fillp(t,b,o,x0,x1,v+1);int n=rnd(150);int q=rnd(100);copyp(a,b,o,q,n);copyp(b,a,q,o,n);copyp(a,a,o,q,n);two(rnd(60));
for(int x=0;x<n;x++)c[x+3]=a[x+1];emit(sum());}printf("DONE\n");return 0;}
