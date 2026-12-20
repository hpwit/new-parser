// Paint on the MaTouch 7" (ESP32-S3, 800x480 RGB panel): the console look's
// paint application of the ui tutorial (docs/ui/console/8_paint.sc), its
// script inside this sketch, run by ESPLiveScript with the ui library.
//
// The sketch gives the library its screen, its input and its files through
// a ScriptUiPort:
// - the screen: the panel's two frame buffers (LovyanGFX's modified
//   Bus_RGB). The widgets draw into the hidden one; present() swaps them at
//   the next frame and copies what changed into the new hidden one, so both
//   always hold the same picture (no 768 KB copy per frame).
// - the touch screen: the GT911, reset through the CH422G I/O expander with
//   its INT line low so that it answers on 0x5D (the expander also turns
//   the backlight on). A USB keyboard works as well: the arrows, Tab,
//   Enter, Escape, Backspace and the letters (the ESP32_USB_Host_HID
//   library's keyboard.h).
// - files: the FFat partition, for File > Save and File > Open (drawings
//   in the library's .lsp format, at the partition's root).
//
// Board: ESP32S3 Dev Module, PSRAM "OPI PSRAM", Flash Size 16MB, Partition
// Scheme "16M Flash (3MB APP/9.9MB FATFS)":
//   esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB
// Needs the modified LovyanGFX (Bus_RGB with show()); Matouch7.h is the
// panel's configuration.
#define USE_SCRIPT_UI // the ui library: before script_executable.h
#include <Wire.h>
#include <FFat.h>
#include "Matouch7.h"
#include "keyboard.h"
#include "script_executable.h"
#include "script_ui.h"

static LGFX lcd;
static bool touchReady = false;

// ---- the screen ----

static const int W = 800, H = 480;
// what was drawn since the last present(): the hidden buffer's changed
// rectangle (x1 < x0: nothing)
static int dirtyX0 = 0, dirtyY0 = 0, dirtyX1 = -1, dirtyY1 = -1;

static uint16_t *backBuffer() { return (uint16_t *)lcd._bus_instance._frame_buffer; }
static uint16_t *frontBuffer()
{
  uint8_t *back = lcd._bus_instance._frame_buffer;
  return (uint16_t *)(back == lcd._bus_instance.frame_buffers[0] ? lcd._bus_instance.frame_buffers[1]
                                                                    : lcd._bus_instance.frame_buffers[0]);
}

static void markDirty(int x, int y, int w, int h)
{
  if (dirtyX1 < dirtyX0)
  {
    dirtyX0 = x;
    dirtyY0 = y;
    dirtyX1 = x + w - 1;
    dirtyY1 = y + h - 1;
    return;
  }
  if (x < dirtyX0) dirtyX0 = x;
  if (y < dirtyY0) dirtyY0 = y;
  if (x + w - 1 > dirtyX1) dirtyX1 = x + w - 1;
  if (y + h - 1 > dirtyY1) dirtyY1 = y + h - 1;
}

// a 0xRRGGBB colour as the frame buffer holds it: RGB565, bytes swapped
static uint16_t panelColour(uint32_t rgb)
{
  const uint16_t c = ((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F);
  return (uint16_t)((c >> 8) | (c << 8));
}

static bool clip(int &x, int &y, int &w, int &h)
{
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  return w > 0 && h > 0;
}

static int portWidth() { return W; }
static int portHeight() { return H; }

static void portFill(int x, int y, int w, int h, uint32_t rgb)
{
  if (!clip(x, y, w, h))
    return;
  const uint16_t c = panelColour(rgb);
  uint16_t *fb = backBuffer();
  for (int j = y; j < y + h; j++)
  {
    uint16_t *row = fb + j * W + x;
    for (int i = 0; i < w; i++)
      row[i] = c;
  }
  markDirty(x, y, w, h);
}

// a canvas's RGB565 pixels
static void portBlit(int x, int y, int w, int h, const uint16_t *pixels, int stride)
{
  const int x0 = x, y0 = y;
  if (!clip(x, y, w, h))
    return;
  uint16_t *fb = backBuffer();
  for (int j = 0; j < h; j++)
  {
    const uint16_t *from = pixels + (size_t)(y - y0 + j) * stride + (x - x0);
    uint16_t *row = fb + (y + j) * W + x;
    for (int i = 0; i < w; i++)
      row[i] = (uint16_t)((from[i] >> 8) | (from[i] << 8));
  }
  markDirty(x, y, w, h);
}

// The hidden buffer shown at the next frame, then what changed copied into
// the buffer that is now hidden: both hold the same picture again.
static void portPresent()
{
  if (dirtyX1 < dirtyX0)
    return;
  lcd._bus_instance.show(); // waits for the frame boundary
  lcd._panel_instance.resetWriteBuffer();
  const uint16_t *shown = frontBuffer();
  uint16_t *hidden = backBuffer();
  const int w = dirtyX1 - dirtyX0 + 1;
  for (int j = dirtyY0; j <= dirtyY1; j++)
    memcpy(hidden + j * W + dirtyX0, shown + j * W + dirtyX0, (size_t)w * 2);
  dirtyX1 = -1;
}

static void portBegin()
{
  // both buffers black, as the console look's background
  memset(lcd._bus_instance.frame_buffers[0], 0, W * H * 2);
  memset(lcd._bus_instance.frame_buffers[1], 0, W * H * 2);
  dirtyX1 = -1;
}

// ---- the input ----

// 1 while a finger is down; where it is, or once lifted where it last was
static int portPointer(int *x, int *y)
{
  static int lastX = 0, lastY = 0;
  int32_t tx, ty;
  const bool down = touchReady && lcd.getTouch(&tx, &ty) != 0;
  if (down)
  {
    lastX = (int)tx;
    lastY = (int)ty;
  }
  *x = lastX;
  *y = lastY;
  return down ? 1 : 0;
}

// keys typed on the USB keyboard, for the library's key()
static volatile int keyRing[16];
static volatile uint8_t keyHead = 0, keyTail = 0;

static void keyPressed(key_return k)
{
  int key = 0;
  switch (k.key_code)
  {
  case HID_KEY_UP: key = SCRIPT_UI_KEY_UP; break;
  case HID_KEY_DOWN: key = SCRIPT_UI_KEY_DOWN; break;
  case HID_KEY_LEFT: key = SCRIPT_UI_KEY_LEFT; break;
  case HID_KEY_RIGHT: key = SCRIPT_UI_KEY_RIGHT; break;
  case HID_KEY_ENTER: key = SCRIPT_UI_KEY_ENTER; break;
  case HID_KEY_TAB: key = SCRIPT_UI_KEY_TAB; break;
  case HID_KEY_ESC: key = SCRIPT_UI_KEY_ESCAPE; break;
  case HID_KEY_DEL: key = 8; break; // the backspace key
  default: key = k.key_char; break;
  }
  if (key == 0)
    return;
  const uint8_t next = (keyHead + 1) % 16;
  if (next != keyTail)
  {
    keyRing[keyHead] = key;
    keyHead = next;
  }
}

static int portKey()
{
  if (keyTail == keyHead)
    return 0;
  const int key = keyRing[keyTail];
  keyTail = (keyTail + 1) % 16;
  return key;
}

static void portWait(int ms) { vTaskDelay(pdMS_TO_TICKS(ms > 0 ? ms : 1)); }

// ---- files: the FFat partition ----

static bool filesReady = false;

static void filePath(const char *name, char *out, size_t size)
{
  snprintf(out, size, name[0] == '/' ? "%s" : "/%s", name);
}

static int portSave(const char *name, const void *data, int size)
{
  if (!filesReady)
    return -1;
  char path[128];
  filePath(name, path, sizeof(path));
  File f = FFat.open(path, FILE_WRITE);
  if (!f)
    return -1;
  const size_t written = f.write((const uint8_t *)data, (size_t)size);
  f.close();
  return written == (size_t)size ? 0 : -1;
}

static int portLoad(const char *name, void *data, int max)
{
  if (!filesReady)
    return -1;
  char path[128];
  filePath(name, path, sizeof(path));
  File f = FFat.open(path, FILE_READ);
  if (!f)
    return -1;
  const int n = (int)f.read((uint8_t *)data, (size_t)max);
  f.close();
  return n;
}

static const ScriptUiPort port = {
    portWidth, portHeight, portFill, NULL, NULL, NULL, portPresent,
    portPointer, portKey, portWait, portBegin, portBlit, portSave, portLoad,
};

// ---- the board ----

// The CH422G I/O expander (I2C, SDA 8, SCL 9): 0x24 selects its mode, 0x38
// writes its outputs: EXIO1 the touch controller's reset, EXIO2 the
// backlight, EXIO3 the panel's reset, EXIO4 the SD card's CS. The GT911
// takes address 0x5D when its INT line (GPIO 4) is low as it leaves reset.
static void boardBegin()
{
  Wire.begin(8, 9);
  Wire.beginTransmission(0x24);
  Wire.write(0x01); // outputs enabled
  Wire.endTransmission();
  pinMode(4, OUTPUT);
  digitalWrite(4, LOW);
  Wire.beginTransmission(0x38);
  Wire.write(0x1C); // backlight, panel and SD lines high, touch in reset
  Wire.endTransmission();
  delay(10);
  Wire.beginTransmission(0x38);
  Wire.write(0x1E); // touch out of reset
  Wire.endTransmission();
  delay(60);
  pinMode(4, INPUT);
  delay(50);
  Wire.end();
}

// lcd.init() on core 0: Bus_RGB's interrupts are allocated on the core
// that runs it, away from the script on core 1
static void lcdInitTask(void *done)
{
  lcd.init();
  xTaskNotifyGive((TaskHandle_t)done);
  vTaskDelete(NULL);
}

static ScriptExecutable *paint = NULL;

// the script's main(): the application until File > Quit, then again
static void paintTask(void *)
{
  for (;;)
  {
    if (!paint->execute("main"))
      printf("the script stopped with an error\n");
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

char script[] = R"EOF(
// 8_paint.sc (console look): a small paint application.
//
// Menus as tabs in the frame's top bar (File: New, Open, Save, Quit; Help:
// About), three dropdown
// lists (the shape, the brush's size, the colour) and a picture to draw in
// with a finger. Save and Open ask for a name and keep the drawing in a
// file next to the script.
//
// Everything on the screen comes from the ui library: uiMenu() and
// uiMenuItem(), uiDropdown(), uiCanvas() with uiPen(), uiDraw() and
// uiPreview(), uiInput() and uiMessage().

int canvas;              // the picture
int shape;               // the dropdown lists
int size;
int colour;

int drawing = 0;         // 1 while a finger is drawing
int startX;              // where it came down
int startY;
int lastX;               // where it was a moment ago
int lastY;
int changed = 0;         // the drawing is not saved

// the pen from the lists: its colour and its size
void setPen()
{
   int c = 0x000000;                   // Black
   int k = colour.value;
   if (k == 1)
      c = 0xD32F2F;                    // Red
   if (k == 2)
      c = 0x2E7D32;                    // Green
   if (k == 3)
      c = 0x1E4FA3;                    // Blue
   if (k == 4)
      c = 0xFBC02D;                    // Yellow
   if (k == 5)
      c = 0xEF6C00;                    // Orange
   if (k == 6)
      c = 0x7B1FA2;                    // Purple
   if (k == 7)
      c = 0xFFFFFF;                    // White: the eraser
   int s = 1;
   k = size.value;
   if (k == 1)
      s = 2;
   if (k == 2)
      s = 4;
   if (k == 3)
      s = 8;
   if (k == 4)
      s = 12;
   uiPen(c, s);
}

// a size or a colour was chosen in its list
void onPen(int id)
{
   setPen();
}

// A finger on the picture: called while it moves, and once when it lifts.
// The first list's options are in the order of uiDraw()'s shapes: 0 the
// pen, then 1 a line, 2 a rectangle, 3 an ellipse, 4 and 5 the filled ones.
void onCanvas(int id)
{
   int x = uiPointerX();
   int y = uiPointerY();
   int tool = shape.value;
   if (uiPointerDown() == 1)
   {
      if (drawing == 0)
      {
         drawing = 1;
         startX = x;
         startY = y;
         lastX = x;
         lastY = y;
      }
      if (tool == 0)
      {
         // the pen: a line from where the finger was
         uiDraw(canvas, 1, lastX, lastY, x, y);
         lastX = x;
         lastY = y;
      }
      else
         uiPreview(canvas, tool, startX, startY, x, y);   // shown, not drawn yet
   }
   else
   {
      // lifted: the shape is drawn
      if (tool != 0)
         uiDraw(canvas, tool, startX, startY, x, y);
      drawing = 0;
      changed = 1;
   }
}

void onNew(int id)
{
   if (changed == 1 && uiMessage("New", "Erase the drawing?", "Yes|No") != 0)
      return;
   uiCanvasClear(canvas, 0xFFFFFF);
   changed = 0;
}

void onSave(int id)
{
   char *name = uiInput("Save", "File name:", "drawing");
   if (name[0] == 0)
      return;                          // cancelled
   if (uiCanvasSave(canvas, name) == 0)
   {
      changed = 0;
      uiMessage("Save", "The drawing is saved.", "OK");
   }
   else
      uiMessage("Save", "The file could not be written.", "OK");
}

void onOpen(int id)
{
   if (changed == 1 && uiMessage("Open", "Replace the drawing?", "Yes|No") != 0)
      return;
   char *name = uiInput("Open", "File name:", "drawing");
   if (name[0] == 0)
      return;
   if (uiCanvasLoad(canvas, name) == 0)
      changed = 0;
   else
      uiMessage("Open", "There is no such drawing.", "OK");
}

void onQuit(int id)
{
   if (changed == 1 && uiMessage("Quit", "Leave without saving?", "Yes|No") != 0)
      return;
   uiQuit();
}

void onAbout(int id)
{
   uiMessage("About", "A small paint application, written in ESPLiveScript with its ui library.", "OK");
}

int main()
{
   uiTheme(1);
   uiBegin("Paint");

   // the menus: each line is a widget, with its function and its key
   int file = uiMenu("File");
   int fileNew = uiMenuItem(file, "New");
   int fileOpen = uiMenuItem(file, "Open...");
   int fileSave = uiMenuItem(file, "Save...");
   int fileQuit = uiMenuItem(file, "Quit");
   int help = uiMenu("Help");
   int about = uiMenuItem(help, "About...");
   uiOnPress(fileNew, onNew);
   uiOnPress(fileOpen, onOpen);
   uiOnPress(fileSave, onSave);
   uiOnPress(fileQuit, onQuit);
   uiOnPress(about, onAbout);
   uiKey(fileQuit, 'q');

   // the lists, at the top of the panel (the menus are in the frame)
   int w = uiWidth();
   int h = uiHeight();
   int top = uiTop() - 6;
   int third = (w - 12) / 3;
   shape = uiDropdown(0, top, third, 28, "Pen|Line|Box|Oval|Full box|Full oval");
   size = uiDropdown(third + 6, top, third, 28, "1 px|2 px|4 px|8 px|12 px");
   colour = uiDropdown(third * 2 + 12, top, w - third * 2 - 12, 28, "Black|Red|Green|Blue|Yellow|Orange|Purple|White");
   size.value = 1;
   uiOnPress(size, onPen);
   uiOnPress(colour, onPen);
   setPen();

   // the picture: the rest of the screen
   canvas = uiCanvas(0, top + 34, w, h - top - 38);
   if (canvas < 0)
   {
      uiMessage("Paint", "Not enough memory for the picture.", "OK");
      return 1;
   }
   uiOnPress(canvas, onCanvas);

   uiRun();
   return 0;
}
)EOF";

void setup()
{
  Serial.begin(115200);
  boardBegin();
  {
    auto cfg = lcd._touch_instance.config();
    cfg.i2c_addr = 0x5D;
    lcd._touch_instance.config(cfg);
  }
  xTaskCreatePinnedToCore(lcdInitTask, "lcdInit", 4096, xTaskGetCurrentTaskHandle(), 5, NULL, 0);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  int32_t tx, ty;
  touchReady = lcd.touch() != NULL;
  (void)lcd.getTouch(&tx, &ty);
  printf("touch: %s\n", touchReady ? "ready" : "none");

  // the drawings' files: formatted the first time
  filesReady = FFat.begin(true);
  printf("FFat: %s\n", filesReady ? "mounted" : "not mounted");

  // the USB keyboard
  hid_keyboard_print_char = keyPressed;
  app_main_keyboard();

  // the ui library on this screen, in the console look, then the script
  scriptSetUiPort(&port);
  registerUiBuiltins();
  static ScriptExecutable exec = parseScript(script);
  if (!exec.isExeExists())
  {
    printf("the script does not compile\n");
    return;
  }
  printf("paint: %u bytes of code\n", (unsigned)exec.exe.binary_size);
  paint = &exec;
  xTaskCreatePinnedToCore(paintTask, "paint", 16384, NULL, 1, NULL, 1);
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
