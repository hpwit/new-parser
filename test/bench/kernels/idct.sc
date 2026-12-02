// 8x8 inverse DCT as in JPEG: long straight-line integer code, int16
external void emit(int v);
s_int blk[64];
uint8_t pix[64];
int clip(int x)
{
   if (x < 0)
      return 0;
   if (x > 255)
      return 255;
   return x;
}
void idct1(int o, int s, int sh, int bias)
{
   int x0 = (blk[o] << 11) + bias;
   int x1 = blk[o + 4 * s] << 11;
   int x2 = blk[o + 6 * s];
   int x3 = blk[o + 2 * s];
   int x4 = blk[o + s];
   int x5 = blk[o + 7 * s];
   int x6 = blk[o + 5 * s];
   int x7 = blk[o + 3 * s];
   int x8 = 565 * (x4 + x5);
   x4 = x8 + 2276 * x4;
   x5 = x8 - 3406 * x5;
   x8 = 2408 * (x6 + x7);
   x6 = x8 - 799 * x6;
   x7 = x8 - 4017 * x7;
   x8 = x0 + x1;
   x0 -= x1;
   x1 = 1108 * (x3 + x2);
   x2 = x1 - 3784 * x2;
   x3 = x1 + 1568 * x3;
   x1 = x4 + x6;
   x4 -= x6;
   x6 = x5 + x7;
   x5 -= x7;
   x7 = x8 + x3;
   x8 -= x3;
   x3 = x0 + x2;
   x0 -= x2;
   x2 = (181 * (x4 + x5) + 128) >> 8;
   x4 = (181 * (x4 - x5) + 128) >> 8;
   blk[o] = (x7 + x1) >> sh;
   blk[o + s] = (x3 + x2) >> sh;
   blk[o + 2 * s] = (x0 + x4) >> sh;
   blk[o + 3 * s] = (x8 + x6) >> sh;
   blk[o + 4 * s] = (x8 - x6) >> sh;
   blk[o + 5 * s] = (x0 - x4) >> sh;
   blk[o + 6 * s] = (x3 - x2) >> sh;
   blk[o + 7 * s] = (x7 - x1) >> sh;
}
void main()
{
   int h = 0;
   for (int n = 0; n < 40; n++)
   {
      for (int i = 0; i < 64; i++)
         blk[i] = 0;
      blk[0] = n * 13 - 200;
      blk[1] = n * 5 - 60;
      blk[8] = 90 - n * 4;
      blk[9] = n;
      blk[18] = 20 - n;
      blk[35] = n - 11;
      for (int i = 0; i < 8; i++)
         idct1(i * 8, 1, 8, 128);
      for (int i = 0; i < 8; i++)
         idct1(i, 8, 14, 8192);
      for (int i = 0; i < 64; i++)
      {
         pix[i] = clip(blk[i] + 128);
         h = h * 31 + pix[i];
      }
   }
   emit(h);
}
