// Written by test/bench/run.py --sketch from test/bench/kernels: do not edit.
// Each kernel twice: as C++ in a namespace, and as a script's text.

namespace k_blend565
{
// RGB565 pixels mixed with an alpha, as a game's sprites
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
}
static const char script_blend565[] = R"EOF(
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
)EOF";

namespace k_crc32
{
// table of 32-bit values, unsigned shifts; no xor operator: (a|b)-(a&b)
uint32_t table[256];
uint8_t data[4096];
void makeTable()
{
   for (int i = 0; i < 256; i++)
   {
      uint32_t c = i;
      for (int k = 0; k < 8; k++)
      {
         if ((c & 1) == 1)
         {
            c = c >> 1;
            c = (c | 0xEDB88320) - (c & 0xEDB88320);
         }
         else
            c = c >> 1;
      }
      table[i] = c;
   }
}
uint32_t crc(int n)
{
   uint32_t c = 0xFFFFFFFF;
   for (int i = 0; i < n; i++)
   {
      uint32_t d = data[i];
      uint32_t x = (c | d) - (c & d);
      uint32_t t = table[x & 255];
      uint32_t s = c >> 8;
      c = (s | t) - (s & t);
   }
   return ~c;
}
void main()
{
   makeTable();
   for (int i = 0; i < 4096; i++)
      data[i] = i * 7 + (i >> 5);
   emit(crc(9));
   for (int k = 0; k < 8; k++)
   {
      data[k] = k;
      emit(crc(4096));
   }
}
}
static const char script_crc32[] = R"EOF(
// table of 32-bit values, unsigned shifts; no xor operator: (a|b)-(a&b)
external void emit(int v);
uint32_t table[256];
uint8_t data[4096];
void makeTable()
{
   for (int i = 0; i < 256; i++)
   {
      uint32_t c = i;
      for (int k = 0; k < 8; k++)
      {
         if ((c & 1) == 1)
         {
            c = c >> 1;
            c = (c | 0xEDB88320) - (c & 0xEDB88320);
         }
         else
            c = c >> 1;
      }
      table[i] = c;
   }
}
uint32_t crc(int n)
{
   uint32_t c = 0xFFFFFFFF;
   for (int i = 0; i < n; i++)
   {
      uint32_t d = data[i];
      uint32_t x = (c | d) - (c & d);
      uint32_t t = table[x & 255];
      uint32_t s = c >> 8;
      c = (s | t) - (s & t);
   }
   return ~c;
}
void main()
{
   makeTable();
   for (int i = 0; i < 4096; i++)
      data[i] = i * 7 + (i >> 5);
   emit(crc(9));
   for (int k = 0; k < 8; k++)
   {
      data[k] = k;
      emit(crc(4096));
   }
}
)EOF";

namespace k_dense8
{
// neural network layers: int8 weights and activations, multiply-add
int8_t weights[64 * 128];
int8_t input[128];
int8_t output[64];
int bias[64];
void dense(int nIn, int nOut)
{
   for (int o = 0; o < nOut; o++)
   {
      int s = bias[o];
      int p = o * nIn;
      for (int i = 0; i < nIn; i++)
         s += weights[p + i] * input[i];
      s = s >> 9;
      if (s < 0)
         s = 0;
      if (s > 127)
         s = 127;
      output[o] = s;
   }
}
void main()
{
   for (int i = 0; i < 64 * 128; i++)
      weights[i] = (i * 73 + (i >> 4)) & 255;
   for (int i = 0; i < 64; i++)
      bias[i] = i * 50 - 1000;
   int h = 0;
   for (int k = 0; k < 4; k++)
   {
      for (int i = 0; i < 128; i++)
         input[i] = (i * (k + 5)) & 127;
      dense(128, 64);
      for (int i = 0; i < 64; i++)
         h = h * 31 + output[i];
      emit(h);
   }
}
}
static const char script_dense8[] = R"EOF(
// neural network layers: int8 weights and activations, multiply-add
external void emit(int v);
int8_t weights[64 * 128];
int8_t input[128];
int8_t output[64];
int bias[64];
void dense(int nIn, int nOut)
{
   for (int o = 0; o < nOut; o++)
   {
      int s = bias[o];
      int p = o * nIn;
      for (int i = 0; i < nIn; i++)
         s += weights[p + i] * input[i];
      s = s >> 9;
      if (s < 0)
         s = 0;
      if (s > 127)
         s = 127;
      output[o] = s;
   }
}
void main()
{
   for (int i = 0; i < 64 * 128; i++)
      weights[i] = (i * 73 + (i >> 4)) & 255;
   for (int i = 0; i < 64; i++)
      bias[i] = i * 50 - 1000;
   int h = 0;
   for (int k = 0; k < 4; k++)
   {
      for (int i = 0; i < 128; i++)
         input[i] = (i * (k + 5)) & 127;
      dense(128, 64);
      for (int i = 0; i < 64; i++)
         h = h * 31 + output[i];
      emit(h);
   }
}
)EOF";

namespace k_fft16
{
// fixed-point FFT of 256 points: 16-bit arrays, 32-bit products, strides
s_int re[256];
s_int im[256];
s_int cosT[128];
s_int sinT[128];
void tables()
{
   // the rotation by 2*pi/256, in Q30 steps of Q14 values
   int c = 16384;
   int s = 0;
   for (int i = 0; i < 128; i++)
   {
      cosT[i] = c;
      sinT[i] = s;
      int nc = (c * 16379 - s * 402 + 8192) >> 14;
      s = (s * 16379 + c * 402 + 8192) >> 14;
      c = nc;
   }
}
void fft()
{
   int j = 0;
   for (int i = 0; i < 255; i++)
   {
      if (i < j)
      {
         int t = re[i];
         re[i] = re[j];
         re[j] = t;
         t = im[i];
         im[i] = im[j];
         im[j] = t;
      }
      int m = 128;
      while (m <= j)
      {
         j -= m;
         m = m >> 1;
      }
      j += m;
   }
   int half = 1;
   int step = 128;
   while (half < 256)
   {
      for (int k = 0; k < half; k++)
      {
         int c = cosT[k * step];
         int s = sinT[k * step];
         for (int i = k; i < 256; i += half + half)
         {
            int p = i + half;
            int tr = (re[p] * c + im[p] * s) >> 15;
            int ti = (im[p] * c - re[p] * s) >> 15;
            int ar = re[i] >> 1;
            int ai = im[i] >> 1;
            re[p] = ar - tr;
            im[p] = ai - ti;
            re[i] = ar + tr;
            im[i] = ai + ti;
         }
      }
      half = half + half;
      step = step >> 1;
   }
}
void main()
{
   tables();
   for (int k = 0; k < 4; k++)
   {
      for (int i = 0; i < 256; i++)
      {
         re[i] = ((i * (k + 3) * 37) & 1023) * 20 - 10000;
         im[i] = 0;
      }
      fft();
      int h = 0;
      for (int i = 0; i < 256; i++)
         h = h * 31 + re[i] * 3 + im[i];
      emit(h);
   }
}
}
static const char script_fft16[] = R"EOF(
// fixed-point FFT of 256 points: 16-bit arrays, 32-bit products, strides
external void emit(int v);
s_int re[256];
s_int im[256];
s_int cosT[128];
s_int sinT[128];
void tables()
{
   // the rotation by 2*pi/256, in Q30 steps of Q14 values
   int c = 16384;
   int s = 0;
   for (int i = 0; i < 128; i++)
   {
      cosT[i] = c;
      sinT[i] = s;
      int nc = (c * 16379 - s * 402 + 8192) >> 14;
      s = (s * 16379 + c * 402 + 8192) >> 14;
      c = nc;
   }
}
void fft()
{
   int j = 0;
   for (int i = 0; i < 255; i++)
   {
      if (i < j)
      {
         int t = re[i];
         re[i] = re[j];
         re[j] = t;
         t = im[i];
         im[i] = im[j];
         im[j] = t;
      }
      int m = 128;
      while (m <= j)
      {
         j -= m;
         m = m >> 1;
      }
      j += m;
   }
   int half = 1;
   int step = 128;
   while (half < 256)
   {
      for (int k = 0; k < half; k++)
      {
         int c = cosT[k * step];
         int s = sinT[k * step];
         for (int i = k; i < 256; i += half + half)
         {
            int p = i + half;
            int tr = (re[p] * c + im[p] * s) >> 15;
            int ti = (im[p] * c - re[p] * s) >> 15;
            int ar = re[i] >> 1;
            int ai = im[i] >> 1;
            re[p] = ar - tr;
            im[p] = ai - ti;
            re[i] = ar + tr;
            im[i] = ai + ti;
         }
      }
      half = half + half;
      step = step >> 1;
   }
}
void main()
{
   tables();
   for (int k = 0; k < 4; k++)
   {
      for (int i = 0; i < 256; i++)
      {
         re[i] = ((i * (k + 3) * 37) & 1023) * 20 - 10000;
         im[i] = 0;
      }
      fft();
      int h = 0;
      for (int i = 0; i < 256; i++)
         h = h * 31 + re[i] * 3 + im[i];
      emit(h);
   }
}
)EOF";

namespace k_fib
{
// nothing but calls
int fib(int n)
{
   if (n < 2)
      return n;
   return fib(n - 1) + fib(n - 2);
}
void main()
{
   emit(fib(18));
}
}
static const char script_fib[] = R"EOF(
// nothing but calls
external void emit(int v);
int fib(int n)
{
   if (n < 2)
      return n;
   return fib(n - 1) + fib(n - 2);
}
void main()
{
   emit(fib(18));
}
)EOF";

namespace k_fir
{
// 16-bit samples through a 32-tap filter, saturated
s_int x[1056];
s_int y[1024];
s_int taps[32];
int sat(int v)
{
   return v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
}
void fir(int n)
{
   for (int i = 0; i < n; i++)
   {
      int s = 16384;
      for (int k = 0; k < 32; k++)
         s += x[i + k] * taps[k];
      y[i] = sat(s >> 15);
   }
}
void main()
{
   for (int i = 0; i < 1056; i++)
      x[i] = ((i * 7919) & 65535) - 32768;
   for (int k = 0; k < 32; k++)
      taps[k] = (k < 16 ? k : 31 - k) * 250;
   fir(1024);
   int h = 0;
   for (int i = 0; i < 1024; i++)
      h = h * 31 + y[i];
   emit(h);
}
}
static const char script_fir[] = R"EOF(
// 16-bit samples through a 32-tap filter, saturated
external void emit(int v);
s_int x[1056];
s_int y[1024];
s_int taps[32];
int sat(int v)
{
   return v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
}
void fir(int n)
{
   for (int i = 0; i < n; i++)
   {
      int s = 16384;
      for (int k = 0; k < 32; k++)
         s += x[i + k] * taps[k];
      y[i] = sat(s >> 15);
   }
}
void main()
{
   for (int i = 0; i < 1056; i++)
      x[i] = ((i * 7919) & 65535) - 32768;
   for (int k = 0; k < 32; k++)
      taps[k] = (k < 16 ? k : 31 - k) * 250;
   fir(1024);
   int h = 0;
   for (int i = 0; i < 1024; i++)
      h = h * 31 + y[i];
   emit(h);
}
)EOF";

namespace k_hash
{
// open-addressing hash table of 32-bit keys, unsigned modulo
uint32_t keys[1021];
int values[1021];
int find(uint32_t k)
{
   int i = k % 1021;
   while (keys[i] != 0 && keys[i] != k)
   {
      i++;
      if (i == 1021)
         i = 0;
   }
   return i;
}
void main()
{
   uint32_t seed = 99;
   int distinct = 0;
   for (int n = 0; n < 6000; n++)
   {
      seed = seed * 1664525 + 1013904223;
      uint32_t k = ((seed >> 12) % 700) * 2654435 + 1;
      int i = find(k);
      if (keys[i] == 0)
      {
         keys[i] = k;
         distinct++;
      }
      values[i]++;
   }
   emit(distinct);
   int h = 0;
   for (int i = 0; i < 1021; i++)
      h = h * 31 + values[i];
   emit(h);
}
}
static const char script_hash[] = R"EOF(
// open-addressing hash table of 32-bit keys, unsigned modulo
external void emit(int v);
uint32_t keys[1021];
int values[1021];
int find(uint32_t k)
{
   int i = k % 1021;
   while (keys[i] != 0 && keys[i] != k)
   {
      i++;
      if (i == 1021)
         i = 0;
   }
   return i;
}
void main()
{
   uint32_t seed = 99;
   int distinct = 0;
   for (int n = 0; n < 6000; n++)
   {
      seed = seed * 1664525 + 1013904223;
      uint32_t k = ((seed >> 12) % 700) * 2654435 + 1;
      int i = find(k);
      if (keys[i] == 0)
      {
         keys[i] = k;
         distinct++;
      }
      values[i]++;
   }
   emit(distinct);
   int h = 0;
   for (int i = 0; i < 1021; i++)
      h = h * 31 + values[i];
   emit(h);
}
)EOF";

namespace k_idct
{
// 8x8 inverse DCT as in JPEG: long straight-line integer code, int16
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
}
static const char script_idct[] = R"EOF(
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
)EOF";

namespace k_lz77
{
// compression with hash chains, then decompression: bytes, branches
uint8_t src[1024];
uint8_t packed[2048];
uint8_t dst[1024];
s_int head[256];
s_int prev[1024];
int pack(int n)
{
   int out = 0;
   for (int i = 0; i < 256; i++)
      head[i] = -1;
   int i = 0;
   while (i < n)
   {
      int best = 0;
      int bestPos = 0;
      int h = 0;
      if (i + 3 < n)
      {
         h = (src[i] * 33 + src[i + 1] * 7 + src[i + 2] * 131) & 255;
         int c = head[h];
         int tries = 8;
         while (c >= 0 && tries > 0)
         {
            int len = 0;
            while (len < 130 && i + len < n && src[c + len] == src[i + len])
               len++;
            if (len > best)
            {
               best = len;
               bestPos = c;
            }
            c = prev[c];
            tries--;
         }
         prev[i] = head[h];
         head[h] = i;
      }
      if (best >= 4)
      {
         int d = i - bestPos;
         packed[out] = 128 + best - 4;
         packed[out + 1] = d & 255;
         packed[out + 2] = d >> 8;
         out += 3;
         i += best;
      }
      else
      {
         packed[out] = 1;
         packed[out + 1] = src[i];
         out += 2;
         i++;
      }
   }
   return out;
}
int unpack(int n)
{
   int o = 0;
   int i = 0;
   while (i < n)
   {
      int c = packed[i];
      if (c >= 128)
      {
         int len = c - 124;
         int from0 = o - (packed[i + 1] | (packed[i + 2] << 8));
         for (int k = 0; k < len; k++)
            dst[o + k] = dst[from0 + k];
         o += len;
         i += 3;
      }
      else
      {
         dst[o] = packed[i + 1];
         o++;
         i += 2;
      }
   }
   return o;
}
void main()
{
   uint32_t seed = 7;
   for (int i = 0; i < 1024; i++)
   {
      seed = seed * 1103515245 + 12345;
      if (i > 64 && ((seed >> 20) & 15) != 0)
         src[i] = src[i - 61];
      else
         src[i] = (seed >> 16) & 63;
   }
   int n = pack(1024);
   emit(n);
   emit(unpack(n));
   int bad = 0;
   for (int i = 0; i < 1024; i++)
   {
      if (src[i] != dst[i])
         bad++;
   }
   emit(bad);
}
}
static const char script_lz77[] = R"EOF(
// compression with hash chains, then decompression: bytes, branches
external void emit(int v);
uint8_t src[1024];
uint8_t packed[2048];
uint8_t dst[1024];
s_int head[256];
s_int prev[1024];
int pack(int n)
{
   int out = 0;
   for (int i = 0; i < 256; i++)
      head[i] = -1;
   int i = 0;
   while (i < n)
   {
      int best = 0;
      int bestPos = 0;
      int h = 0;
      if (i + 3 < n)
      {
         h = (src[i] * 33 + src[i + 1] * 7 + src[i + 2] * 131) & 255;
         int c = head[h];
         int tries = 8;
         while (c >= 0 && tries > 0)
         {
            int len = 0;
            while (len < 130 && i + len < n && src[c + len] == src[i + len])
               len++;
            if (len > best)
            {
               best = len;
               bestPos = c;
            }
            c = prev[c];
            tries--;
         }
         prev[i] = head[h];
         head[h] = i;
      }
      if (best >= 4)
      {
         int d = i - bestPos;
         packed[out] = 128 + best - 4;
         packed[out + 1] = d & 255;
         packed[out + 2] = d >> 8;
         out += 3;
         i += best;
      }
      else
      {
         packed[out] = 1;
         packed[out + 1] = src[i];
         out += 2;
         i++;
      }
   }
   return out;
}
int unpack(int n)
{
   int o = 0;
   int i = 0;
   while (i < n)
   {
      int c = packed[i];
      if (c >= 128)
      {
         int len = c - 124;
         int from0 = o - (packed[i + 1] | (packed[i + 2] << 8));
         for (int k = 0; k < len; k++)
            dst[o + k] = dst[from0 + k];
         o += len;
         i += 3;
      }
      else
      {
         dst[o] = packed[i + 1];
         o++;
         i += 2;
      }
   }
   return o;
}
void main()
{
   uint32_t seed = 7;
   for (int i = 0; i < 1024; i++)
   {
      seed = seed * 1103515245 + 12345;
      if (i > 64 && ((seed >> 20) & 15) != 0)
         src[i] = src[i - 61];
      else
         src[i] = (seed >> 16) & 63;
   }
   int n = pack(1024);
   emit(n);
   emit(unpack(n));
   int bad = 0;
   for (int i = 0; i < 1024; i++)
   {
      if (src[i] != dst[i])
         bad++;
   }
   emit(bad);
}
)EOF";

namespace k_matmul
{
// 2D int arrays, triple loop
int a[32][32];
int b[32][32];
int c[32][32];
void mul()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         int s = 0;
         for (int k = 0; k < 32; k++)
            s += a[i][k] * b[k][j];
         c[i][j] = s;
      }
   }
}
void main()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         a[i][j] = i * 3 - j;
         b[i][j] = (i + 1) * (j + 2) % 17;
      }
   }
   mul();
   int s = 0;
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
         s = s * 31 + c[i][j];
   }
   emit(s);
}
}
static const char script_matmul[] = R"EOF(
// 2D int arrays, triple loop
external void emit(int v);
int a[32][32];
int b[32][32];
int c[32][32];
void mul()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         int s = 0;
         for (int k = 0; k < 32; k++)
            s += a[i][k] * b[k][j];
         c[i][j] = s;
      }
   }
}
void main()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         a[i][j] = i * 3 - j;
         b[i][j] = (i + 1) * (j + 2) % 17;
      }
   }
   mul();
   int s = 0;
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
         s = s * 31 + c[i][j];
   }
   emit(s);
}
)EOF";

namespace k_matmulf
{
// 2D float arrays
float a[32][32];
float b[32][32];
float c[32][32];
void mul()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         float s = 0;
         for (int k = 0; k < 32; k++)
            s += a[i][k] * b[k][j];
         c[i][j] = s;
      }
   }
}
void main()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         a[i][j] = (float)(i - j);
         b[i][j] = (float)((i + j) % 7);
      }
   }
   mul();
   float s = 0;
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
         s += c[i][j] * (float)(j + 1);
   }
   emit((int)(s));
}
}
static const char script_matmulf[] = R"EOF(
// 2D float arrays
external void emit(int v);
float a[32][32];
float b[32][32];
float c[32][32];
void mul()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         float s = 0;
         for (int k = 0; k < 32; k++)
            s += a[i][k] * b[k][j];
         c[i][j] = s;
      }
   }
}
void main()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         a[i][j] = (float)(i - j);
         b[i][j] = (float)((i + j) % 7);
      }
   }
   mul();
   float s = 0;
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
         s += c[i][j] * (float)(j + 1);
   }
   emit((int)(s));
}
)EOF";

namespace k_nbody
{
// struct array, float, division, a host call (square root)
struct body
{
   float x;
   float y;
   float z;
   float vx;
   float vy;
   float vz;
   float m;
};
body b[5];
void set(int i, float x, float y, float z, float vx, float vy, float vz, float m)
{
   b[i].x = x;
   b[i].y = y;
   b[i].z = z;
   b[i].vx = vx;
   b[i].vy = vy;
   b[i].vz = vz;
   b[i].m = m;
}
void step(float dt)
{
   for (int i = 0; i < 5; i++)
   {
      for (int j = i + 1; j < 5; j++)
      {
         float dx = b[i].x - b[j].x;
         float dy = b[i].y - b[j].y;
         float dz = b[i].z - b[j].z;
         float d2 = dx * dx + dy * dy + dz * dz;
         float mag = dt / (d2 * root(d2));
         float mj = b[j].m * mag;
         float mi = b[i].m * mag;
         b[i].vx -= dx * mj;
         b[i].vy -= dy * mj;
         b[i].vz -= dz * mj;
         b[j].vx += dx * mi;
         b[j].vy += dy * mi;
         b[j].vz += dz * mi;
      }
   }
   for (int i = 0; i < 5; i++)
   {
      b[i].x += dt * b[i].vx;
      b[i].y += dt * b[i].vy;
      b[i].z += dt * b[i].vz;
   }
}
void main()
{
   set(0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 39.478418f);
   set(1, 4.841431f, -1.160320f, -0.103622f, 0.606326f, 2.811987f, -0.025218f, 0.037694f);
   set(2, 8.343367f, 4.124799f, -0.403523f, -1.010774f, 1.825662f, 0.008416f, 0.011286f);
   set(3, 12.894369f, -15.111151f, -0.223308f, 1.082791f, 0.868713f, -0.010833f, 0.001724f);
   set(4, 15.379697f, -25.919314f, 0.179259f, 0.979091f, 0.594699f, -0.034756f, 0.002034f);
   for (int k = 0; k < 100; k++)
      step(0.01f);
   for (int i = 0; i < 5; i++)
   {
      emit((int)(b[i].x * 100.0f));
      emit((int)(b[i].y * 100.0f));
   }
}
}
static const char script_nbody[] = R"EOF(
// struct array, float, division, a host call (square root)
external void emit(int v);
external float root(float x);
struct body
{
   float x;
   float y;
   float z;
   float vx;
   float vy;
   float vz;
   float m;
};
body b[5];
void set(int i, float x, float y, float z, float vx, float vy, float vz, float m)
{
   b[i].x = x;
   b[i].y = y;
   b[i].z = z;
   b[i].vx = vx;
   b[i].vy = vy;
   b[i].vz = vz;
   b[i].m = m;
}
void step(float dt)
{
   for (int i = 0; i < 5; i++)
   {
      for (int j = i + 1; j < 5; j++)
      {
         float dx = b[i].x - b[j].x;
         float dy = b[i].y - b[j].y;
         float dz = b[i].z - b[j].z;
         float d2 = dx * dx + dy * dy + dz * dz;
         float mag = dt / (d2 * root(d2));
         float mj = b[j].m * mag;
         float mi = b[i].m * mag;
         b[i].vx -= dx * mj;
         b[i].vy -= dy * mj;
         b[i].vz -= dz * mj;
         b[j].vx += dx * mi;
         b[j].vy += dy * mi;
         b[j].vz += dz * mi;
      }
   }
   for (int i = 0; i < 5; i++)
   {
      b[i].x += dt * b[i].vx;
      b[i].y += dt * b[i].vy;
      b[i].z += dt * b[i].vz;
   }
}
void main()
{
   set(0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.478418);
   set(1, 4.841431, -1.160320, -0.103622, 0.606326, 2.811987, -0.025218, 0.037694);
   set(2, 8.343367, 4.124799, -0.403523, -1.010774, 1.825662, 0.008416, 0.011286);
   set(3, 12.894369, -15.111151, -0.223308, 1.082791, 0.868713, -0.010833, 0.001724);
   set(4, 15.379697, -25.919314, 0.179259, 0.979091, 0.594699, -0.034756, 0.002034);
   for (int k = 0; k < 100; k++)
      step(0.01);
   for (int i = 0; i < 5; i++)
   {
      emit((int)(b[i].x * 100.0));
      emit((int)(b[i].y * 100.0));
   }
}
)EOF";

namespace k_nqueens
{
// recursion with bit masks
int solve(int all, int cols, int d1, int d2)
{
   if (cols == all)
      return 1;
   int n = 0;
   int freeBits = all & (~(cols | d1 | d2));
   while (freeBits != 0)
   {
      int bit = freeBits & (0 - freeBits);
      freeBits -= bit;
      n += solve(all, cols | bit, (d1 | bit) << 1, (d2 | bit) >> 1);
   }
   return n;
}
void main()
{
   emit(solve(255, 0, 0, 0));
   emit(solve(511, 0, 0, 0));
}
}
static const char script_nqueens[] = R"EOF(
// recursion with bit masks
external void emit(int v);
int solve(int all, int cols, int d1, int d2)
{
   if (cols == all)
      return 1;
   int n = 0;
   int freeBits = all & (~(cols | d1 | d2));
   while (freeBits != 0)
   {
      int bit = freeBits & (0 - freeBits);
      freeBits -= bit;
      n += solve(all, cols | bit, (d1 | bit) << 1, (d2 | bit) >> 1);
   }
   return n;
}
void main()
{
   emit(solve(255, 0, 0, 0));
   emit(solve(511, 0, 0, 0));
}
)EOF";

namespace k_quicksort
{
// recursion, swaps in an int array
int v[2048];
uint32_t seed = 1;
int rnd()
{
   seed = seed * 1103515245 + 12345;
   return (seed >> 16) & 32767;
}
void sort(int lo, int hi)
{
   int i = lo;
   int j = hi;
   int p = v[(lo + hi) >> 1];
   while (i <= j)
   {
      while (v[i] < p)
         i++;
      while (v[j] > p)
         j--;
      if (i <= j)
      {
         int t = v[i];
         v[i] = v[j];
         v[j] = t;
         i++;
         j--;
      }
   }
   if (lo < j)
      sort(lo, j);
   if (i < hi)
      sort(i, hi);
}
void main()
{
   for (int i = 0; i < 2048; i++)
      v[i] = rnd();
   sort(0, 2047);
   int s = 0;
   int bad = 0;
   for (int i = 0; i < 2048; i++)
   {
      s = s * 33 + v[i];
      if (i > 0 && v[i - 1] > v[i])
         bad++;
   }
   emit(s);
   emit(bad);
}
}
static const char script_quicksort[] = R"EOF(
// recursion, swaps in an int array
external void emit(int v);
int v[2048];
uint32_t seed = 1;
int rnd()
{
   seed = seed * 1103515245 + 12345;
   return (seed >> 16) & 32767;
}
void sort(int lo, int hi)
{
   int i = lo;
   int j = hi;
   int p = v[(lo + hi) >> 1];
   while (i <= j)
   {
      while (v[i] < p)
         i++;
      while (v[j] > p)
         j--;
      if (i <= j)
      {
         int t = v[i];
         v[i] = v[j];
         v[j] = t;
         i++;
         j--;
      }
   }
   if (lo < j)
      sort(lo, j);
   if (i < hi)
      sort(i, hi);
}
void main()
{
   for (int i = 0; i < 2048; i++)
      v[i] = rnd();
   sort(0, 2047);
   int s = 0;
   int bad = 0;
   for (int i = 0; i < 2048; i++)
   {
      s = s * 33 + v[i];
      if (i > 0 && v[i - 1] > v[i])
         bad++;
   }
   emit(s);
   emit(bad);
}
)EOF";

namespace k_rays
{
// spheres and shadows: struct methods, struct pointers, float branches
struct sphere
{
   float x;
   float y;
   float z;
   float r;
   int color;
   float hit(float ox, float oy, float oz, float dx, float dy, float dz)
   {
      float lx = x - ox;
      float ly = y - oy;
      float lz = z - oz;
      float b = lx * dx + ly * dy + lz * dz;
      float c = lx * lx + ly * ly + lz * lz - r * r;
      float d = b * b - c;
      if (d < 0.0f)
         return -1.0f;
      return b - root(d);
   }
};
sphere s[4];
void put(sphere *p, float x, float y, float z, float r, int color)
{
   p->x = x;
   p->y = y;
   p->z = z;
   p->r = r;
   p->color = color;
}
int trace(float dx, float dy, float dz)
{
   float best = 1000.0f;
   int who = -1;
   for (int i = 0; i < 4; i++)
   {
      float t = s[i].hit(0.0f, 0.0f, 0.0f, dx, dy, dz);
      if (t > 0.01f && t < best)
      {
         best = t;
         who = i;
      }
   }
   if (who < 0)
      return 16;
   float px = dx * best;
   float py = dy * best;
   float pz = dz * best;
   float nx = (px - s[who].x) / s[who].r;
   float ny = (py - s[who].y) / s[who].r;
   float nz = (pz - s[who].z) / s[who].r;
   float l = nx * 0.577f + ny * 0.577f - nz * 0.577f;
   if (l < 0.1f)
      l = 0.1f;
   for (int i = 0; i < 4; i++)
   {
      if (i != who && s[i].hit(px, py, pz, 0.577f, 0.577f, -0.577f) > 0.01f)
         l = l * 0.5f;
   }
   return (int)(l * (float)(s[who].color));
}
void main()
{
   put(&s[0], 0.0f, 0.0f, 5.0f, 1.0f, 200);
   put(&s[1], 1.5f, 0.5f, 4.0f, 0.5f, 120);
   put(&s[2], -1.5f, -0.5f, 6.0f, 1.2f, 250);
   put(&s[3], 0.0f, -101.0f, 5.0f, 100.0f, 90);
   int sum = 0;
   for (int y = 0; y < 24; y++)
   {
      for (int x = 0; x < 32; x++)
      {
         float dx = (float)(x - 16) * 0.05f;
         float dy = (float)(12 - y) * 0.05f;
         float n = 1.0f / root(dx * dx + dy * dy + 1.0f);
         sum += trace(dx * n, dy * n, n);
      }
   }
   // float rounding may change a pixel by one level: the mean, not a hash
   emit(sum / 768);
}
}
static const char script_rays[] = R"EOF(
// spheres and shadows: struct methods, struct pointers, float branches
external void emit(int v);
external float root(float x);
struct sphere
{
   float x;
   float y;
   float z;
   float r;
   int color;
   float hit(float ox, float oy, float oz, float dx, float dy, float dz)
   {
      float lx = x - ox;
      float ly = y - oy;
      float lz = z - oz;
      float b = lx * dx + ly * dy + lz * dz;
      float c = lx * lx + ly * ly + lz * lz - r * r;
      float d = b * b - c;
      if (d < 0.0)
         return -1.0;
      return b - root(d);
   }
};
sphere s[4];
void put(sphere *p, float x, float y, float z, float r, int color)
{
   p->x = x;
   p->y = y;
   p->z = z;
   p->r = r;
   p->color = color;
}
int trace(float dx, float dy, float dz)
{
   float best = 1000.0;
   int who = -1;
   for (int i = 0; i < 4; i++)
   {
      float t = s[i].hit(0.0, 0.0, 0.0, dx, dy, dz);
      if (t > 0.01 && t < best)
      {
         best = t;
         who = i;
      }
   }
   if (who < 0)
      return 16;
   float px = dx * best;
   float py = dy * best;
   float pz = dz * best;
   float nx = (px - s[who].x) / s[who].r;
   float ny = (py - s[who].y) / s[who].r;
   float nz = (pz - s[who].z) / s[who].r;
   float l = nx * 0.577 + ny * 0.577 - nz * 0.577;
   if (l < 0.1)
      l = 0.1;
   for (int i = 0; i < 4; i++)
   {
      if (i != who && s[i].hit(px, py, pz, 0.577, 0.577, -0.577) > 0.01)
         l = l * 0.5;
   }
   return (int)(l * (float)(s[who].color));
}
void main()
{
   put(&s[0], 0.0, 0.0, 5.0, 1.0, 200);
   put(&s[1], 1.5, 0.5, 4.0, 0.5, 120);
   put(&s[2], -1.5, -0.5, 6.0, 1.2, 250);
   put(&s[3], 0.0, -101.0, 5.0, 100.0, 90);
   int sum = 0;
   for (int y = 0; y < 24; y++)
   {
      for (int x = 0; x < 32; x++)
      {
         float dx = (float)(x - 16) * 0.05;
         float dy = (float)(12 - y) * 0.05;
         float n = 1.0 / root(dx * dx + dy * dy + 1.0);
         sum += trace(dx * n, dy * n, n);
      }
   }
   // float rounding may change a pixel by one level: the mean, not a hash
   emit(sum / 768);
}
)EOF";

namespace k_sha256
{
// rotates, additions, many live variables
uint32_t K[64] = {
   0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
   0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
   0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
   0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
   0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
   0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
   0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
   0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
uint32_t W[64];
uint32_t H[8];
void block()
{
   for (int i = 16; i < 64; i++)
   {
      uint32_t x = W[i - 15];
      uint32_t r1 = (x >> 7) | (x << 25);
      uint32_t r2 = (x >> 18) | (x << 14);
      uint32_t r3 = x >> 3;
      uint32_t t = (r1 | r2) - (r1 & r2);
      uint32_t s0 = (t | r3) - (t & r3);
      uint32_t y = W[i - 2];
      r1 = (y >> 17) | (y << 15);
      r2 = (y >> 19) | (y << 13);
      r3 = y >> 10;
      t = (r1 | r2) - (r1 & r2);
      uint32_t s1 = (t | r3) - (t & r3);
      W[i] = W[i - 16] + s0 + W[i - 7] + s1;
   }
   uint32_t a = H[0];
   uint32_t b = H[1];
   uint32_t c = H[2];
   uint32_t d = H[3];
   uint32_t e = H[4];
   uint32_t f = H[5];
   uint32_t g = H[6];
   uint32_t h = H[7];
   for (int i = 0; i < 64; i++)
   {
      uint32_t r1 = (e >> 6) | (e << 26);
      uint32_t r2 = (e >> 11) | (e << 21);
      uint32_t r3 = (e >> 25) | (e << 7);
      uint32_t t = (r1 | r2) - (r1 & r2);
      uint32_t S1 = (t | r3) - (t & r3);
      uint32_t ch = (e & f) | ((~e) & g);
      uint32_t t1 = h + S1 + ch + K[i] + W[i];
      r1 = (a >> 2) | (a << 30);
      r2 = (a >> 13) | (a << 19);
      r3 = (a >> 22) | (a << 10);
      t = (r1 | r2) - (r1 & r2);
      uint32_t S0 = (t | r3) - (t & r3);
      uint32_t maj = (a & b) | (a & c) | (b & c);
      uint32_t t2 = S0 + maj;
      h = g;
      g = f;
      f = e;
      e = d + t1;
      d = c;
      c = b;
      b = a;
      a = t1 + t2;
   }
   H[0] += a;
   H[1] += b;
   H[2] += c;
   H[3] += d;
   H[4] += e;
   H[5] += f;
   H[6] += g;
   H[7] += h;
}
void main()
{
   H[0] = 0x6a09e667;
   H[1] = 0xbb67ae85;
   H[2] = 0x3c6ef372;
   H[3] = 0xa54ff53a;
   H[4] = 0x510e527f;
   H[5] = 0x9b05688c;
   H[6] = 0x1f83d9ab;
   H[7] = 0x5be0cd19;
   // "abc": the published digest is ba7816bf 8f01cfea ...
   for (int i = 0; i < 64; i++)
      W[i] = 0;
   W[0] = 0x61626380;
   W[15] = 24;
   block();
   for (int i = 0; i < 8; i++)
      emit(H[i]);
   for (int k = 0; k < 16; k++)
   {
      for (int i = 0; i < 16; i++)
         W[i] = H[i & 7] + k * i;
      block();
   }
   for (int i = 0; i < 8; i++)
      emit(H[i]);
}
}
static const char script_sha256[] = R"EOF(
// rotates, additions, many live variables
external void emit(int v);
uint32_t K[64] = {
   0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
   0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
   0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
   0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
   0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
   0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
   0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
   0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
uint32_t W[64];
uint32_t H[8];
void block()
{
   for (int i = 16; i < 64; i++)
   {
      uint32_t x = W[i - 15];
      uint32_t r1 = (x >> 7) | (x << 25);
      uint32_t r2 = (x >> 18) | (x << 14);
      uint32_t r3 = x >> 3;
      uint32_t t = (r1 | r2) - (r1 & r2);
      uint32_t s0 = (t | r3) - (t & r3);
      uint32_t y = W[i - 2];
      r1 = (y >> 17) | (y << 15);
      r2 = (y >> 19) | (y << 13);
      r3 = y >> 10;
      t = (r1 | r2) - (r1 & r2);
      uint32_t s1 = (t | r3) - (t & r3);
      W[i] = W[i - 16] + s0 + W[i - 7] + s1;
   }
   uint32_t a = H[0];
   uint32_t b = H[1];
   uint32_t c = H[2];
   uint32_t d = H[3];
   uint32_t e = H[4];
   uint32_t f = H[5];
   uint32_t g = H[6];
   uint32_t h = H[7];
   for (int i = 0; i < 64; i++)
   {
      uint32_t r1 = (e >> 6) | (e << 26);
      uint32_t r2 = (e >> 11) | (e << 21);
      uint32_t r3 = (e >> 25) | (e << 7);
      uint32_t t = (r1 | r2) - (r1 & r2);
      uint32_t S1 = (t | r3) - (t & r3);
      uint32_t ch = (e & f) | ((~e) & g);
      uint32_t t1 = h + S1 + ch + K[i] + W[i];
      r1 = (a >> 2) | (a << 30);
      r2 = (a >> 13) | (a << 19);
      r3 = (a >> 22) | (a << 10);
      t = (r1 | r2) - (r1 & r2);
      uint32_t S0 = (t | r3) - (t & r3);
      uint32_t maj = (a & b) | (a & c) | (b & c);
      uint32_t t2 = S0 + maj;
      h = g;
      g = f;
      f = e;
      e = d + t1;
      d = c;
      c = b;
      b = a;
      a = t1 + t2;
   }
   H[0] += a;
   H[1] += b;
   H[2] += c;
   H[3] += d;
   H[4] += e;
   H[5] += f;
   H[6] += g;
   H[7] += h;
}
void main()
{
   H[0] = 0x6a09e667;
   H[1] = 0xbb67ae85;
   H[2] = 0x3c6ef372;
   H[3] = 0xa54ff53a;
   H[4] = 0x510e527f;
   H[5] = 0x9b05688c;
   H[6] = 0x1f83d9ab;
   H[7] = 0x5be0cd19;
   // "abc": the published digest is ba7816bf 8f01cfea ...
   for (int i = 0; i < 64; i++)
      W[i] = 0;
   W[0] = 0x61626380;
   W[15] = 24;
   block();
   for (int i = 0; i < 8; i++)
      emit(H[i]);
   for (int k = 0; k < 16; k++)
   {
      for (int i = 0; i < 16; i++)
         W[i] = H[i & 7] + k * i;
      block();
   }
   for (int i = 0; i < 8; i++)
      emit(H[i]);
}
)EOF";

namespace k_sieve
{
// byte array, strided stores, nested while
uint8_t composite[8192];
int sieve()
{
   int count = 0;
   for (int i = 0; i < 8192; i++)
      composite[i] = 0;
   for (int i = 2; i < 8192; i++)
   {
      if (composite[i] == 0)
      {
         count++;
         for (int j = i + i; j < 8192; j += i)
            composite[j] = 1;
      }
   }
   return count;
}
void main()
{
   for (int k = 0; k < 4; k++)
      emit(sieve());
}
}
static const char script_sieve[] = R"EOF(
// byte array, strided stores, nested while
external void emit(int v);
uint8_t composite[8192];
int sieve()
{
   int count = 0;
   for (int i = 0; i < 8192; i++)
      composite[i] = 0;
   for (int i = 2; i < 8192; i++)
   {
      if (composite[i] == 0)
      {
         count++;
         for (int j = i + i; j < 8192; j += i)
            composite[j] = 1;
      }
   }
   return count;
}
void main()
{
   for (int k = 0; k < 4; k++)
      emit(sieve());
}
)EOF";

namespace k_spectral
{
// float division and int to float conversion in the inner loop
float u[24];
float w[24];
float t[24];
float A(int i, int j)
{
   return 1.0f / (float)((((i + j) * (i + j + 1)) >> 1) + i + 1);
}
void mulAv()
{
   for (int i = 0; i < 24; i++)
   {
      float s = 0;
      for (int j = 0; j < 24; j++)
         s += A(i, j) * u[j];
      t[i] = s;
   }
   for (int i = 0; i < 24; i++)
   {
      float s = 0;
      for (int j = 0; j < 24; j++)
         s += A(j, i) * t[j];
      w[i] = s;
   }
}
void main()
{
   for (int i = 0; i < 24; i++)
      u[i] = 1.0f;
   for (int k = 0; k < 6; k++)
   {
      mulAv();
      for (int i = 0; i < 24; i++)
         u[i] = w[i];
   }
   float vbv = 0;
   float vv = 0;
   mulAv();
   for (int i = 0; i < 24; i++)
   {
      vbv += u[i] * w[i];
      vv += u[i] * u[i];
   }
   emit((int)(root(vbv / vv) * 1000.0f));
}
}
static const char script_spectral[] = R"EOF(
// float division and int to float conversion in the inner loop
external void emit(int v);
external float root(float x);
float u[24];
float w[24];
float t[24];
float A(int i, int j)
{
   return 1.0 / (float)((((i + j) * (i + j + 1)) >> 1) + i + 1);
}
void mulAv()
{
   for (int i = 0; i < 24; i++)
   {
      float s = 0;
      for (int j = 0; j < 24; j++)
         s += A(i, j) * u[j];
      t[i] = s;
   }
   for (int i = 0; i < 24; i++)
   {
      float s = 0;
      for (int j = 0; j < 24; j++)
         s += A(j, i) * t[j];
      w[i] = s;
   }
}
void main()
{
   for (int i = 0; i < 24; i++)
      u[i] = 1.0;
   for (int k = 0; k < 6; k++)
   {
      mulAv();
      for (int i = 0; i < 24; i++)
         u[i] = w[i];
   }
   float vbv = 0;
   float vv = 0;
   mulAv();
   for (int i = 0; i < 24; i++)
   {
      vbv += u[i] * w[i];
      vv += u[i] * u[i];
   }
   emit((int)(root(vbv / vv) * 1000.0));
}
)EOF";

namespace k_synth
{
// four FM voices into 16-bit samples: phases, tables, saturation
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
}
static const char script_synth[] = R"EOF(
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
)EOF";

namespace k_text
{
// char arrays: word count, reversal, number printing and parsing
char *story = "the quick brown fox jumps over the lazy dog and the dog sleeps while 12 foxes and 345 birds sing";
char buf[256];
int counts[26];
int length(char *s)
{
   int n = 0;
   while (s[n] != 0)
      n++;
   return n;
}
int number(char *s, int at)
{
   int v = 0;
   while (s[at] >= '0' && s[at] <= '9')
   {
      v = v * 10 + (s[at] - '0');
      at++;
   }
   return v;
}
int print10(int v, int at)
{
   int start = at;
   do
   {
      buf[at] = '0' + v % 10;
      v = v / 10;
      at++;
   } while (v > 0);
   int i = start;
   int j = at - 1;
   while (i < j)
   {
      char t = buf[i];
      buf[i] = buf[j];
      buf[j] = t;
      i++;
      j--;
   }
   return at;
}
void main()
{
   int h = 0;
   for (int k = 0; k < 40; k++)
   {
      int n = length(story);
      int words = 0;
      int total = 0;
      bool in = false;
      for (int i = 0; i < n; i++)
      {
         char c = story[i];
         if (c == ' ')
            in = false;
         else if (!in)
         {
            in = true;
            words++;
            if (c >= '0' && c <= '9')
               total += number(story, i);
         }
         if (c >= 'a' && c <= 'z')
            counts[c - 'a']++;
      }
      int p = print10(total * 1000 + k, 0);
      p = print10(words, p);
      buf[p] = 0;
      h = h * 31 + number(buf, 0) + length(buf);
   }
   emit(h);
   for (int i = 0; i < 26; i += 5)
      emit(counts[i]);
}
}
static const char script_text[] = R"EOF(
// char arrays: word count, reversal, number printing and parsing
external void emit(int v);
char *story = "the quick brown fox jumps over the lazy dog and the dog sleeps while 12 foxes and 345 birds sing";
char buf[256];
int counts[26];
int length(char *s)
{
   int n = 0;
   while (s[n] != 0)
      n++;
   return n;
}
int number(char *s, int at)
{
   int v = 0;
   while (s[at] >= '0' && s[at] <= '9')
   {
      v = v * 10 + (s[at] - '0');
      at++;
   }
   return v;
}
int print10(int v, int at)
{
   int start = at;
   do
   {
      buf[at] = '0' + v % 10;
      v = v / 10;
      at++;
   } while (v > 0);
   int i = start;
   int j = at - 1;
   while (i < j)
   {
      char t = buf[i];
      buf[i] = buf[j];
      buf[j] = t;
      i++;
      j--;
   }
   return at;
}
void main()
{
   int h = 0;
   for (int k = 0; k < 40; k++)
   {
      int n = length(story);
      int words = 0;
      int total = 0;
      bool in = false;
      for (int i = 0; i < n; i++)
      {
         char c = story[i];
         if (c == ' ')
            in = false;
         else if (!in)
         {
            in = true;
            words++;
            if (c >= '0' && c <= '9')
               total += number(story, i);
         }
         if (c >= 'a' && c <= 'z')
            counts[c - 'a']++;
      }
      int p = print10(total * 1000 + k, 0);
      p = print10(words, p);
      buf[p] = 0;
      h = h * 31 + number(buf, 0) + length(buf);
   }
   emit(h);
   for (int i = 0; i < 26; i += 5)
      emit(counts[i]);
}
)EOF";

namespace k_vm
{
// a bytecode interpreter: switch dispatch, a stack in an array
enum Op { PUSH, LOAD, STORE, ADD, SUB, MUL, LESS, JZ, JMP, PRINT, HALT, MOD };
int code[] = {
   PUSH, 0, STORE, 0,               // s = 0
   PUSH, 0, STORE, 1,               // i = 0
   LOAD, 1, PUSH, 2000, LESS, JZ, 38,   // while (i < 2000)
   LOAD, 0, LOAD, 1, LOAD, 1, MUL, PUSH, 97, MOD, ADD, STORE, 0,  // s += i*i % 97
   LOAD, 1, PUSH, 1, ADD, STORE, 1, // i += 1
   JMP, 8, HALT,
   LOAD, 0, PRINT, HALT};
int stack[32];
int vars[8];
void run()
{
   int pc = 0;
   int sp = 0;
   while (true)
   {
      int op = code[pc];
      pc++;
      switch (op)
      {
      case PUSH:
         stack[sp] = code[pc];
         sp++;
         pc++;
         break;
      case LOAD:
         stack[sp] = vars[code[pc]];
         sp++;
         pc++;
         break;
      case STORE:
         sp--;
         vars[code[pc]] = stack[sp];
         pc++;
         break;
      case ADD:
         sp--;
         stack[sp - 1] += stack[sp];
         break;
      case SUB:
         sp--;
         stack[sp - 1] -= stack[sp];
         break;
      case MUL:
         sp--;
         stack[sp - 1] *= stack[sp];
         break;
      case MOD:
         sp--;
         stack[sp - 1] %= stack[sp];
         break;
      case LESS:
         sp--;
         stack[sp - 1] = stack[sp - 1] < stack[sp];
         break;
      case JZ:
         sp--;
         if (stack[sp] == 0)
            pc = code[pc];
         else
            pc++;
         break;
      case JMP:
         pc = code[pc];
         break;
      case PRINT:
         sp--;
         emit(stack[sp]);
         break;
      default:
         return;
      }
   }
}
void main()
{
   run();
}
}
static const char script_vm[] = R"EOF(
// a bytecode interpreter: switch dispatch, a stack in an array
external void emit(int v);
enum Op { PUSH, LOAD, STORE, ADD, SUB, MUL, LESS, JZ, JMP, PRINT, HALT, MOD };
int code[] = {
   PUSH, 0, STORE, 0,               // s = 0
   PUSH, 0, STORE, 1,               // i = 0
   LOAD, 1, PUSH, 2000, LESS, JZ, 38,   // while (i < 2000)
   LOAD, 0, LOAD, 1, LOAD, 1, MUL, PUSH, 97, MOD, ADD, STORE, 0,  // s += i*i % 97
   LOAD, 1, PUSH, 1, ADD, STORE, 1, // i += 1
   JMP, 8, HALT,
   LOAD, 0, PRINT, HALT};
int stack[32];
int vars[8];
void run()
{
   int pc = 0;
   int sp = 0;
   while (true)
   {
      int op = code[pc];
      pc++;
      switch (op)
      {
      case PUSH:
         stack[sp] = code[pc];
         sp++;
         pc++;
         break;
      case LOAD:
         stack[sp] = vars[code[pc]];
         sp++;
         pc++;
         break;
      case STORE:
         sp--;
         vars[code[pc]] = stack[sp];
         pc++;
         break;
      case ADD:
         sp--;
         stack[sp - 1] += stack[sp];
         break;
      case SUB:
         sp--;
         stack[sp - 1] -= stack[sp];
         break;
      case MUL:
         sp--;
         stack[sp - 1] *= stack[sp];
         break;
      case MOD:
         sp--;
         stack[sp - 1] %= stack[sp];
         break;
      case LESS:
         sp--;
         stack[sp - 1] = stack[sp - 1] < stack[sp];
         break;
      case JZ:
         sp--;
         if (stack[sp] == 0)
            pc = code[pc];
         else
            pc++;
         break;
      case JMP:
         pc = code[pc];
         break;
      case PRINT:
         sp--;
         emit(stack[sp]);
         break;
      default:
         return;
      }
   }
}
void main()
{
   run();
}
)EOF";

#define KERNELS(X) \
    X(blend565, 0) \
    X(crc32, 0) \
    X(dense8, 0) \
    X(fft16, 0) \
    X(fib, 0) \
    X(fir, 0) \
    X(hash, 0) \
    X(idct, 0) \
    X(lz77, 0) \
    X(matmul, 0) \
    X(matmulf, 0) \
    X(nbody, 0) \
    X(nqueens, 0) \
    X(quicksort, 0) \
    X(rays, 0) \
    X(sha256, 0) \
    X(sieve, 0) \
    X(spectral, 0) \
    X(synth, 0) \
    X(text, 0) \
    X(vm, 0) \

