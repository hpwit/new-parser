// RGB565 pixels mixed with an alpha, as a game's sprites
external void emit(int v);
uint16_t dst[2048];
uint16_t src[2048];
uint8_t alpha[2048];
void blend(int n)
{
   for (int i = 0; i < n; i++)
   {
      int a = alpha[i] >> 3;
      int s = src[i];
      int d = dst[i];
      int r = ((((s >> 11) - (d >> 11)) * a) >> 5) + (d >> 11);
      int g = (((((s >> 5) & 63) - ((d >> 5) & 63)) * a) >> 5) + ((d >> 5) & 63);
      int b = ((((s & 31) - (d & 31)) * a) >> 5) + (d & 31);
      dst[i] = (r << 11) | (g << 5) | b;
   }
}
void main()
{
   for (int i = 0; i < 2048; i++)
   {
      dst[i] = i * 31;
      src[i] = i * 977 + 5;
      alpha[i] = i * 3;
   }
   for (int k = 0; k < 6; k++)
      blend(2048);
   int h = 0;
   for (int i = 0; i < 2048; i++)
      h = h * 31 + dst[i];
   emit(h);
}
