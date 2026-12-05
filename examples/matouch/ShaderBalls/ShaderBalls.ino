// Bouncing balls drawn by a shader, on the 800x480 RGB panel in 400x240 (see
// the README, "Shaders: a function for every pixel"). The examples
// BouncingBalls draw each ball pixel by pixel and erase it the next frame;
// here every pixel of the picture is computed again at each frame, 8 at a
// time in the ESP32-S3's vector unit: each ball a shaded sphere with a
// highlight, over a sky. Nothing to erase.
//
// For each row, an ordinary function finds the balls crossing it (up to 8);
// the shader then draws them one after the other, and a row with fewer
// balls takes a shorter loop: 31 instructions for 8 pixels with none, 81
// with one, 134 with two... 446 with eight.
//
// Every 100 frames it prints how long the moving and the drawing take:
//   BENCH shader balls: 12345 us a frame
//
// NOT RUN ON A BOARD YET (4 December 2026): it compiles for the ESP32-S3,
// and the same script gives the right pixels in QEMU, against the same
// script in C.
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

char balls[] = R"EOF(
#define W 400
#define H 240
#define NB 10               // balls
#define SLOTS 8             // balls a row can show

// the balls: position and speed in 1/16 of a pixel
int bx[NB];
int by[NB];
int vx[NB];
int vy[NB];
int br[NB];                 // radius in pixels
int bc[NB];                 // colour, 0xRRGGBB
int palette[6] = {0xFF4040, 0x40C0FF, 0xFFD040, 0x60E060, 0xC060FF, 0xFF8020};

// what the shader needs for the balls crossing a row, filled by crossing()
int cx[SLOTS];              // centre x
int dy2[SLOTS];             // (y - centre y) squared
int hy2[SLOTS];             // the same, from the highlight's centre
int off[SLOTS];             // the highlight: up and left of the centre
int inv[SLOTS];             // 65536 / r²: 256 * d² / r² is d² * inv >> 8
int r2[SLOTS];              // r²
int col[SLOTS];

// the balls crossing row y, in slots 0, 1...; how many
int crossing(int y)
{
   int n = 0;
   for (int i = 0; i < NB; i++)
   {
      int dy = y - (by[i] >> 4);
      int r = br[i];
      if (dy * dy < r * r && n < SLOTS)
      {
         cx[n] = bx[i] >> 4;
         dy2[n] = dy * dy;
         off[n] = r / 3;
         hy2[n] = (dy + off[n]) * (dy + off[n]);
         r2[n] = r * r;
         inv[n] = 65536 / (r * r);
         col[n] = bc[i];
         n++;
      }
   }
   return n;
}

shader uint16_t balls(vint16 x, int y)
{
   // ---- once per row: the background, and the balls on this row
   int sky = 0x101830 + ((y * 40 / H) << 8) + (y * 60 / H);
   int n = crossing(y);
   vrgb pix = rgb(sky);
   if (n == 0)
   {
      return rgb565swap(pix);
   }

   // ---- 8 pixels at a time, a ball after the other (the later on top)
   vint16 dx0 = clamp(x - cx[0], -64, 64);
   vint16 d0 = dx0 * dx0 + dy2[0];                   // distance² to the centre
   vint16 hx0 = dx0 + off[0];
   vint16 h0 = hx0 * hx0 + hy2[0];                   // distance² to the highlight
   vrgb ball0 = rgb(col[0]) * (256 - (d0 * inv[0] >> 9)) >> 8;   // darker toward the edge
   ball0 = ball0 + vmax(255 - (h0 * inv[0] >> 3), 0);           // the highlight
   pix = sel(d0 < r2[0], ball0, pix);                    // inside the ball: the ball
   if (n == 1)
   {
      return rgb565swap(pix);
   }

   vint16 dx1 = clamp(x - cx[1], -64, 64);
   vint16 d1 = dx1 * dx1 + dy2[1];
   vint16 hx1 = dx1 + off[1];
   vint16 h1 = hx1 * hx1 + hy2[1];
   vrgb ball1 = rgb(col[1]) * (256 - (d1 * inv[1] >> 9)) >> 8;
   ball1 = ball1 + vmax(255 - (h1 * inv[1] >> 3), 0);
   pix = sel(d1 < r2[1], ball1, pix);
   if (n == 2)
   {
      return rgb565swap(pix);
   }

   vint16 dx2 = clamp(x - cx[2], -64, 64);
   vint16 d2 = dx2 * dx2 + dy2[2];
   vint16 hx2 = dx2 + off[2];
   vint16 h2 = hx2 * hx2 + hy2[2];
   vrgb ball2 = rgb(col[2]) * (256 - (d2 * inv[2] >> 9)) >> 8;
   ball2 = ball2 + vmax(255 - (h2 * inv[2] >> 3), 0);
   pix = sel(d2 < r2[2], ball2, pix);
   if (n == 3)
   {
      return rgb565swap(pix);
   }

   vint16 dx3 = clamp(x - cx[3], -64, 64);
   vint16 d3 = dx3 * dx3 + dy2[3];
   vint16 hx3 = dx3 + off[3];
   vint16 h3 = hx3 * hx3 + hy2[3];
   vrgb ball3 = rgb(col[3]) * (256 - (d3 * inv[3] >> 9)) >> 8;
   ball3 = ball3 + vmax(255 - (h3 * inv[3] >> 3), 0);
   pix = sel(d3 < r2[3], ball3, pix);
   if (n == 4)
   {
      return rgb565swap(pix);
   }

   vint16 dx4 = clamp(x - cx[4], -64, 64);
   vint16 d4 = dx4 * dx4 + dy2[4];
   vint16 hx4 = dx4 + off[4];
   vint16 h4 = hx4 * hx4 + hy2[4];
   vrgb ball4 = rgb(col[4]) * (256 - (d4 * inv[4] >> 9)) >> 8;
   ball4 = ball4 + vmax(255 - (h4 * inv[4] >> 3), 0);
   pix = sel(d4 < r2[4], ball4, pix);
   if (n == 5)
   {
      return rgb565swap(pix);
   }

   vint16 dx5 = clamp(x - cx[5], -64, 64);
   vint16 d5 = dx5 * dx5 + dy2[5];
   vint16 hx5 = dx5 + off[5];
   vint16 h5 = hx5 * hx5 + hy2[5];
   vrgb ball5 = rgb(col[5]) * (256 - (d5 * inv[5] >> 9)) >> 8;
   ball5 = ball5 + vmax(255 - (h5 * inv[5] >> 3), 0);
   pix = sel(d5 < r2[5], ball5, pix);
   if (n == 6)
   {
      return rgb565swap(pix);
   }

   vint16 dx6 = clamp(x - cx[6], -64, 64);
   vint16 d6 = dx6 * dx6 + dy2[6];
   vint16 hx6 = dx6 + off[6];
   vint16 h6 = hx6 * hx6 + hy2[6];
   vrgb ball6 = rgb(col[6]) * (256 - (d6 * inv[6] >> 9)) >> 8;
   ball6 = ball6 + vmax(255 - (h6 * inv[6] >> 3), 0);
   pix = sel(d6 < r2[6], ball6, pix);
   if (n == 7)
   {
      return rgb565swap(pix);
   }

   vint16 dx7 = clamp(x - cx[7], -64, 64);
   vint16 d7 = dx7 * dx7 + dy2[7];
   vint16 hx7 = dx7 + off[7];
   vint16 h7 = hx7 * hx7 + hy2[7];
   vrgb ball7 = rgb(col[7]) * (256 - (d7 * inv[7] >> 9)) >> 8;
   ball7 = ball7 + vmax(255 - (h7 * inv[7] >> 3), 0);
   pix = sel(d7 < r2[7], ball7, pix);
   return rgb565swap(pix);
}

uint32_t seed = 12345;
int rnd(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % n;
}

void start()
{
   for (int i = 0; i < NB; i++)
   {
      br[i] = 10 + rnd(13);
      bx[i] = (br[i] + 1 + rnd(W - 2 * br[i] - 2)) * 16;
      by[i] = (br[i] + 1 + rnd(H - 2 * br[i] - 2)) * 16;
      vx[i] = 20 + rnd(40);
      vy[i] = 16 + rnd(36);
      if (rnd(2) == 1)
      {
         vx[i] = 0 - vx[i];
      }
      bc[i] = palette[i % 6];
   }
}

// one step: each ball moves, and bounces on the edges
void move()
{
   for (int i = 0; i < NB; i++)
   {
      int r = br[i] * 16;
      bx[i] = bx[i] + vx[i];
      by[i] = by[i] + vy[i];
      if (bx[i] < r || bx[i] > W * 16 - r)
      {
         vx[i] = 0 - vx[i];
         bx[i] = bx[i] + vx[i];
      }
      if (by[i] < r || by[i] > H * 16 - r)
      {
         vy[i] = 0 - vy[i];
         by[i] = by[i] + vy[i];
      }
   }
}

int main()
{
   setPixelsize(2);
   start();
   uint32_t spent = 0;
   int f = 0;
   while (true)
   {
      uint32_t t0 = micros();
      move();
      // a row of the picture is 800 pixels apart from the next in led16,
      // whatever the pixel size: one row at a time, each to its place
      for (int y = 0; y < H; y++)
      {
         shadeRows(&led16[y * 800], W, y, y + 1, balls);
      }
      spent = spent + (micros() - t0);
      show16();
      f = f + 1;
      if (f % 100 == 0)
      {
         printfln("BENCH shader balls: %d us a frame", spent / 100);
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

  ScriptExecutable exec = parseScript(balls);
  if (!exec.isExeExists()) {
    showCompileError();
    return;
  }
  printf("ShaderBalls: %u bytes of code\n", (unsigned)exec.exe.binary_size);
  exec.execute("main");
  exec.free();
}

void loop() {
  delay(1000);
}
