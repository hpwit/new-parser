// Shaders (src/shader.cpp): every operation, one value per row so that each
// can be told from the others. The pictures are 150 wide, more than the 128
// pixels of one pass and not a multiple of 8, and start at the fourth cell
// of an array: the cells around them must stay as they were.
// No .c next to this file: run.py writes it with shader_c.py.
external void emit(int v);
#define W 150
#define H 6

uint16_t picture[W * H + 8];
s_int squares[256];
s_int ramp[64];
int widths[8] = {1, 7, 8, 9, 127, 128, 129, 136};
int k;

// + and - stop at 32767 and -32768, * keeps the low 16 bits, a * b >> n the
// whole product before the shift
shader uint16_t arith(vint16 x, int y)
{
   int big = 32000 + y * 100;
   vint16 a = x * 9 + big;
   if (y == 0)
   {
      return a;
   }
   vint16 b = (0 - big) - (x * 9) - 500;
   if (y == 1)
   {
      return b;
   }
   vint16 c = x * 437;
   if (y == 2)
   {
      return c;
   }
   vint16 d = (x * 437) >> 3;
   if (y == 3)
   {
      return d + (x & 7);
   }
   vint16 e = (x - 75) * (x - 75) >> 2;
   if (y == 4)
   {
      return e - (x * 3);
   }
   return (x << 9) + (x >> 2) - (y << 3) + (-x) + (c >> 15);
}

// bits, comparisons (masks), and every way sel() is written
shader uint16_t bits(vint16 x, int y)
{
   vint16 a = (x & 85) | (y << 8);
   if (y == 0)
   {
      return a;
   }
   if (y == 1)
   {
      return (~x) & 4095;
   }
   vint16 lt = x < 40;
   vint16 gt = x > 100;
   vint16 eq = (x & 15) == 3;
   if (y == 2)
   {
      return (lt & 1) | (gt & 2) | (eq & 4);
   }
   vint16 le = x <= 40;
   vint16 ge = x >= 100;
   vint16 ne = (x & 15) != 3;
   if (y == 3)
   {
      return (le & 1) | (ge & 2) | (ne & 4);
   }
   if (y == 4)
   {
      return sel(lt, 111, 222) + sel(ge, x, 7) + sel(eq, 0, x) + sel(ne, x, 0);
   }
   return sel(x < y * 20, sel(eq, x * 2, x * 3), 1000 - x) + sel(y == 5, 7, 3) + sel(y & 4, x, 0) + vsin(y * 300);
}

shader uint16_t functions(vint16 x, int y)
{
   vint16 a = vmin(x * 3, 200) + vmax(x - 50, y);
   if (y == 0)
   {
      return a;
   }
   if (y == 1)
   {
      return clamp(x * 5 - 300, -100, 250);
   }
   if (y == 2)
   {
      return vabs(x - 75) + vabs(75 - x) * 3;
   }
   if (y == 3)
   {
      return vsin(x * 14) + 127;
   }
   if (y == 4)
   {
      return lerp(x, 1000 - x, x + 20) + lerp(100, 900, x) + lerp(y, x, 128);
   }
   return lut(squares, x & 255) + lut(ramp, (x >> 2) & 63);
}

shader uint16_t colours(vint16 x, int y)
{
   vrgb a = rgb(x, 255 - x, y * 40);
   if (y == 0)
   {
      return rgb565(a);
   }
   vrgb b = rgb(0x40C0F0);
   if (y == 1)
   {
      return rgb565(lerp(a, b, x));
   }
   vrgb c = sel((x & 16) == 0, rgb(k), rgb(0x102030));
   if (y == 2)
   {
      return rgb565(c);
   }
   if (y == 3)
   {
      return rgb565(a * (x + 64) >> 8);
   }
   if (y == 4)
   {
      return rgb565(a + (x - 40));
   }
   return rgb565(sel(x > 75, a, c) - rgb(20, 20, 20));
}

// a row that is one plain int, x as it is, a pixel with its bytes swapped
shader uint16_t plain(vint16 x, int y)
{
   if (y == 1)
   {
      return x;
   }
   if (y == 2)
   {
      return rgb565swap(rgb(x * 2 - 20, 300 - (x * 3), (x * x) >> 6));
   }
   return y * 1000 + 5;
}

void show(int cells)
{
   for (int i = 0; i < cells; i++)
   {
      emit(picture[i]);
   }
}

void fill()
{
   for (int i = 0; i < W * H + 8; i++)
   {
      picture[i] = 43690;
   }
}

void main()
{
   for (int i = 0; i < 256; i++)
   {
      squares[i] = (i * i) & 32767;
   }
   for (int i = 0; i < 64; i++)
   {
      ramp[i] = (i * 300) - 9000;
   }
   k = 16744512;
   fill();
   shade(&picture[3], W, H, arith);
   show(W * H + 8);
   fill();
   shade(&picture[3], W, H, bits);
   show(W * H + 8);
   fill();
   shade(&picture[3], W, H, functions);
   show(W * H + 8);
   fill();
   shade(&picture[3], W, H, colours);
   show(W * H + 8);
   fill();
   shade(picture, W, 4, plain);
   show((W * 4) + 4);
   // some rows only, and widths around the 8 pixels of a pass and the 128 of a line
   for (int n = 0; n < 8; n++)
   {
      fill();
      shadeRows(&picture[1], widths[n], 2, 5, bits);
      show((widths[n] * 3) + 4);
   }
}
