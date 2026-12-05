// A neon kaleidoscope drawn by a shader, on the 800x480 RGB panel in 400x240
// (see the README, "Shaders: a function for every pixel"): large rings,
// rings inside them and diamonds, mirrored four ways around the centre.
// They breathe, the colours run outward from blue to gold, and where the
// lines meet the saturating additions of the vector unit turn them white.
// 404 instructions for 8 pixels: the heaviest of the shader examples.
//
// Every 100 frames it prints how long a frame's 96000 pixels take:
//   BENCH shader neon: 31452 us a frame
//
// On a MaTouch 7" (ESP32-S3 with PSRAM): 31.5 ms a frame. The same picture
// computed one pixel at a time by an ordinary script takes 251.2 ms, and
// gives the same pixels (docs/shaders.md).
//
// Needs the modified LovyanGFX Bus_RGB driver; Matouch7.h is the panel
// configuration. Board: ESP32S3 Dev Module, PSRAM "OPI PSRAM", Flash Size
// 16MB.
#include "Matouch7.h"
#include "script_executable.h"
#include "binding.h"

LGFX lcd;
uint16_t *frame_buffer;

void show16() {
  lcd._bus_instance.show();
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;
  lcd._panel_instance.resetWriteBuffer();
}

static uint32_t scriptMicros() {
  return micros();
}

void clearscreen() {
  memset(frame_buffer, 0, 800 * 480 * 2);
}

// pixel_size h: each pixel of the picture is shown as h x h pixels of the panel
void setPixelsize(int h) {
  clearscreen();
  show16();
  clearscreen();
  lcd._bus_instance.offset = 0;
  lcd._bus_instance.pixel_size = h;
}

char neon[] = R"EOF(
#define W 400
#define H 240

s_int glow[256];            // the light of a line at a distance: a bright core, then a halo
int t;                      // the time, 0 to 1023

void setup()
{
   for (int i = 0; i < 256; i++)
   {
      glow[i] = 255 * 300 / (300 + i * i);
   }
}

shader uint16_t neon(vint16 x, int y)
{
   // ---- once per row: the same above and below the middle row
   int ay = y - (H / 2);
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
   vint16 ax = vabs(x - (W / 2));              // mirrored left and right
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
   return rgb565swap(light + core);
}

int main()
{
   setPixelsize(2);
   setup();
   uint32_t spent = 0;
   int n = 0;
   while (true)
   {
      t = (n * 4) & 1023;
      uint32_t t0 = micros();
      // a row of the picture is 800 pixels apart from the next in led16,
      // whatever the pixel size: one row at a time, each to its place
      for (int y = 0; y < H; y++)
      {
         shadeRows(&led16[y * 800], W, y, y + 1, neon);
      }
      spent = spent + (micros() - t0);
      show16();
      n = n + 1;
      if (n % 100 == 0)
      {
         printfln("BENCH shader neon: %d us a frame", spent / 100);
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

  // a pointer, not an array: show16() swaps the frame buffers
  bindVariable((char *)"uint16_t *", (char *)"led16", NULL, (void *)&frame_buffer);
  bindFunction((char *)"void", (char *)"show16", NULL, (void *)show16);
  bindFunction((char *)"void", (char *)"setPixelsize", (char *)"int", (void *)setPixelsize);
  bindFunction((char *)"uint32_t", (char *)"micros", NULL, (void *)scriptMicros);

  ScriptExecutable exec = parseScript(neon);
  if (!exec.isExeExists()) {
    showCompileError();
    return;
  }
  printf("ShaderNeon: %u bytes of code\n", (unsigned)exec.exe.binary_size);
  exec.execute("main");
  exec.free();
}

void loop() {
  delay(1000);
}
