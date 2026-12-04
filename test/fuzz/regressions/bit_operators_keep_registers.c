// & | << >> % each kept a register: a statement with several of them worked its way down from a15 to a6, where an array store keeps its address, and stored through a temporary (it hung).
#include <stdio.h>
#include <stdint.h>
static void emit(int v) { printf("EMIT %d\n", v); }
int t[4];
int16_t s[4];
uint8_t bytes[4];
static int pack(int r, int g, int b) { return ((r & 255) << 16) | ((g & 255) << 8) | (b & 255); }
int main()
{
   int a = 16691570;
   int b = 16624750;
   t[1] = ((((a >> 16) & 255) | ((b >> 16) & 255)) - (((a >> 16) & 255) & ((b >> 16) & 255)));
   emit(t[1]);
   int k = 2;
   t[k] = ((((a >> 8) & 255) | ((b >> 8) & 255)) - (((a >> 8) & 255) & ((b >> 8) & 255)));
   emit(t[k]);
   s[3] = (((a & 255) | (b & 255)) - ((a & 255) & (b & 255))) + (((a >> 4) & 15) << 4) + ((b >> 20) % 7);
   emit(s[3]);
   bytes[0] = ((a >> 3) & 31) | (((b >> 5) & 3) << 5) | (((a >> 9) & 1) << 7);
   emit(bytes[0]);
   t[0] = pack((a >> 16) & 255, (b >> 8) & 255, (a | b) & 255) + (((a % 1000) << 2) | ((b % 1000) >> 2));
   emit(t[0]);
   int r = ((((a >> 16) & 255) | ((b >> 16) & 255)) - (((a >> 16) & 255) & ((b >> 16) & 255))) * ((a & 7) + 1);
   emit(r);
   t[3] = ((((a >> 1) & 3) << 2) | (((b >> 2) & 3) << 4) | (((a >> 3) & 3) << 6) | (((b >> 4) & 3) << 8)) + (((a >> 5) % 5) | ((b >> 6) % 3));
   emit(t[3]);
   emit(a);
   emit(b);
   emit(k);
   printf("DONE\n");
   return 0;
}
