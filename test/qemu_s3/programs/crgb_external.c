#include <stdio.h>
#include <stdint.h>
typedef struct { uint8_t red, green, blue; } CRGB;
static CRGB rgb(int r, int g, int b) { CRGB c = {(uint8_t)r, (uint8_t)g, (uint8_t)b}; return c; }
static void emit(int v) { printf("EMIT %d\n", v); }
CRGB extarr[21];
CRGB buf[21];
CRGB *extptr = buf;
int main()
{
   for (int i = 0; i < 21; i++)
   {
      extarr[i] = rgb(i, i * 2, i * 3);
      extptr[i] = rgb(100 + i, 50 + i, 200 - i);
   }
   extarr[3].red = 255;
   extarr[4].green += 9;
   int k = 7;
   extptr[k].blue = 1;
   extptr[k + 1].red++;
   CRGB *p = extptr;
   p[2].green = p[3].red;
   for (int i = 0; i < 21; i++)
   {
      emit(extarr[i].red);
      emit(extarr[i].green);
      emit(extarr[i].blue);
      emit(extptr[i].red);
      emit(extptr[i].green);
      emit(extptr[i].blue);
   }
   printf("DONE\n");
   return 0;
}
