#include <stdio.h>
// power_of_variable.sc in C.
void emit(int v){printf("EMIT %d\n",v);}
int P(int x,int n){ if(n<0) return x==1?1:x==-1?(n&1?-1:1):0; unsigned r=1; while(n--) r*=(unsigned)x; return (int)r;}
double D(double x,int n){ double r=1; int m=n<0?-n:n; while(m--) r*=x; return n<0?1/r:r;}
int add(int a,int b,int c){return a*100+b*10+c;}
int g[8];
int main(){
 for(int n=-2;n<12;n++){ emit(P(3,n)); emit(P(-2,n)); emit(P(1,n)+P(-1,n)*2);}
 for(int i=0;i<8;i++) g[i]=P(2,i);
 int sum=0; for(int i=0;i<8;i++){ sum+=P(g[i],i&3); emit(sum);}
 int a=2,b=3;
 emit(add(P(a,b),P(b,a),P(a,b-1)));
 emit(1000-(a+(b*P(a,P(b,a))))+P(b,b));
 emit(g[P(b,a-1)]);
 emit(P(P(a,b),a)-P(P(b,a),a));
 for(int n=-3;n<6;n++){
  emit((int)(float)(D(1.5,n)*1000)); emit((int)(float)((2+D(1.5,n))*1000)); emit((int)(float)((float)D(3,n)*1000.0f));
  int k=(int)(D(1.5,n)*1000); emit((k+2)/5);
  k=(int)((D(1.5,n)+1)*1000); emit((k+2)/5);
 }
 emit(9); emit(27); emit(25);
 printf("DONE\n"); return 0;}
