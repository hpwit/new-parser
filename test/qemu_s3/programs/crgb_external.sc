// CRGB members through the sketch's LEDs: an external CRGB array (extarr) and
// an external CRGB pointer (extptr), written and read as red, green, blue.
external void emit(int v);
external CRGB extarr[21];
external CRGB *extptr;

void main()
{
   for (int i = 0; i < 21; i++)
   {
      extarr[i] = CRGB(i, i * 2, i * 3);
      extptr[i] = CRGB(100 + i, 50 + i, 200 - i);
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
}
