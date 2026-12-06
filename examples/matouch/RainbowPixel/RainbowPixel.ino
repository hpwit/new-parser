// The classical rainbow, one pixel at a time, on the 800x480 RGB panel: every
// pixel is hsv2(x + y + i, 255, 255), and i goes up by 1 each frame (the
// SolarOS manual's example, at the panel's full resolution).
// examples/matouch/ShaderRainbow draws the same picture with a shader, 8
// pixels at a time.
//
// Every 100 frames it prints how long a frame's 384000 pixels take:
//   BENCH pixel by pixel: ... us a frame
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

// HSV -> RGB565 byte swapped like LovyanGFX's frame buffer (SolarOS's hsv2())
static uint16_t hsv16(uint8_t h, uint8_t s, uint8_t v) {
  CRGB d = CHSV(h, s, v);
  uint16_t j = lcd.color565(d.red, d.green, d.blue);
  return ((j & 0xff) << 8) | ((j & 0xFF00) >> 8);
}

char rainbow[] = R"EOF(
int main()
{
   uint32_t spent = 0;
   int i = 0;
   while (true)
   {
      uint32_t t0 = micros();
      for (int y = 0; y < height; y++)
      {
         for (int x = 0; x < width; x++)
         {
            led16[y * 800 + x] = hsv2(x + y + i, 255, 255);
         }
      }
      spent = spent + (micros() - t0);
      show16();
      i = i + 1;
      if (i % 100 == 0)
      {
         printfln("BENCH pixel by pixel: %d us a frame", spent / 100);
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
  printf("RainbowPixel: %u bytes of code\n", (unsigned)exec.exe.binary_size);
  exec.execute("main");
  exec.free();
}

void loop() {
  delay(1000);
}
