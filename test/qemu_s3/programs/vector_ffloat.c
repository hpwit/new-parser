#include <stdio.h>
#include <stdint.h>
// vector_ffloat.sc in C, on the whole numbers the arrays hold (256 for 1).
// QEMU stops the saturating adds at -32767, the chip at -32768 (QEMU_SAT).
void emit(int v){printf("EMIT %d\n",v);}
#define N 64
#ifdef QEMU_SAT
#define SATMIN (-32767)
#else
#define SATMIN (-32768)
#endif
int16_t a[N+8], b[N+8], n[N+8], d[N+8], e[N+8]; uint32_t seed=5;
int any(int limit){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%limit;}
int sumOf(int16_t *p,int c){int s=0; for(int i=0;i<c;i++) s+=p[i]*(i%31+1); return s;}
int16_t sat(int v){ if(v>32767) return 32767; if(v<SATMIN) return SATMIN; return (int16_t)v; }
int16_t add(int x,int y){return sat(x+y);} int16_t sub(int x,int y){return sat(x-y);}
int16_t mul(int x,int y,int s){return (int16_t)((x*y)>>s);}
int16_t mn(int x,int y){return x<y?x:y;} int16_t mx(int x,int y){return x>y?x:y;}
void prepare(){ for(int i=0;i<N+8;i++){ a[i]=any(4001)-2000; b[i]=any(4001)-2000; n[i]=any(7)-3; d[i]=1234; e[i]=-4321; } }
void gain(int16_t *in,int16_t *out,int c){ for(int i=0;i<c;i++) out[i]=add(mul(in[i],192,8),384); }
void mix(int16_t *x,int16_t *y,int16_t *out,int c,int k,int rest){ for(int i=0;i<c;i++) out[i]=add(mul(x[i],k,8),mul(y[i],rest,8)); }
int peak(int16_t *x,int c){ int16_t best[8]; for(int i=0;i<8;i++) best[i]=-32768;
  for(int i=0;i<c;i++) best[i%8]=mx(best[i%8],mx(x[i],sub(0,x[i]))); int m=best[0]; for(int i=1;i<8;i++) if(best[i]>m) m=best[i]; return m; }
int main(){
 prepare(); gain(a,d,8); emit(sumOf(d,N+8)); gain(a,d,N); emit(sumOf(d,N+8)); gain(a+3,d+1,61); emit(sumOf(d,N+8));
 prepare(); mix(a,b,d,N,64,192); emit(sumOf(d,N+8)); mix(a,b,e,N,128,128); emit(sumOf(e,N+8)); mix(a+8,b+8,d,8,192,64); emit(sumOf(d,N+8));
 prepare();
 for(int i=0;i<N;i++){ int16_t p=mul(a[i],b[i],8), q=mul(a[i],n[i],0); d[i]=sub(add(p,q),128); e[i]=mul(add(a[i],128),1,8); }
 emit(sumOf(d,N+8)); emit(sumOf(e,N+8));
 prepare();
 for(int i=0;i<N;i++){ int16_t big=a[i]>b[i]?a[i]:b[i]; int16_t limited=mn(mx(big,-640),832);
   d[i]=n[i]>1?limited:add(mn(a[i],128),(int16_t)(n[i]*256)); }
 emit(sumOf(d,N+8));
 prepare();
 for(int i=0;i<N;i++) d[i]=add(mul((i%8)*32,384,8),256);
 emit(sumOf(d,N+8));
 prepare();
 emit(peak(a,N)); emit(peak(b+2,21));
 { int16_t sum[8]; for(int i=0;i<8;i++) sum[i]=128; for(int i=0;i<N;i++) sum[i%8]=add(sum[i%8],mul(a[i],1,4)); int s=0; for(int i=0;i<8;i++) s+=sum[i]; emit(s); }
 for(int r=0;r<2;r++){ int16_t *x=r==0?a:n; int16_t best[8]; for(int i=0;i<8;i++) best[i]=-25728; for(int i=0;i<N;i++) best[i%8]=mx(best[i%8],x[i]);
   int m=best[0]; for(int i=1;i<8;i++) if(best[i]>m) m=best[i]; emit(m/256); }
 printf("DONE\n"); return 0;}
