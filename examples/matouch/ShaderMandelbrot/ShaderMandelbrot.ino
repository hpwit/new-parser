// The Mandelbrot set drawn by a shader, zooming in over 500 frames, on the
// 800x480 RGB panel in 400x240 (see the README, "Shaders: a function for
// every pixel"). From the whole set it moves to the Elephant Valley, the
// cusp on its right, 20 times closer at the end, then starts again; the
// colours turn as it goes.
//
// A shader has no loop: the 32 steps of z = z * z + c are written one after
// the other. And it computes with 16-bit numbers (4096 is 1): that is what
// stops the zoom at 20 times. Deeper, neighbouring pixels would fall on the
// same point; that needs 32 bits, which the vector unit has no
// multiplication for (see examples/matouch/Mandelbrot for floats).
//
// Every 100 frames it prints how long a frame's 96000 pixels take:
//   BENCH shader mandelbrot: 52700 us a frame
//
// On a MaTouch 7" (ESP32-S3 with PSRAM): 52.6 ms a frame, whatever the
// picture. One pixel at a time, an ordinary script (whose loop stops as
// soon as a point escapes) takes 518 to 729 ms, for the same pixels
// (docs/shaders.md).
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

char mandelbrot[] = R"EOF(
#define W 400
#define H 240
#define FRAMES 500

int left;                   // the real part at x = 0, 4096 is 1
int top;                    // the imaginary part at y = 0
int step;                   // from a pixel to the next, 4096 * 256 is 1
int t;                      // the frame, for the colours

// where frame f looks: from 3.2 wide around (-0.6, 0) at frame 0 to
// 0.16 wide around (0.2925, 0.0154) at the last
void place(int f)
{
   float k = f / (FRAMES - 1.0);
   float zoom = 1.0;
   for (int i = 0; i < f; i++)
   {
      zoom = zoom * 0.99402;               // 0.99402 ^ 499: 1/20
   }
   float width = 3.2 * zoom;
   float cx = -0.6 + (0.2925 + 0.6) * (1.0 - zoom) / 0.95;
   float cy = 0.0154 * (1.0 - zoom) / 0.95;
   float s = width / W;
   step = s * 4096.0 * 256.0;
   left = (cx - s * (W / 2)) * 4096.0;
   top = (cy - s * (H / 2)) * 4096.0;
   t = f;
}

shader uint16_t mandel(vint16 x, int y)
{
   int ci0 = top + ((y * step) >> 8);       // once per row
   vint16 ci = ci0;
   vint16 cr = left + (x * step >> 8);
   vint16 zr = cr;                          // the first step: z = c
   vint16 zi = ci;
   vint16 zr2 = 0;
   vint16 zi2 = 0;
   vint16 live = 0 - 1;                     // all ones: not escaped yet
   vint16 count = 0;
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
   zr2 = zr * zr >> 12;
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);
   count = count - live;
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);

   // the colour from the number of steps before escaping; black inside
   vint16 h = count * 36 + t * 4;
   vrgb c = rgb(128 + vsin(h), 128 + vsin(h + 341), 128 + vsin(h + 683));
   c = c * vmin(count * 24 + 64, 256) >> 8; // darker for the points that escape at once
   return rgb565swap(sel(live == 0, c, rgb(0, 0, 0)));
}

int main()
{
   setPixelsize(2);
   uint32_t spent = 0;
   int f = 0;
   int n = 0;
   while (true)
   {
      place(f);
      uint32_t t0 = micros();
      // a row of the picture is 800 pixels apart from the next in led16,
      // whatever the pixel size: one row at a time, each to its place
      for (int y = 0; y < H; y++)
      {
         shadeRows(&led16[y * 800], W, y, y + 1, mandel);
      }
      spent = spent + (micros() - t0);
      show16();
      f = (f + 1) % FRAMES;
      n = n + 1;
      if (n % 100 == 0)
      {
         printfln("BENCH shader mandelbrot: %d us a frame", spent / 100);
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

  ScriptExecutable exec = parseScript(mandelbrot);
  if (!exec.isExeExists()) {
    showCompileError();
    return;
  }
  printf("ShaderMandelbrot: %u bytes of code\n", (unsigned)exec.exe.binary_size);
  exec.execute("main");
  exec.free();
}

void loop() {
  delay(1000);
}
