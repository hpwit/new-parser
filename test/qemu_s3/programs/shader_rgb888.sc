// Shaders (src/shader.cpp) that give 3 bytes a pixel: `shader CRGB`,
// rgb888() and bgr888(), into a uint8_t picture and into a CRGB one (as an
// LED strip's leds), read byte by byte and as red, green, blue. Values
// below 0 and above 255 in every channel, a row that leaves early, pictures
// 150 wide (more than the 128 pixels of one pass, not a multiple of 8)
// starting 5 bytes into an array: the bytes around them must stay as they
// were. Then widths around 8 and 128.
// No .c next to this file: run.py writes it with shader_c.py.
external void emit(int v);
#define W 150
#define H 5

uint8_t picture[W * H * 3 + 16];
CRGB leds[W * H + 4];
int widths[8] = {1, 7, 8, 9, 127, 128, 129, 136};

// each channel goes past both ends; the blue one depends on the row only
shader CRGB ramps(vint16 x, int y)
{
   int b = y * 70 - 20;
   return rgb888(rgb(x * 2 - 20, 300 - x * 3, b));
}

// the other order, a colour kept in a vrgb, and a row that leaves early
shader CRGB mixed(vint16 x, int y)
{
   if (y == 3)
   {
      return bgr888(rgb(0x123456));
   }
   vrgb c = rgb(x, (x * x) >> 6, 255 - x);
   vint16 m = x > 75;
   return bgr888(sel(m, c, rgb(40, 80, 120)));
}

void show(int bytes)
{
   for (int i = 0; i < bytes; i++)
   {
      emit(picture[i]);
   }
}

void fill()
{
   for (int i = 0; i < W * H * 3 + 16; i++)
   {
      picture[i] = 170;
   }
}

void showLeds(int pixels)
{
   for (int i = 0; i < pixels; i++)
   {
      emit(leds[i].red);
      emit(leds[i].green);
      emit(leds[i].blue);
   }
}

void fillLeds()
{
   for (int i = 0; i < W * H + 4; i++)
   {
      leds[i].red = 7;
      leds[i].green = 8;
      leds[i].blue = 9;
   }
}

void main()
{
   fill();
   shade(&picture[5], W, H, ramps);
   show(W * H * 3 + 16);
   fill();
   shade(&picture[5], W, H, mixed);
   show(W * H * 3 + 16);
   // some rows only, and widths around the 8 pixels of a pass and the 128 of a line
   for (int n = 0; n < 8; n++)
   {
      fill();
      shadeRows(&picture[1], widths[n], 1, 4, mixed);
      show(widths[n] * 9 + 4);
   }
   // from each of 4 bytes: one starts on a multiple of 4, where 8 pixels
   // at a time are stored as words (150 = 18 x 8 + 6 one byte at a time)
   for (int at = 0; at < 4; at++)
   {
      fill();
      shade(&picture[at], W, 2, ramps);
      show(W * 6 + 8);
   }
   // a CRGB picture, from its second pixel: the pixels around stay as they were
   fillLeds();
   shade(&leds[1], W, H, ramps);
   showLeds(W * H + 4);
   fillLeds();
   shadeRows(leds, 37, 0, 5, mixed);
   showLeds(37 * 5 + 2);
}
