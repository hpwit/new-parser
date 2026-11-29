// The six resolutions of the 800x480 RGB panel, one after the other: the
// script examples/asm/resolutions.sc of SolarOS, run from a sketch. Each
// frame draws a rainbow, a 50 x 50 sun bouncing around and the resolution
// in the top left corner; the lower the resolution, the bigger and blockier
// they get on the panel.
//
//   800x480  each pixel 1 x 1   (pixel_size 1)
//   400x240             2 x 2   (2)
//   266x160             3 x 3   (3)
//   200x120             4 x 4   (4)
//   160x96              5 x 5   (5)
//   266x480             3 x 1   (6)
//
// 2 seconds each (SECONDS below); with a USB keyboard, any key goes to the
// next one and Escape stops. Then it starts again.
//
// The script uses SolarOS's names, bound below: display, width, height,
// stride, updateDisplay(), setResolution() with the M<width>x<height>
// objects, setCursor() and printf() (text on the panel), tprintln() (the
// Serial Monitor), hsv2(), atan2(), millis(), readKey(), argc.
//
// Needs the modified LovyanGFX Bus_RGB driver (double frame buffer with
// show(), _frame_buffer, pixel_size, offset), FastLED (CHSV) and the
// ESP32_USB_Host_HID library with the key hook (see the README's "A USB
// keyboard driving a script"). Matouch7.h is the panel configuration.
// Board: ESP32S3 Dev Module, PSRAM "OPI PSRAM", Flash Size 16MB.
#include <stdarg.h>
#include "Matouch7.h"
#include "FastLED.h"
#include "keyboard.h"
#include "script_executable.h"
#include "binding.h"

#define SECONDS 2

// the compiler recurses through the script's expressions
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

LGFX lcd;
// where the script draws: a pointer, since updateDisplay() swaps the buffers
uint16_t *frame_buffer;
static uint32_t sizeX = 800, sizeY = 480, stride = 800;
static int argCount = 1;

// HSV -> RGB565, byte swapped like LovyanGFX's frame buffer
static uint16_t hsv2(int h, int s, int v) {
  CRGB d = CHSV(h, s, v);
  uint16_t j = lcd.color565(d.red, d.green, d.blue);
  return ((j & 0xff) << 8) | ((j & 0xFF00) >> 8);
}

static float scriptAtan2(float y, float x) {
  return atan2f(y, x);
}

static uint32_t scriptMillis() {
  return millis();
}

void updateDisplay() {
  lcd._bus_instance.show();
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;
  lcd._panel_instance.resetWriteBuffer();
}

void enableGraphicMode() {
}

// --- the resolutions: the driver's pixel_size 1..6 ---
SCRIPT_STRUCT(resolution, {
  int width;
  int height;
  int divx;
  int divy;
})

static resolution M800x480 = {800, 480, 1, 1};
static resolution M400x240 = {400, 240, 2, 2};
static resolution M266x160 = {266, 160, 3, 3};
static resolution M200x120 = {200, 120, 4, 4};
static resolution M160x96 = {160, 96, 5, 5};
static resolution M266x480 = {266, 480, 3, 1};

// a structure passed by value reaches a bound function as its address
// (void * here: the IDE puts its prototypes before the structure)
static void setResolution(const void *p) {
  const resolution *r = (const resolution *)p;
  memset(frame_buffer, 0, 800 * 480 * 2);
  updateDisplay();
  memset(frame_buffer, 0, 800 * 480 * 2);
  lcd._bus_instance.offset = 0;
  lcd._bus_instance.pixel_size = r->divx == r->divy ? r->divx : 6;
  sizeX = r->width;
  sizeY = r->height;
}

// --- text: printf() on the panel from setCursor(), tprintln() to Serial ---
static int textX = 0, textY = 0, textLeft = 0;

static void setCursor(int x, int y) {
  textX = textLeft = x;
  textY = y;
}

// in logical pixels: the frame buffer keeps its 800-pixel stride, so the
// panel's (x, y) is the script's (x, y) at every resolution
static void screenPrintf(const char *format, ...) {
  char text[128];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  lcd.setTextColor(TFT_WHITE);
  for (char *p = text; *p;) {
    char *end = strchr(p, '\n');
    if (end)
      *end = 0;
    lcd.drawString(p, textX, textY);
    textX += lcd.textWidth(p);
    if (!end)
      break;
    textX = textLeft;
    textY += lcd.fontHeight();
    p = end + 1;
  }
}

static void tprintln(const char *format, ...) {
  va_list args;
  va_start(args, format);
  vprintf(format, args);
  va_end(args);
  printf("\n");
}

// --- the keys, from the keyboard's task to the script's ---
#define KEY_QUEUE 16
static volatile uint8_t keyQueue[KEY_QUEUE];
static volatile uint8_t keyHead = 0, keyTail = 0;

void print_char(key_return k) {
  uint8_t c = k.key_char;
  if (k.key_code == HID_KEY_ESC)
    c = 27;
  else if (k.key_code == HID_KEY_ENTER)
    c = 13;
  if (c == 0)
    return;
  uint8_t next = (keyHead + 1) % KEY_QUEUE;
  if (next != keyTail) {
    keyQueue[keyHead] = c;
    keyHead = next;
  }
}

int readKey() {
  if (keyTail == keyHead)
    return 0;
  int c = keyQueue[keyTail];
  keyTail = (keyTail + 1) % KEY_QUEUE;
  return c;
}

char script[] = R"EOF(// Every resolution of the panel, one after the other: setResolution() with
// the M<width>x<height> objects, the driver's six modes (each pixel n x n,
// n 1..5, and 3 x 1).
//   asm run resolutions.sc        2 seconds each (any key: next one)
//   asm run resolutions.sc 5      5 seconds each
// Escape stops. Each frame: a rainbow, a 50 x 50 image (a sun) bouncing
// around, and the resolution written on the screen. The image and the text
// are 50 x 50 and 8 pt in *logical* pixels: the lower the resolution, the
// bigger and blockier they get on the panel.

uint16_t img[2500];      // the 50 x 50 image, row by row; 0 is transparent
uint16_t row[800];       // one rainbow row, copied down the screen

// builds the sun: a disc shaded from yellow to orange, and 12 rays
void makeImage()
{
   for (int y = 0; y < 50; y++)
   {
      for (int x = 0; x < 50; x++)
      {
         int dx = x - 25;
         int dy = y - 25;
         int d2 = dx * dx + dy * dy;
         uint16_t c = 0;
         if (d2 <= 13 * 13)
            c = hsv2(20 + (d2 * 20) / 169, 255, 255);   // yellow core to orange edge
         else if (d2 <= 24 * 24)
         {
            float fy = dy;                              // atan2 takes floats
            float fx = dx;
            float a = atan2(fy, fx) * 12.0 / 6.2832;    // 12 rays
            int whole = a;                              // no casts: an int keeps the whole part
            float f = a - whole;
            if (f < 0)
               f = f + 1.0;
            if (f < 0.25 || f > 0.75)
               c = hsv2(28, 255, 255);
         }
         img[y * 50 + x] = c;
      }
   }
}

void drawImage(int px, int py)
{
   for (int y = 0; y < 50; y++)
   {
      int sy = py + y;
      if (sy >= 0 && sy < height)
      {
         for (int x = 0; x < 50; x++)
         {
            int sx = px + x;
            uint16_t c = img[y * 50 + x];
            if (c != 0 && sx >= 0 && sx < width)
               display[sy * stride + sx] = c;
         }
      }
   }
}

void drawFrame(int t, int px, int py, resolution r)
{
   // every pixel is redrawn below: no clear(), which would write the whole
   // frame buffer once more (768 KB at 800 x 480) and slow everything down
   for (int x = 0; x < width; x++)
      row[x] = hsv2((x * 255) / width + t, 255, 110);
   for (int y = 0; y < height; y++)
      for (int x = 0; x < width; x++)
         display[y * stride + x] = row[x];
   drawImage(px, py);
   setCursor(2, 2);                           // the text at the top left
   printf("%d x %d\n", r.width, r.height);
   printf("pixel %dx%d\n", r.divx, r.divy);
   updateDisplay();
}

// shows one resolution for `seconds`; false when Escape was pressed
bool showResolution(resolution r, int seconds)
{
   setResolution(r);
   tprintln("%d x %d   (each pixel %d x %d)", r.width, r.height, r.divx, r.divy);
   int px = (width - 50) / 2;
   int py = (height - 50) / 2;
   int vx = 1;
   int vy = 1;
   uint32_t start = millis();
   int t = 0;
   while (millis() - start < seconds * 1000)
   {
      drawFrame(t, px, py, r);
      t = t + 3;
      px = px + vx;
      py = py + vy;
      if (px < 0 || px + 50 > width)
         vx = -vx;
      if (py < 0 || py + 50 > height)
         vy = -vy;
      int k = readKey();
      if (k == 27)
         return false;
      if (k > 0 && k < 128)
         return true;
   }
   return true;
}

void main(int seconds)
{
   enableGraphicMode();
   if (argc < 1)
      seconds = 2;
   makeImage();
   if (!showResolution(M800x480, seconds)) return;
   if (!showResolution(M400x240, seconds)) return;
   if (!showResolution(M266x160, seconds)) return;
   if (!showResolution(M200x120, seconds)) return;
   if (!showResolution(M160x96, seconds)) return;
   if (!showResolution(M266x480, seconds)) return;
}
)EOF";

// lcd.init() on core 0 so Bus_RGB's line copy interrupts stay off core 1, where the script draws
static void lcdInitTask(void *done) {
  lcd.init();
  xTaskNotifyGive((TaskHandle_t)done);
  vTaskDelete(NULL);
}

static ScriptExecutable *exec;

void setup() {
  Serial.begin(115200);
  xTaskCreatePinnedToCore(lcdInitTask, "lcdInit", 4096, xTaskGetCurrentTaskHandle(), 5, NULL, 0);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;

  bindVariable((char *)"uint16_t *", (char *)"display", NULL, (void *)&frame_buffer);
  bindVariable((char *)"uint32_t", (char *)"width", NULL, (void *)&sizeX);
  bindVariable((char *)"uint32_t", (char *)"height", NULL, (void *)&sizeY);
  bindVariable((char *)"uint32_t", (char *)"stride", NULL, (void *)&stride);
  bindVariable((char *)"int", (char *)"argc", NULL, (void *)&argCount);
  bindFunction((char *)"void", (char *)"updateDisplay", NULL, (void *)updateDisplay);
  bindFunction((char *)"void", (char *)"enableGraphicMode", NULL, (void *)enableGraphicMode);
  bindFunction((char *)"uint16_t", (char *)"hsv2", (char *)"int h,int s,int v", (void *)hsv2);
  bindFunction((char *)"float", (char *)"atan2", (char *)"float y,float x", (void *)scriptAtan2);
  bindFunction((char *)"uint32_t", (char *)"millis", NULL, (void *)scriptMillis);
  bindFunction((char *)"int", (char *)"readKey", NULL, (void *)readKey);
  bindFunction((char *)"void", (char *)"setCursor", (char *)"int x,int y", (void *)setCursor);
  // before compiling: this printf replaces the built-in one (to Serial)
  bindFunction((char *)"void", (char *)"printf", (char *)"char *format,Args", (void *)screenPrintf);
  bindFunction((char *)"void", (char *)"tprintln", (char *)"char *format,Args", (void *)tprintln);
  bindStruct(resolution_definition);
  bindVariable((char *)"resolution", (char *)"M800x480", NULL, (void *)&M800x480);
  bindVariable((char *)"resolution", (char *)"M400x240", NULL, (void *)&M400x240);
  bindVariable((char *)"resolution", (char *)"M266x160", NULL, (void *)&M266x160);
  bindVariable((char *)"resolution", (char *)"M200x120", NULL, (void *)&M200x120);
  bindVariable((char *)"resolution", (char *)"M160x96", NULL, (void *)&M160x96);
  bindVariable((char *)"resolution", (char *)"M266x480", NULL, (void *)&M266x480);
  bindFunction((char *)"void", (char *)"setResolution", (char *)"resolution r", (void *)setResolution);

  static ScriptExecutable compiled = parseScript(script);
  if (!compiled.isExeExists()) {
    showCompileError();
    return;
  }
  exec = &compiled;
  printf("resolutions: %u bytes of code\n", (unsigned)compiled.exe.binary_size);

  hid_keyboard_print_char = print_char;
  app_main_keyboard();
}

void loop() {
  if (exec == NULL) {
    delay(1000);
    return;
  }
  Arguments args;
  args.add(SECONDS);
  exec->execute("main", &args);
  delay(500);
}
