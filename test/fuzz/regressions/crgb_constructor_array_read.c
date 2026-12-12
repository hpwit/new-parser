// CRGB(r, g, b) whose last value reads an array at a variable index: the array read's own position took a component's, and the stores went one place early (leds[k] = CRGB(rg & 255, (rg >> 8) & 255, bTab[h]) stored h as the red).
#include <stdio.h>
#include <stdint.h>
typedef struct { uint8_t red, green, blue; } CRGB;
static CRGB rgb(int r, int g, int b) { CRGB c = {(uint8_t)r, (uint8_t)g, (uint8_t)b}; return c; }
static void emit(int v) { printf("EMIT %d\n", v); }
int16_t rgTab[256];
int16_t bTab[256];
CRGB leds[16];
CRGB solo;

int main()
{
   for (int h = 0; h < 256; h++)
   {
      rgTab[h] = (int16_t)(h * 300 - 30000);
      bTab[h] = (int16_t)(h * h);
   }
   for (int k = 0; k < 16; k++)
   {
      int h = k * 13;
      int rg = rgTab[h];
      leds[k] = rgb(rg & 255, (rg >> 8) & 255, bTab[h]);
   }
   int j = 5;
   solo = rgb(bTab[j], rgTab[j + 1] & 255, bTab[j + 2]);
   for (int k = 0; k < 16; k++)
   {
      emit(leds[k].red);
      emit(leds[k].green);
      emit(leds[k].blue);
   }
   emit(solo.red);
   emit(solo.green);
   emit(solo.blue);
   printf("DONE\n");
   return 0;
}
