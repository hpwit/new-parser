// four FM voices into 16-bit samples: phases, tables, saturation
external void emit(int v);
struct voice
{
   uint32_t phase;
   uint32_t step;
   uint32_t mod;
   uint32_t modStep;
   int depth;
   int level;
};
voice v[4];
s_int wave[256];
s_int out[512];
void makeWave()
{
   // a parabola close to a sine
   for (int i = 0; i < 256; i++)
   {
      int x = i & 127;
      int y = (x * (128 - x)) << 3;
      if (i >= 128)
         y = 0 - y;
      if (y > 32767)
         y = 32767;
      wave[i] = y > -32768 ? y : -32767;
   }
}
void render(int n)
{
   for (int i = 0; i < n; i++)
   {
      int mix = 0;
      for (int k = 0; k < 4; k++)
      {
         v[k].mod += v[k].modStep;
         v[k].phase += v[k].step;
         int m = wave[v[k].mod >> 24] * v[k].depth;
         uint32_t p = v[k].phase + (m << 4);
         mix += (wave[p >> 24] * v[k].level) >> 8;
         v[k].level -= v[k].level >> 10;
      }
      if (mix > 32767)
         mix = 32767;
      if (mix < -32768)
         mix = -32768;
      out[i] = mix;
   }
}
void main()
{
   makeWave();
   for (int k = 0; k < 4; k++)
   {
      v[k].phase = 0;
      v[k].mod = 0;
      v[k].step = 10000000 + k * 3456789;
      v[k].modStep = 7000000 + k * 5551111;
      v[k].depth = 100 + k * 40;
      v[k].level = 250 - k * 30;
   }
   for (int f = 0; f < 4; f++)
   {
      render(512);
      int h = 0;
      for (int i = 0; i < 512; i++)
         h = h * 31 + out[i];
      emit(h);
   }
}
