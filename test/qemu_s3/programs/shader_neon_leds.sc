// ShaderNeon for a matrix of 128 x 96 CRGB LEDs: three frames, every LED
// read back as red, green, blue (run.py: shader_c.py writes the C)
external void emit(int v);
#define W 256                // the picture the pattern is worked out on
#define H 192                // (the LEDs: 128 x 96, every other of its pixels)

s_int glow[256];            // the light of a line at a distance: a bright core, then a halo
int t;                      // the time, 0 to 1023

void setup()
{
   for (int i = 0; i < 256; i++)
   {
      glow[i] = 255 * 300 / (300 + i * i);
   }
}

shader CRGB neon(vint16 x, int y)
{
   // ---- once per row: the same above and below the middle row
   // the picture of ShaderNeon, half size: worked out on a 256 x 192 one,
   // two of its pixels for one LED, centred on the matrix
   int ay = y * 2 - (H / 2);
   if (ay < 0)
   {
      ay = 0 - ay;
   }
   int v = ((ay + 32) & 63) - 32;              // in a cell of 64 x 64, one centred on the picture
   int w = ((ay + 16) & 31) - 16;              // in a quarter of the cell
   int aw = w;
   if (aw < 0)
   {
      aw = 0 - aw;
   }
   int band = ((ay + 16) >> 5) * 64;                  // which quarter cell, for the colours
   int bigBand = ((ay + 32) >> 6) * 128;              // which cell
   int ay2 = (ay * ay) >> 4;
   int edgeY = 16 - aw;                        // to the edge of the quarter cell

   // ---- 8 pixels at a time
   vint16 ax = vabs(x * 2 - (W / 2));          // mirrored left and right
   vint16 u = ((ax + 32) & 63) - 32;
   vint16 s = ((ax + 16) & 31) - 16;
   vint16 spot = ((ax + 16) >> 5) * 64 + band;        // which quarter cell, counted from the centre
   vint16 cell = ((ax + 32) >> 6) * 128 + bigBand;    // which cell

   // the large ring of each cell, its radius breathing between 18 and 26
   // (larger, its glow would be cut by the edge of the cell)
   vint16 r1 = 22 + (vsin(cell * 3 - t * 6) >> 5);
   vint16 e1 = vabs(u * u + v * v - r1 * r1) >> 3;
   vint16 g1 = lut(glow, clamp(e1, 0, 255));

   // a ring in each quarter cell, 5 to 13
   vint16 r2 = 9 + (vsin(spot * 5 + t * 10) >> 5);
   vint16 e2 = vabs(s * s + w * w - r2 * r2) >> 1;
   vint16 g2 = lut(glow, clamp(e2, 0, 255));

   // a diamond in each quarter cell
   vint16 r3 = 7 + (vsin(spot * 7 - t * 4) >> 5);
   vint16 e3 = vabs(vabs(s) + aw - r3) * 6;
   vint16 g3 = vmax(255 - e3 * 4, 0);
   g3 = g3 * g3 >> 8;

   // faint lines between the cells, as on a grid
   vint16 edge = vmin(16 - vabs(s), edgeY);
   vint16 g4 = vmax(40 - edge * 12, 0);

   // the colours: from blue to gold and back, running outward
   vint16 far = (ax * ax >> 4) + ay2;          // distance² / 16 from the centre
   vint16 k = 128 + vsin((far >> 3) - t * 4);
   vint16 k2 = 128 + vsin((far >> 2) + t * 6);
   vrgb c1 = lerp(rgb(0x3070FF), rgb(0xFFB030), k);
   vrgb c2 = lerp(rgb(0x40B8FF), rgb(0xD040FF), k2 >> 1);

   // brighter toward the edges of the picture
   vint16 lift = clamp(110 + (far >> 4), 110, 330);   // dark in the middle

   vrgb light = c1 * g1 >> 8;
   light = light + (c2 * g2 >> 8);
   light = light + (rgb(0xFFF0C0) * g3 >> 9);
   light = light + (rgb(0x3060FF) * g4 >> 8);
   light = light + rgb(0x060E20);             // the dark blue behind
   light = light * lift >> 8;
   vint16 core = (g1 * g1 >> 11) + (g2 * g2 >> 11);   // the white heart of the lines
   return rgb888(light + core);
}

CRGB leds[12288];

void main()
{
   setup();
   for (int f = 0; f < 3; f++)
   {
      t = (f * 37) & 1023;
      shade(leds, 128, 96, neon);
      int h = 0;
      for (int i = 0; i < 12288; i++)
      {
         h = h * 31 + leds[i].red;
         h = h * 31 + leds[i].green;
         h = h * 31 + leds[i].blue;
      }
      emit(h);
      emit(leds[48 * 128 + 64].red);
      emit(leds[10 * 128 + 5].green);
      emit(leds[90 * 128 + 120].blue);
   }
}
