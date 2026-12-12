// The rainbow of ShaderRainbow, as a shader that gives RGB888: 3 bytes a
// pixel, red, green, blue (docs/shaders.md, "Pictures of 3 bytes a pixel").
// Every pixel is FastLED's rainbow CHSV(x + y + i, 255, 255), and i goes up
// by 1 each frame, computed 8 pixels at a time with the ESP32-S3's PIE
// instructions into a uint8_t line of 800 x 3 bytes.
//
// A shader can't call CHSV, so two tables of 256 hold its red and green
// (packed in one number) and its blue, computed with FastLED's integer
// arithmetic; rgb888() writes the three bytes. Before it starts, the script
// checks every byte of its picture against CHSV, for a few values of i:
//   CHECK rainbow888 shader: 0 bytes differ from CHSV
// then every 100 frames it prints how long the shader takes for a frame's
// 384000 pixels (1152000 bytes):
//   BENCH shader rgb888: ... us a frame
//
// The MaTouch's panel takes RGB565: show888() stands in for the driver of an
// RGB888 display, turning each line into the panel's pixels (not counted in
// the time above).
//
// Needs the modified LovyanGFX Bus_RGB driver and FastLED (CHSV); Matouch7.h
// is the panel configuration. Board: ESP32S3 Dev Module, PSRAM "OPI PSRAM",
// Flash Size 16MB.
#include "Matouch7.h"
#include "FastLED.h"
#include "script_executable.h"
#include "binding.h"

LGFX lcd;
uint16_t *frame_buffer;
static uint32_t _sizex = 800;
static uint32_t _sizey = 480;

void show16() {
  lcd._bus_instance.show();
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;
  lcd._panel_instance.resetWriteBuffer();
}

static uint32_t scriptMicros() {
  return micros();
}

// FastLED's rainbow colour of a hue, as 0xRRGGBB
static int chsv(int h) {
  CRGB d = CHSV((uint8_t)h, 255, 255);
  return (d.red << 16) | (d.green << 8) | d.blue;
}

// a line of 3 bytes a pixel to row y of the panel (RGB565, the two bytes
// swapped as LovyanGFX keeps them)
static void show888(uint8_t *line, int y) {
  uint16_t *row = frame_buffer + y * 800;
  for (int x = 0; x < 800; x++) {
    uint8_t *p = line + 3 * x;
    uint16_t j = ((p[0] & 0xF8) << 8) | ((p[1] & 0xFC) << 3) | (p[2] >> 3);
    row[x] = (j << 8) | (j >> 8);
  }
}

char rainbow[] = R"EOF(
s_int rgTab[256];            // red + green * 256 (as 16 bits) for each hue
s_int bTab[256];             // blue
int i;                       // goes up by 1 each frame

// FastLED's hsv2rgb_rainbow(hue, 255, 255), as SolarOS's hsv2() computes it
void tables()
{
   for (int h = 0; h < 256; h++)
   {
      int offset8 = (h & 31) * 8;
      int third = (offset8 * 86) >> 8;        // scale8(offset8, 85)
      int twothirds = (offset8 * 171) >> 8;   // scale8(offset8, 170)
      int r = 0;
      int g = 0;
      int b = 0;
      int section = h >> 5;
      if (section == 0)
      {
         r = 255 - third;
         g = third;
      }
      if (section == 1)
      {
         r = 171;
         g = 85 + third;
      }
      if (section == 2)
      {
         r = 171 - twothirds;
         g = 170 + third;
      }
      if (section == 3)
      {
         g = 255 - third;
         b = third;
      }
      if (section == 4)
      {
         g = 171 - twothirds;
         b = 85 + twothirds;
      }
      if (section == 5)
      {
         r = third;
         b = 255 - third;
      }
      if (section == 6)
      {
         r = 85 + third;
         b = 171 - third;
      }
      if (section == 7)
      {
         r = 170 + third;
         b = 85 - third;
      }
      int rg = r + g * 256;
      if (rg > 32767)
      {
         rg = rg - 65536;     // the same 16 bits in an s_int
      }
      rgTab[h] = rg;
      bTab[h] = b;
   }
}

shader uint8_t rainbow888(vint16 x, int y)
{
   vint16 hue = (x + ((y + i) & 255)) & 255;
   vint16 rg = lut(rgTab, hue);
   return rgb888(rgb(rg & 255, (rg >> 8) & 255, lut(bTab, hue)));
}

uint8_t line[800 * 3];       // one row, 3 bytes a pixel

int main()
{
   tables();

   // every byte of the shader's rows against CHSV, for a few values of i
   int wrong = 0;
   for (i = 0; i < 256; i = i + 85)
   {
      for (int y = 0; y < height; y++)
      {
         shadeRows(line, width, y, y + 1, rainbow888);
         for (int x = 0; x < width; x++)
         {
            int c = chsv(x + y + i);
            if (line[3 * x] != ((c >> 16) & 255))
            {
               wrong = wrong + 1;
            }
            if (line[3 * x + 1] != ((c >> 8) & 255))
            {
               wrong = wrong + 1;
            }
            if (line[3 * x + 2] != (c & 255))
            {
               wrong = wrong + 1;
            }
         }
      }
   }
   printfln("CHECK rainbow888 shader: %d bytes differ from CHSV", wrong);

   uint32_t spent = 0;
   i = 0;
   while (true)
   {
      for (int y = 0; y < height; y++)
      {
         uint32_t t0 = micros();
         shadeRows(line, width, y, y + 1, rainbow888);
         spent = spent + (micros() - t0);
         show888(line, y);
      }
      show16();
      i = i + 1;
      if (i % 100 == 0)
      {
         printfln("BENCH shader rgb888: %d us a frame", spent / 100);
         spent = 0;
      }
   }
}
)EOF";

// lcd.init() on core 0 so Bus_RGB's line copy interrupts stay off core 1, where the script draws
static void lcdInitTask(void *done) {
  lcd.init();
  xTaskNotifyGive((TaskHandle_t)done);
  vTaskDelete(NULL);
}

void setup() {
  Serial.begin(115200);
  xTaskCreatePinnedToCore(lcdInitTask, "lcdInit", 4096, xTaskGetCurrentTaskHandle(), 5, NULL, 0);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;
  lcd._bus_instance.offset = 0;
  lcd._bus_instance.pixel_size = 1;

  bindVariable((char *)"uint32_t", (char *)"width", NULL, (void *)&_sizex);
  bindVariable((char *)"uint32_t", (char *)"height", NULL, (void *)&_sizey);
  bindFunction((char *)"int", (char *)"chsv", (char *)"int", (void *)chsv);
  bindFunction((char *)"void", (char *)"show888", (char *)"uint8_t *,int", (void *)show888);
  bindFunction((char *)"void", (char *)"show16", NULL, (void *)show16);
  bindFunction((char *)"uint32_t", (char *)"micros", NULL, (void *)scriptMicros);

  ScriptExecutable exec = parseScript(rainbow);
  if (!exec.isExeExists()) {
    showCompileError();
    return;
  }
  printf("ShaderRainbow888: %u bytes of code\n", (unsigned)exec.exe.binary_size);
  exec.execute("main");
  exec.free();
}

void loop() {
  delay(1000);
}
