#include <stdio.h>
// external_floats.sc in C.
void emit(int v){printf("EMIT %d\n",v);}
float fmix(float a,int b,float c){return a*b-c;}
int fmany(int a,float b,int c,int d,float e,int f,int g,int h,float i,int j,int k,int l){
 return a+(int)(b*10)+c*100+d*3+(int)(e*1000)+f*5+g*7+h*11+(int)(i*100)+j*13+k*17+l*19;}
float fnine(float a,float b,float c,float d,float e,float f,float g,float h,float i,int j,float k){
 return a+b*2+c*3+d*4+e*5+f*6+g*7+h*8+i*9+j*10+k*11;}
void P(float f){emit((int)(f*1000+(f<0?-0.5f:0.5f)));}
float g=2.5; int n=4;
int main(){
 float r=fmix(1.5,6,g); emit((int)(r*1000));
 for(int i=0;i<3;i++){ r=r+fmix(g,i,fmix(0.5,n,1.25)); emit((int)(r*1000)); }
 emit(fmany(1,2.5,3,4,0.125,6,7,8,0.75,10,11,12));
 emit(fmany(n,g,n+1,4,r,6,n*2,8,g*3,10,11,n)+fmany(1,0.5,1,1,0.5,1,1,1,0.5,1,1,1));
 r=fnine(1,2,3,4,5,6,7,8,9,10,11); emit((int)r);
 r=fnine(g,0.5,g,0.25,1,g,0.5,0.125,0.75,n,g); emit((int)(r*1000));
 P(r);emit(n);P(g);emit(5);P(r*2);emit(6);P(fmix(1,2,0.5));emit(7);
 printf("DONE\n"); return 0;}
