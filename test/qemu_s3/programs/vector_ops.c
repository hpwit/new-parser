#include <stdio.h>
#include <stdint.h>
#include <string.h>
// vector_ops.sc in C: each vector function 8 numbers at a time, as the
// vector unit computes them. QEMU stops the saturating adds at -32767, the
// chip at -32768 (QEMU_SAT says which).
void emit(int v){printf("EMIT %d\n",v);}
#define N 1100
#ifdef QEMU_SAT
#define SATMIN (-32767)
#else
#define SATMIN (-32768)
#endif
typedef int16_t L[8];
int16_t rawA[N+40], rawB[N+40], rawD[N+40], rawE[N+40]; int16_t extra[64]; uint32_t seed=7;
int any(int n){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%n;}
int sumOf(int16_t *p,int n){int s=0; for(int i=0;i<n;i++) s+=p[i]*(i%31+1); return s;}
int16_t sat(int v){ if(v>32767) return 32767; if(v<SATMIN) return SATMIN; return (int16_t)v; }
int16_t add(int a,int b){return sat(a+b);} int16_t sub(int a,int b){return sat(a-b);}
int16_t mul(int a,int b,int n){return (int16_t)((a*b)>>n);}
int16_t lo16(int v){return (int16_t)v;}
int16_t mn(int a,int b){return a<b?a:b;} int16_t mx(int a,int b){return a>b?a:b;}
void prepare(int wide){ for(int i=0;i<N+32;i++){ rawA[i]=any(2*wide+1)-wide; rawB[i]=any(2*wide+1)-wide; rawD[i]=12345; rawE[i]=-4321; } }
int16_t stHigh[8], stLow[8], stTotal[8];
// 8 numbers of a and b to d and e (ua, ub: a and b are written too)
void block(int which,L a,L b,L d,L e,int k,int m,int *ua,int *ud,int *ue)
{
 L t,u; *ua=0; *ud=1; *ue=0;
 for(int i=0;i<8;i++) switch(which){
  case 0: d[i]=add(a[i],b[i]); break;
  case 1: d[i]=add(sub(a[i],b[i]),mul(a[i],b[i],0)); break;
  case 2: { int twice=k*2; int16_t p=mul(a[i],lo16(k),8);
            d[i]=add(sub(add(p,mul(a[i],8,0)),mul(b[i],1,2)),mul(b[i],lo16(twice),11)); } break;
  case 3: d[i]=sub((a[i]&b[i])|(~a[i]&lo16(m)),a[i]|3); break;
  case 4: { int16_t small=a[i]<b[i]?a[i]:b[i]; int v=mul(small,1,4);
            v=add(v,(a[i]==b[i])?5:0); v=add(v,(a[i]>=lo16(k))?16:0); v=add(v,(a[i]!=b[i])?64:0);
            v=add(v,(a[i]<=b[i])?256:0); v=add(v,(a[i]>b[i])?1024:0); d[i]=v; } break;
  case 5: { int v=mul(mn(a[i],b[i]),1,1); v=add(v,mul(mx(a[i],lo16(k)),1,2));
            v=add(v,mul(mn(mx(b[i],-1000),2000),1,1)); v=add(v,mul(mx(a[i],sub(0,a[i])),1,3)); d[i]=v; } break;
  case 6: { int16_t na=add(a[i],b[i]); int16_t nb=sub(na,b[i]); t[i]=na; u[i]=nb; } break;
  case 10: d[i]=add(i,lo16(k)); break;
  case 11: { int16_t A=a[i],B=b[i];
     int16_t v1=mul(A,3,2),v2=mul(B,5,3),v3=mul(A,7,4),v4=mul(B,9,4),v5=mul(A,11,5),v6=mul(B,13,5),v7=mul(A,15,6),v8=mul(B,17,6),v9=mul(A,19,7),v10=mul(B,21,7),v11=mul(A,23,8);
     d[i]=add(sub(add(sub(add(v1&v2,v3|v4),v5&v6),v7|v8),v9&v10),v11);
     e[i]=add(add(sub(add(sub(mx(v1,v11),mn(v2,v10)),v3&v9),v4|v8),v5&v7),v6); } break;
 }
 if(which==6){ memcpy(a,t,16); memcpy(b,u,16); *ua=1; *ud=0; }
 if(which==7){ // products(n, a, b, d, e, m, k): check() has exchanged k and m
   for(int p=0;p<4;p++){ int ar=a[2*p],ai=a[2*p+1],br=b[2*p],bi=b[2*p+1];
     d[2*p]=(int16_t)((ar*br-ai*bi)>>15); d[2*p+1]=(int16_t)((ar*bi+ai*br)>>15);
     int cr=lo16(k),ci=lo16(m);
     e[2*p]=(int16_t)((ar*cr+ai*ci)>>14); e[2*p+1]=(int16_t)((ar*ci-ai*cr)>>14); }
   *ue=1; }
 if(which==8){ static const int s1[8]={1,0,3,2,5,4,7,6}, s2[8]={2,3,0,1,6,7,4,5}, s4[8]={4,5,6,7,0,1,2,3};
   for(int i=0;i<8;i++){ d[i]=add(mul(a[s1[i]],1,1),mul(b[s2[i]],1,1)); e[i]=sub(a[s4[i]],i+1); }
   *ue=1; }
 if(which==9){ for(int p=0;p<4;p++){ d[2*p]=a[p]; d[2*p+1]=b[p]; } }
 if(which==11) *ue=1;
}
void check(int which,int n,int da,int db,int dd)
{
 int oa=8+da, ob=8+db, od=8+dd, oe=8+dd;
 int wide=16000; if(which<6) wide=16383; if(which==0) wide=16383*2;
 prepare(wide);
 int k=any(4001)-2000; int m=any(30001)-15000;
 if(which==7){ int t=k; k=m; m=t; }
 if(which==12){
   for(int i=0;i<8;i++){ stHigh[i]=-32768; stLow[i]=32767; stTotal[i]=0; }
   for(int i=0;i<n;i++){ int16_t v=rawA[oa+i]; int l=i%8; stHigh[l]=mx(stHigh[l],v); stLow[l]=mn(stLow[l],v); stTotal[l]=add(stTotal[l],mul(v,1,6)); }
   int h=stHigh[0],l=stLow[0],s=0; for(int i=0;i<8;i++){ if(stHigh[i]>h)h=stHigh[i]; if(stLow[i]<l)l=stLow[i]; s+=stTotal[i]; }
   emit(h-l+s*3);
 } else {
   for(int at=0;at<n;at+=8){
     L a,b,d,e; int ua,ud,ue; int c=n-at<8?n-at:8;
     for(int i=0;i<8;i++){ a[i]=i<c?rawA[oa+at+i]:0; b[i]=i<c?rawB[ob+at+i]:0; }
     block(which,a,b,d,e,k,m,&ua,&ud,&ue);
     for(int i=0;i<c;i++){ if(ua){ rawA[oa+at+i]=a[i]; rawB[ob+at+i]=b[i]; } if(ud) rawD[od+at+i]=d[i]; if(ue) rawE[oe+at+i]=e[i]; }
   }
   if(which==6){ emit(sumOf(&rawA[oa-4],n+8)); emit(sumOf(&rawB[ob-4],n+8)); }
 }
 emit(sumOf(&rawD[od-4],n+8)); emit(sumOf(&rawE[oe-4],n+8));
}
int main(){
 for(int which=0;which<13;which++){
   check(which,8,0,0,0); check(which,64,0,0,0); check(which,1096,0,0,0);
   check(which,8,1,0,0); check(which,136,0,0,3); check(which,256,1,1,1); check(which,1096,5,3,0);
   if(which<7||which>9){ check(which,1,0,0,0); check(which,7,0,0,0); check(which,13,2,0,1); check(which,130,0,0,0); check(which,259,0,4,0); check(which,1001,3,0,0); }
 }
 emit(0);
 prepare(1000);
 for(int at=0;at<64;at+=8) for(int i=0;i<8;i++) rawA[8+at+i]=add(rawA[at+i],rawA[at+i]);
 emit(sumOf(rawA,80));
 prepare(9000);
 for(int i=0;i<64;i++) rawA[i]=add(rawA[i],rawB[i]);
 for(int i=0;i<61;i++) rawB[3+i]=add(rawB[3+i],rawA[1+i]);
 emit(sumOf(rawA,80)); emit(sumOf(rawB,80));
 prepare(9000);
 for(int i=0;i<64;i++) rawD[i]=add(rawA[i],rawB[i]);
 for(int i=0;i<8;i++) rawD[65+i]=add(rawA[67+i],rawB[70+i]);
 emit(sumOf(rawD,80));
 { int m=-32768; for(int i=0;i<8;i++) m=mx(m,rawA[i]); emit(m);
   for(int i=8;i<16;i++) m=mx(m,rawA[i]); emit(m);
   m=-32768; for(int i=16;i<24;i++) m=mx(m,rawA[i]); emit(m);
   for(int i=24;i<32;i++) m=mx(m,rawA[i]); emit(m);
   m=-32768; for(int i=3;i<24;i++) m=mx(m,rawA[i]); emit(m); }
 for(int i=0;i<8;i++){ extra[i]=add(rawA[i],3); rawD[i]=sub(rawB[i],-4); rawE[i]=mul(rawA[i],5,4); }
 for(int i=8;i<56;i++){ extra[i]=add(rawA[i],7); rawD[i]=sub(rawB[i],9); rawE[i]=mul(rawA[i],-11,4); }
 emit(sumOf(rawD,80)); emit(sumOf(rawE,80)); emit(sumOf(extra,64));
 prepare(100); emit(sumOf(rawD,N+32));
 printf("DONE\n"); return 0;}
