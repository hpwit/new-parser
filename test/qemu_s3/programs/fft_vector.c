#include <stdio.h>
#include <stdint.h>
// fft_vector.sc's FFT one number at a time, with the arithmetic of its PIE
// instructions: ee.vmul.s16 and ee.cmul.s16 keep the low 16 bits of the
// product shifted right by 16, ee.vadds.s16 and ee.vsubs.s16 stop at the
// ends (QEMU's at -32767: QEMU_SAT).
#define N 64
void emit(int v){printf("EMIT %d\n",v);}
int16_t table[] = {32767, 0, 0, 32767, 23169, 23169, -23169, 23169, 30272, 12539, -12539, 30272, 12539, 30272, -30272, 12539, 32137, 6392, -6392, 32137, 18204, 27244, -27244, 18204, 27244, 18204, -18204, 27244, 6392, 32137, -32137, 6392, 32609, 3211, -3211, 32609, 20787, 25329, -25329, 20787, 28897, 15446, -15446, 28897, 9511, 31356, -31356, 9511, 31356, 9511, -9511, 31356, 15446, 28897, -28897, 15446, 25329, 20787, -20787, 25329, 3211, 32609, -32609, 3211};
int16_t data[2 * N];
uint32_t seed = 11;
int rnd(int n){seed=seed*1103515245u+12345u; return ((seed>>16)&32767)%n;}
#ifdef QEMU_SAT
#define LOW -32767
#else
#define LOW -32768
#endif
static int16_t sat(int v){return v > 32767 ? 32767 : v < LOW ? LOW : v;}
static int16_t half(int16_t a){return (int16_t)(((int32_t)a * 32767) >> 16);}
static void fft(int16_t *d, const int16_t *w, int n)
{
   int ie = 1;
   for (int n2 = n / 2; n2 > 0; n2 >>= 1)
   {
      int ia = 0;
      for (int j = 0; j < ie; j++)
      {
         int32_t c = w[2 * j], s = w[2 * j + 1];
         for (int i = 0; i < n2; i++)
         {
            int m = ia + n2;
            int32_t mr = d[2 * m], mi = d[2 * m + 1];
            int16_t tr = (int16_t)((c * mr + s * mi) >> 16);
            int16_t ti = (int16_t)((c * mi - s * mr) >> 16);
            int16_t ar = half(d[2 * ia]), ai = half(d[2 * ia + 1]);
            d[2 * m] = sat(ar - tr);
            d[2 * m + 1] = sat(ai - ti);
            d[2 * ia] = sat(ar + tr);
            d[2 * ia + 1] = sat(ai + ti);
            ia++;
         }
         ia += n2;
      }
      ie <<= 1;
   }
}
int main(){
 for(int turn=0;turn<6;turn++){ int round=turn/2;
  for(int i=0;i<N;i++){
   int re=rnd(24000)-12000; int im=rnd(24000)-12000;
   if(round==1){re=((i%8)<4)?9000:-9000; im=0;}
   if(round==2){re=(i<N/2)?30000:-30000; im=(i%2)*20000-10000;}
   data[2*i]=re; data[2*i+1]=im;}
  fft(data,table,N);
  for(int i=0;i<2*N;i++) emit(data[i]);
 }
 printf("DONE\n"); return 0;}
