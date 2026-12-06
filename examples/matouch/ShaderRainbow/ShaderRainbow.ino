// The classical rainbow as a shader, on the 800x480 RGB panel: every pixel
// is hsv2(x + y + i, 255, 255), and i goes up by 1 each frame, computed 8
// pixels at a time with the ESP32-S3's PIE instructions (docs/shaders.md).
// examples/matouch/RainbowPixel draws the same picture one pixel at a time.
//
// hsv2() is FastLED's rainbow HSV on an 8-bit hue, then RGB565: with
// saturation and value at 255 the colour only depends on the hue,
// (x + y + i) & 255. A shader can't call hsv2(), so two tables of 256 hold
// its red and green (packed in one number) and its blue, computed once with
// FastLED's integer arithmetic; rgb565swap() then packs the pixel as hsv2()
// does. Before it starts, the script checks its picture against hsv2(),
// pixel by pixel:
//   CHECK rainbow shader: 0 pixels differ from hsv2()
// then every 100 frames it prints how long a frame's 384000 pixels take:
//   BENCH shader: ... us a frame
//
// Needs the modified LovyanGFX Bus_RGB driver and FastLED (CHSV, for the
// check); Matouch7.h is the panel configuration. Board: ESP32S3 Dev Module,
// PSRAM "OPI PSRAM", Flash Size 16MB.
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

// HSV -> RGB565 byte swapped like LovyanGFX's frame buffer (SolarOS's hsv2())
static uint16_t hsv16(uint8_t h, uint8_t s, uint8_t v) {
  CRGB d = CHSV(h, s, v);
  uint16_t j = lcd.color565(d.red, d.green, d.blue);
  return ((j & 0xff) << 8) | ((j & 0xFF00) >> 8);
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

shader uint16_t rainbow(vint16 x, int y)
{
   vint16 hue = (x + ((y + i) & 255)) & 255;
   vint16 rg = lut(rgTab, hue);
   return rgb565swap(rgb(rg & 255, (rg >> 8) & 255, lut(bTab, hue)));
}

void draw()
{
   for (int y = 0; y < height; y++)
   {
      shadeRows(&led16[y * 800], width, y, y + 1, rainbow);
   }
}

int main()
{
   tables();

   // the shader's picture against hsv2(), for a few values of i
   int wrong = 0;
   for (i = 0; i < 256; i = i + 85)
   {
      draw();
      for (int y = 0; y < height; y++)
      {
         for (int x = 0; x < width; x++)
         {
            if (led16[y * 800 + x] != hsv2(x + y + i, 255, 255))
            {
               wrong = wrong + 1;
            }
         }
      }
   }
   printfln("CHECK rainbow shader: %d pixels differ from hsv2()", wrong);

   uint32_t spent = 0;
   i = 0;
   while (true)
   {
      uint32_t t0 = micros();
      draw();
      spent = spent + (micros() - t0);
      show16();
      i = i + 1;
      if (i % 100 == 0)
      {
         printfln("BENCH shader: %d us a frame", spent / 100);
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
  // a pointer, not an array: show16() swaps the frame buffers
  bindVariable((char *)"uint16_t *", (char *)"led16", NULL, (void *)&frame_buffer);
  bindFunction((char *)"uint16_t", (char *)"hsv2", (char *)"int,int,int", (void *)hsv16);
  bindFunction((char *)"void", (char *)"show16", NULL, (void *)show16);
  bindFunction((char *)"uint32_t", (char *)"micros", NULL, (void *)scriptMicros);

  ScriptExecutable exec = parseScript(rainbow);
  if (!exec.isExeExists()) {
    showCompileError();
    return;
  }
  printf("ShaderRainbow: %u bytes of code\n", (unsigned)exec.exe.binary_size);
  exec.execute("main");
  exec.free();
}

void loop() {
  delay(1000);
}
