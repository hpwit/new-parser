// CRGB(r, g, b) whose last value reads an array at a variable index: the array read's own position took a component's, and the stores went one place early (leds[k] = CRGB(rg & 255, (rg >> 8) & 255, bTab[h]) stored h as the red).
external void emit(int v);
s_int rgTab[256];
s_int bTab[256];
CRGB leds[16];
CRGB solo;

void main()
{
   for (int h = 0; h < 256; h++)
   {
      rgTab[h] = h * 300 - 30000;
      bTab[h] = h * h;
   }
   for (int k = 0; k < 16; k++)
   {
      int h = k * 13;
      int rg = rgTab[h];
      leds[k] = CRGB(rg & 255, (rg >> 8) & 255, bTab[h]);
   }
   int j = 5;
   solo = CRGB(bTab[j], rgTab[j + 1] & 255, bTab[j + 2]);
   for (int k = 0; k < 16; k++)
   {
      emit(leds[k].red);
      emit(leds[k].green);
      emit(leds[k].blue);
   }
   emit(solo.red);
   emit(solo.green);
   emit(solo.blue);
}
