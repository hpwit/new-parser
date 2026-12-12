// Touch5.h: the MaTouch 5" touch panel as a keyboard. A small task on core 0
// reads the GT911 (up to 5 fingers) every 20 ms and hands the keyboard
// library the presses and releases a USB keyboard would send
// (key_event_callback() of keyboard.h, with HID key codes): the sketch's
// print_char() and release_char() see the same keys either way, and a USB
// keyboard still works alongside.
//
// The panel (800x480) as a game pad; a corner, when it has a key, comes
// before the band it is in:
//
//   +---------+--------------------------+---------+
//   | corner  |                          | corner  |
//   | TL      |           up             | TR      |
//   +---------+                          +---------+
//   |         |--------------------------|         |
//   |  left   |    A      |      B       |  right  |
//   |         |--------------------------|         |
//   +---------+          down            +---------+
//   | corner  |                          | corner  |
//   | BL      |                          | BR      |
//   +---------+--------------------------+---------+
//      0-199         200-599                600-799
//   up: y < 160, A and B: 160 <= y < 320, down: y >= 320; corners 120 x 100
//
// touchKeysBegin(lcd, a, b, tl, tr, bl, br): the HID codes of A, B and the
// four corners (0: none; the corner is then part of its band).
// Included after keyboard.h (its key_event_callback() and HID codes) and
// after the sketch's LGFX class.

struct TouchZone
{
  int16_t x0, y0, x1, y1;
  uint8_t key;
};

static TouchZone touchZones[10];
static int touchZoneCount = 0;
static LGFX *touchLcd = NULL;

static void touchKeysTask(void *)
{
  uint32_t down = 0;
  for (;;)
  {
    lgfx::touch_point_t tp[5];
    int n = touchLcd->getTouch(tp, 5);
    uint32_t now = 0;
    for (int i = 0; i < n; i++)
      for (int z = 0; z < touchZoneCount; z++)
      {
        const TouchZone &t = touchZones[z];
        if (tp[i].x >= t.x0 && tp[i].x < t.x1 && tp[i].y >= t.y0 && tp[i].y < t.y1)
        {
          now |= 1u << z;
          break;
        }
      }
    for (int z = 0; z < touchZoneCount; z++)
    {
      uint32_t bit = 1u << z;
      if ((now ^ down) & bit)
      {
        key_event_t ev;
        ev.modifier = 0;
        ev.key_code = touchZones[z].key;
        ev.state = (now & bit) ? key_event_t::KEY_STATE_PRESSED : key_event_t::KEY_STATE_RELEASED;
        key_event_callback(&ev);
      }
    }
    down = now;
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

static void touchZone(int x0, int y0, int x1, int y1, uint8_t key)
{
  if (key == 0 || touchZoneCount >= 10)
    return;
  touchZones[touchZoneCount++] = {(int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1, key};
}

static void touchKeysBegin(LGFX &lcd, uint8_t a, uint8_t b, uint8_t tl, uint8_t tr, uint8_t bl, uint8_t br)
{
  touchLcd = &lcd;
  touchZoneCount = 0;
  // the corners first: they win over the bands they are in
  touchZone(0, 0, 120, 100, tl);
  touchZone(680, 0, 800, 100, tr);
  touchZone(0, 380, 120, 480, bl);
  touchZone(680, 380, 800, 480, br);
  touchZone(0, 0, 200, 480, HID_KEY_LEFT);
  touchZone(600, 0, 800, 480, HID_KEY_RIGHT);
  touchZone(200, 0, 600, 160, HID_KEY_UP);
  touchZone(200, 320, 600, 480, HID_KEY_DOWN);
  touchZone(200, 160, 400, 320, a);
  touchZone(400, 160, 600, 320, b);
  xTaskCreatePinnedToCore(touchKeysTask, "touchKeys", 4096, NULL, 3, NULL, 0);
}
