// On the Makerfabs MaTouch ESP32-S3 Parallel TFT with Touch 5.0" V2.0: the
// sketch of examples/matouch/FarLantern with this board's panel (Matouch5.h) and
// its touch panel as keys (Touch5.h: left and right bands the arrows, the
// middle's top and bottom up and down, its centre two keys, the corners
// more): A Space (fire), B Enter, top-left Escape, top-right M (chart), bottom-left J (jump), bottom-right C (cruise). A USB keyboard works too.
// Board: ESP32S3 Dev Module, PSRAM "OPI PSRAM", Flash Size 16MB.
//
// Far Lantern, a space trader for the MaTouch ESP32-S3 7" (800x480): fly a
// small ship between the stations of forty systems, buy low and sell high,
// carry parcels, hunt pirates or run from them, fit a better ship. All of it
// is one ESPLiveScript2 script (tools/farlantern.sc). The script renders
// 400x240 straight into the panel's frame buffer, shown full screen at pixel
// size 2 or in a window in the middle at pixel size 1; present() only swaps
// the buffers.
// The sketch's side is GT 32's (CitySandbox): the same seven bindings, with
// more keys. On the title screen up/down choose full screen or the window,
// Enter starts. In flight: arrows (or Z Q S D) turn the ship, A and W speed
// up and slow down, Space fires, C held is the cruise drive, J jumps to the
// system chosen on the chart (M), V changes the view, Escape goes back to
// the title screen. At a station and on the chart: arrows, Enter, Escape.
//
// The art (colours, models, planets, the font, every word) is lantern_wad.h,
// written by tools/mkwad.py; the script's copy below by tools/embed.py.
//
// Built with RUN_TOUR=1, the first 300 frames are a scripted tour on a
// simulated clock (50 ms a frame): 40 frames of title (the window, then full
// screen again), then the flight in to the home station, the chart on the
// way, the dock, the market and the shipyard, printing a checksum of every
// 10th frame: the same as the script compiled as C on a computer
// (tools/check_ref.py). Then the real clock and the keyboard.
// Every 100 frames: frames per second, script and present() times.
#include "Matouch5.h"
#include "keyboard.h"
#include "Touch5.h"
#include "script_executable.h"
#include "binding.h"
#include "lantern_wad.h"

SET_LOOP_TASK_STACK_SIZE(32 * 1024);

LGFX lcd;
uint16_t *frame_buffer;
// The script draws straight into the panel's two frame buffers (800x480,
// RGB565 with its bytes swapped): fb is the lower of the two, and each frame
// frameOffset() tells the script where the buffer being drawn starts.
static uint16_t *fb = NULL;

// --- the keyboard (as in the MaTouch games): the arrows as z q s d ---
static volatile uint8_t keyIsDown[128];

static uint8_t keyLetter(key_return k) {
  if (k.key_code == HID_KEY_UP)
    return 'z';
  if (k.key_code == HID_KEY_LEFT)
    return 'q';
  if (k.key_code == HID_KEY_DOWN)
    return 's';
  if (k.key_code == HID_KEY_RIGHT)
    return 'd';
  if (k.key_code == HID_KEY_ESC)
    return 27;
  if (k.key_code == HID_KEY_ENTER)
    return 13;
  return tolower(k.key_char) & 127;
}

void print_char(key_return k) {
  keyIsDown[keyLetter(k)] = 1;
}

void release_char(key_return k) {
  keyIsDown[keyLetter(k)] = 0;
}

// --- the scripted tour (only when built with RUN_TOUR=1), then real time ---
// arduino-cli compile --build-property compiler.cpp.extra_flags=-DRUN_TOUR=1 ...
#ifndef RUN_TOUR
#define RUN_TOUR 0
#endif
#define TOUR_FRAMES (RUN_TOUR ? 300 : 0)
static int frameNo = 0;
static uint32_t realStart = 0;

int scriptMillis() {
  if (frameNo < TOUR_FRAMES)
    return frameNo * 50;
  return TOUR_FRAMES * 50 + (int)(millis() - realStart);
}

// the scripted tour: in to the dock at full speed, a shot, the view from
// behind, the chart, then the market and the shipyard
static int tourKey(int f, int key) {
  // 40 frames of title: the window, full screen again, then Enter pressed and let go
  if (f < 40) return (key == 4 && f == 10) || (key == 3 && f == 20) || (key == 6 && (f == 38 || f == 39));
  f -= 40;
  switch (key) {
  case 9: return f < 45;
  case 8: return f >= 16 && f < 26;
  case 7: return f == 50 || f == 80;
  case 13: return f == 100 || f == 124;
  case 2: return f == 106 || (f >= 227 && f < 232);
  case 4: return f == 112 || f == 217 || f == 221 || f == 241;
  case 6: return f == 118 || f == 213 || f == 245 || f == 251;
  case 5: return f == 237;
  case 1: return f == 234;
  }
  return 0;
}

// KEY_LEFT 1, KEY_RIGHT 2, KEY_UP 3, KEY_DOWN 4, KEY_QUIT 5, KEY_ENTER 6,
// KEY_VIEW 7, KEY_FIRE 8, KEY_FAST 9, KEY_SLOW 10, KEY_CRUISE 11,
// KEY_JUMP 12, KEY_MAP 13
int scriptKeyDown(int key) {
  if (frameNo < TOUR_FRAMES)
    return tourKey(frameNo, key);
  switch (key) {
  case 1: return keyIsDown['q'];
  case 2: return keyIsDown['d'];
  case 3: return keyIsDown['z'];
  case 4: return keyIsDown['s'];
  case 5: return keyIsDown[27];
  case 6: return keyIsDown[13] | keyIsDown['e'];
  case 7: return keyIsDown['v'];
  case 8: return keyIsDown[' '];
  case 9: return keyIsDown['a'];
  case 10: return keyIsDown['w'];
  case 11: return keyIsDown['c'];
  case 12: return keyIsDown['j'];
  case 13: return keyIsDown['m'];
  }
  return 0;
}

int scriptWadLoad(uint8_t *dst, int maxlen) {
  int n = sizeof(lanternWad) < (size_t)maxlen ? sizeof(lanternWad) : maxlen;
  memcpy(dst, lanternWad, n);
  return n;
}

// Full screen (pixel size 2) or a 400x240 window in the middle of the
// 800x480 panel (pixel size 1), as the script's title screen chooses.
static int windowed = 0, backdrops = 0;

void scriptSetWindow(int on) {
  windowed = on != 0;
  lcd._bus_instance.pixel_size = windowed ? 1 : 2;
  backdrops = 2;  // both frame buffers need the new surroundings
}

// RGB565 with its two bytes swapped, as the panel wants it
static inline uint16_t rgb565(int r, int g, int b) {
  uint16_t v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
  return (v << 8) | (v >> 8);
}

// Around the window: deep blue fading to black, an amber frame and a pale one.
static void paintBackdrop() {
  for (int y = 0; y < 480; y++) {
    uint16_t c = windowed ? rgb565(10 - y / 48, 14 - y / 35, 40 - y / 12) : 0;
    uint16_t *row = frame_buffer + y * 800;
    for (int x = 0; x < 800; x++)
      row[x] = c;
  }
  if (!windowed)
    return;
  const int frames[2][2] = {{3, 0}, {7, 1}};
  for (int f = 0; f < 2; f++) {
    int d = frames[f][0];
    uint16_t c = frames[f][1] ? rgb565(214, 216, 222) : rgb565(255, 190, 60);
    for (int t = 0; t < 2; t++) {
      for (int x = 200 - d - t; x < 600 + d + t; x++) {
        frame_buffer[(120 - d - t) * 800 + x] = c;
        frame_buffer[(359 + d + t) * 800 + x] = c;
      }
      for (int y = 120 - d - t; y < 360 + d + t; y++) {
        frame_buffer[y * 800 + 200 - d - t] = c;
        frame_buffer[y * 800 + 599 + d + t] = c;
      }
    }
  }
}

static uint32_t workStart = 0, workSum = 0, presentSum = 0, statFrames = 0, statStart = 0;

// The picture's place in fb: the buffer being drawn, its top left corner
// (shown at pixel size 2) or its middle (the window, at pixel size 1).
int scriptFrameOffset() {
  return (int)((uint16_t *)lcd._bus_instance._frame_buffer - fb) + (windowed ? 120 * 800 + 200 : 0);
}

void scriptPresent() {
  uint32_t t0 = micros();
  if (workStart != 0)
    workSum += t0 - workStart;
  if (frameNo < TOUR_FRAMES && frameNo % 10 == 9) {
    // the picture's 240 rows of 400 pixels, as the panel holds them
    uint32_t h = 2166136261u;
    const uint16_t *pic = fb + scriptFrameOffset();
    for (int y = 0; y < 240; y++) {
      const uint8_t *b = (const uint8_t *)(pic + y * 800);
      for (int i = 0; i < 800; i++)
        h = (h ^ b[i]) * 16777619u;
    }
    printf("FRAME %d checksum %08lx\n", frameNo, (unsigned long)h);
  }
  // the frame is already in the buffer: show it, the other one is next
  lcd._bus_instance.show();
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;
  lcd._panel_instance.resetWriteBuffer();
  if (backdrops > 0) {
    paintBackdrop();
    backdrops--;
  }
  frameNo++;
  if (frameNo == TOUR_FRAMES) {
    realStart = millis();
    printf("tour done: arrows (or Z Q S D), A and W the speed, Space fires, C the cruise drive, J jumps, M the chart, V the view, Escape the title screen\n");
  }
  uint32_t t1 = micros();
  presentSum += t1 - t0;
  if (++statFrames == 100) {
    printf("%.1f fps: script %.1f ms, present %.1f ms a frame\n", 100000000.0f / (t1 - statStart),
           workSum / 100000.0f, presentSum / 100000.0f);
    statFrames = 0;
    workSum = 0;
    presentSum = 0;
    statStart = t1;
  }
  workStart = micros();
}

char farlantern[] = R"EOF(// ============================================================
// FAR LANTERN
// A space trader for the MaTouch ESP32-S3 7": fly a small ship between the
// stations of forty systems, buy low and sell high, carry parcels, hunt
// pirates or run from them, fit a better ship. 400x240 RGB565, drawn straight
// into the panel's frame buffer by this one ESPLiveScript2 script.
//
// How it draws (as Tramway and GT 32 do): nearest first, each pixel written
// once, under a mask of the pixels already covered. Ships and the station
// are models of flat polygons read from the art file, each with the order to
// draw its faces in from 54 directions, so nothing inside a model is sorted
// while the game runs; the models themselves go nearest first. Behind them
// come the planet (a picture, scaled), the sun, the stars, then black.
//
// Language subset, as in GT 32: int / uint8_t / uint16_t globals and arrays,
// define with one numeric token, if / else / for / while, functions defined
// before use, at most 6 parameters. No struct, switch, ternary, macro, float,
// break, continue or local arrays. Signed values are divided, never shifted.
// && and || are not used.
//
// Units: places in space are in 256ths of a metre, with the station at the
// origin; what is drawn is in 16ths of a metre from the camera; a model's
// corners are in 64ths of a metre. Sines are 2.12 (4096 = 1.0), angles are
// 0..1023 for a full turn. Speeds are per tick: 30 ticks a second.
// ============================================================

// ===== BINDINGS: the same seven as GT 32's =====
external uint16_t fb[384000];                     // the panel's frame buffers (800 wide), drawn straight into
external int frameOffset();                        // where pixel (0, 0) of this frame goes in fb
external void present();                          // show the frame
external int millis();                            // milliseconds since boot
external int keyDown(int key);                    // 1 while the key is held
external int wadLoad(uint8_t *dst, int maxlen);   // reads lantern.wad, returns its byte count
external void setWindow(int on);                  // 1: a 400x240 window, 0: full screen

// ===== 1. CONSTANTS =====
#define SCR_W 400
// the panel's rows are 800 pixels apart; its colours are RGB565 with the two bytes swapped
#define FB_W 800
#define SCR_H 240
// in flight the dashboard takes the rows below VIEW_H
#define VIEW_H 184
#define FOCAL 250
#define NEAR_Z 32
#define TICK_MS 33
#define WAD_MAX 196608
#define HIDE 255
// --- keys ---
#define KEY_LEFT 1
#define KEY_RIGHT 2
#define KEY_UP 3
#define KEY_DOWN 4
#define KEY_QUIT 5
#define KEY_ENTER 6
#define KEY_VIEW 7
#define KEY_FIRE 8
#define KEY_FAST 9
#define KEY_SLOW 10
#define KEY_CRUISE 11
#define KEY_JUMP 12
#define KEY_MAP 13
// --- colours, models and pictures of the art file (tools/ids.txt) ---
#define C_HULL 0
#define C_HULL2 1
#define C_DARK 2
#define C_STRIPE 3
#define C_GLASS 4
#define C_JET 5
#define C_JETO 6
#define C_RED 7
#define C_RED2 8
#define C_PIRK 9
#define C_GOLD 10
#define C_YELLOW 11
#define C_TEAL 12
#define C_RUST 13
#define C_CREAM 14
#define C_BLUE 15
#define C_SLOT 16
#define C_LAMPG 17
#define C_LAMPR 18
#define C_WINDOW 19
#define C_WINOFF 20
#define C_SOLAR 21
#define C_ROCK1 22
#define C_ROCK2 23
#define C_ROCK3 24
#define C_CAN 25
#define C_PATROL 26
#define C_PATROL2 27
#define C_GREEN 28
#define C_VIOLET 29
#define C_BOOM1 30
#define C_BOOM2 31
#define C_BOOM3 32
#define C_BLACK 33
#define NCOL 34
#define M_KESTREL 0
#define M_DART 2
#define M_HAULER 4
#define M_STATION 6
#define M_ROCK_A 8
#define M_ROCK_B 9
#define M_CAN 10
#define P_BLUE 0
#define P_DESERT 1
#define P_ICE 2
#define P_GAS 3
#define P_RINGED 4
// corners in all: 764 (largest model 228), faces in all: 613 (largest 142)
// --- the game's words (tools/texts.txt, a line each) ---
#define TX_GOOD0 0
#define TX_GOOD1 1
#define TX_GOOD2 2
#define TX_GOOD3 3
#define TX_GOOD4 4
#define TX_GOOD5 5
#define TX_GOOD6 6
#define TX_GOOD7 7
#define TX_GOOD8 8
#define TX_GOOD9 9
#define TX_TYPE0 10
#define TX_TYPE1 11
#define TX_TYPE2 12
#define TX_TYPE3 13
#define TX_LAW0 14
#define TX_LAW1 15
#define TX_LAW2 16
#define TX_MENU0 17
#define TX_MENU1 18
#define TX_MENU2 19
#define TX_MENU3 20
#define TX_MENU4 21
#define TX_MENU5 22
#define TX_YARD0 23
#define TX_YARD1 24
#define TX_YARD2 25
#define TX_YARD3 26
#define TX_YARD4 27
#define TX_RANK0 28
#define TX_RANK1 29
#define TX_RANK2 30
#define TX_RANK3 31
#define TX_RANK4 32
#define TX_SHIPN0 33
#define TX_SHIPN1 34
#define TX_SHIPN2 35
#define TX_SHIPN3 36
#define TX_SHIPN4 37
#define TX_SHIPN5 38
#define TX_DASH0 39
#define TX_DASH1 40
#define TX_DASH2 41
#define TX_DASH3 42
#define TX_YDESC0 43
#define TX_YDESC1 44
#define TX_YDESC2 45
#define TX_YDESC3 46
#define TX_YDESC4 47
#define TX_SHIP_LOST 48
#define TX_PIRATE_DOWN_BOUNTY 49
#define TX_THE_RED_FINCH_IS_DOWN_PAID 50
#define TX_YOU_FIRED_ON_A_LAWFUL_SHIP 51
#define TX_PIRATES 52
#define TX_LASER_TOO_HOT 53
#define TX_NO_DESTINATION_CHOOSE_ONE 54
#define TX_NOT_ENOUGH_FUEL_FOR_THAT_J 55
#define TX_TOO_CLOSE_TO_THE_STATION_T 56
#define TX_CRUISE_DRIVE_HELD_TOO_NEAR 57
#define TX_TOO_FAR_OUT_TURN_BACK_TO_T 58
#define TX_TOO_CLOSE_TO_THE_PLANET 59
#define TX_SCOOPED_A_TONNE_OF 60
#define TX_THE_HOLD_IS_FULL 61
#define TX_KM 62
#define TX_M 63
#define TX_THE_DOCK_IS_ON_THE_FAR_SID 64
#define TX_LINE_UP_ON_THE_MARK_THEN_F 65
#define TX_DOCKING_CLEARED_STRAIGHT_I 66
#define TX_JUMP_J 67
#define TX_LY 68
#define TX_CRUISE_DRIVE 69
#define TX_JUMP_IN 70
#define TX_CR 71
#define TX_SPEED 72
#define TX_HEAT 73
#define TX_CARGO 74
#define TX_T 75
#define TX_CASH 76
#define TX_JUMP_TO 77
#define TX_NO_JOB_IN_HAND 78
#define TX_JOB_A_PARCEL_FOR 79
#define TX_BY_DAY 80
#define TX_JOB_FIND_THE_RED_FINCH_AT 81
#define TX_JOB 82
#define TX_T_OF 83
#define TX_FOR 84
#define TX_FINED_FOR_FIRING_ON_LAWFUL 85
#define TX_PARCEL_DELIVERED_PAID 86
#define TX_THE_PARCEL_CAME_LATE_NO_PA 87
#define TX_CARGO_DELIVERED_PAID 88
#define TX_YOUR_JOB_RAN_OUT_OF_TIME 89
#define TX_LAUNCHED 90
#define TX_RESCUED_AND_REFITTED_THE_C 91
#define TX_ARRIVED_AT 92
#define TX_WELCOME_PILOT_FLY_INTO_THE 93
#define TX_NOT_ENOUGH_CASH 94
#define TX_STATION 95
#define TX_DAY 96
#define TX_HOLD 97
#define TX_KESTREL_MK_II 98
#define TX_DOCKED 99
#define TX_S 100
#define TX_UP_DOWN_CHOOSE_ENTER_GO_ES 101
#define TX_GOODS 102
#define TX_PRICE 103
#define TX_STOCK 104
#define TX_DEAR_HERE_SELL 105
#define TX_CHEAP_HERE_BUY 106
#define TX_UP_DOWN_CHOOSE_RIGHT_BUY_L 107
#define TX_NO_NEED 108
#define TX_FITTED 109
#define TX_HULL 110
#define TX_UP_DOWN_CHOOSE_ENTER_BUY_E 111
#define TX_NOTHING_MORE_ON_THIS_BOARD 112
#define TX_A_PARCEL_FOR 113
#define TX_S_2 114
#define TX_PIRATE_HUNT_THE_RED_FINCH 115
#define TX_WANTED_HERE 116
#define TX_PAYS 117
#define TX_CR_WITHIN 118
#define TX_DAYS 119
#define TX_DROP_THE_JOB_IN_HAND 120
#define TX_ONE_JOB_AT_A_TIME 121
#define TX_UP_DOWN_CHOOSE_ENTER_TAKE 122
#define TX_PILOT_S_RATING 123
#define TX_WORTH 124
#define TX_CR_A_MAGNATE_25000 125
#define TX_PIRATES_DOWN 126
#define TX_LASER 127
#define TX_BEAM 128
#define TX_PULSE 129
#define TX_SHIELDS 130
#define TX_BOOSTED 131
#define TX_STANDARD 132
#define TX_HULL_2 133
#define TX_HOME_PORT 134
#define TX_ESC_BACK 135
#define TX_DISTANCE 136
#define TX_ENOUGH 137
#define TX_TOO_FAR 138
#define TX_YOU_ARE_HERE 139
#define TX_PEOPLE 140
#define TX_BN 141
#define TX_LAW 142
#define TX_PAYS_WELL_FOR 143
#define TX_SELLS_CHEAP 144
#define TX_COURSE_SET 145
#define TX_CHART_THE_LANTERN_REACH 146
#define TX_ARROWS_CHOOSE_ENTER_SET_CO 147
#define TX_FAR_LANTERN 148
#define TX_TRADE_HAUL_FIGHT 149
#define TX_FULL_SCREEN 150
#define TX_WINDOW 151
#define TX_ENTER_BACK_TO_THE_SHIP 152
#define TX_ENTER_START 153
#define TX_ARROWS_FLY_A_W_SPEED_SPACE 154

// ===== 2. TABLES AND ASSETS (filled from the art file) =====
uint8_t wad[196608];
int sinT[1024];
uint16_t pal[200];      // colours x 5 shades
uint16_t picPal[256];   // the planets' colours
uint8_t font[448];      // 5x7 characters 32..95
uint8_t recol[64];      // colour substitutions for the next model; HIDE leaves a face out
int txO = 0;            // the TEXT lump
int txN = 0;
int picW[8];
int picH[8];
int picR[8];            // the disc's radius in the picture
int picO[8];

int polyCount = 0;
int seed = 20261211;

// Pseudo random 0..n-1. Two draws for one call's arguments are made one
// statement each, the right one first: LiveScript evaluates arguments right
// to left, and a C compiler in either order, so tools/check_ref.py gives the
// board's pictures with any of them.
int rnd(int n) {
  int r;
  seed = seed * 1103515245 + 12345;
  r = (seed >> 16) & 32767;
  return r % n;
}

// Stateless hash 0..32767 of two integers.
int hash2(int a, int b) {
  int v;
  v = a * 7919 + b * 104729 + 12345;
  v = v * 1103515245 + 12345;
  return (v >> 16) & 32767;
}

int hash3(int a, int b, int c) {
  return hash2(hash2(a, b), c);
}

int iabs(int v) {
  if (v < 0) return 0 - v;
  return v;
}

// The whole part of the square root of n (n below a thousand million).
int isqrt(int n) {
  int r;
  int b;
  int t;
  r = 0;
  b = 16384;
  while (b > 0) {
    t = r + b;
    if (t * t <= n) r = t;
    b = b / 2;
  }
  return r;
}

// The length of (dx, dy, dz), any size.
int dist3(int dx, int dy, int dz) {
  int s;
  dx = iabs(dx);
  dy = iabs(dy);
  dz = iabs(dz);
  s = 1;
  while (dx + dy + dz > 30000) {
    dx = dx / 2;
    dy = dy / 2;
    dz = dz / 2;
    s = s * 2;
  }
  return isqrt(dx * dx + dy * dy + dz * dz) * s;
}

// A colour as the panel wants it: RGB565, its two bytes swapped.
int rgb(int r, int g, int b) {
  int v;
  v = (r / 8) * 2048 + (g / 4) * 32 + b / 8;
  return (v & 255) * 256 + v / 256;
}

// Unsigned 16-bit little-endian read from the art file.
int rd16(int o) {
  int v;
  v = wad[o];
  v = v + wad[o + 1] * 256;
  return v;
}

int rd32(int o) {
  return rd16(o) + rd16(o + 2) * 65536;
}

int rds16(int o) {
  int v;
  v = rd16(o);
  if (v >= 32768) v = v - 65536;
  return v;
}

// Offset of the lump whose name starts with the four given characters, 0 if absent.
int findLump(int a, int b, int c, int d) {
  int n;
  int o;
  int r;
  n = rd16(4);
  r = 0;
  for (int i = 0; i < n; i++) {
    o = 8 + i * 16;
    if (wad[o] == a) {
      if (wad[o + 1] == b) {
        if (wad[o + 2] == c) {
          if (wad[o + 3] == d) r = rd32(o + 8);
        }
      }
    }
  }
  return r;
}

// --- the models ---
// A model: its corners (x y z, 64ths of a metre), its faces (24 bytes each in
// the art file: corner count, colour, a spare byte, the normal, then the
// corners' numbers, copied to mfv), then 54 orders, one byte a face: 6 sides
// of a cube round the model x 3 x 3.
int mvx[800];
int mvy[800];
int mvz[800];
uint16_t mfv[5200];
int mVB[16];      // first corner
int mNV[16];
int mNF[16];
int mFB[16];      // first face in mfv
int mFO[16];      // the faces' records in wad
int mOO[16];      // the orders in wad
int meshN = 0;

// Reads every model of the MESH lump at o. Returns 1 when they fit.
int loadMeshes(int o) {
  int n;
  int q;
  int nv;
  int nf;
  int vb;
  int fbs;
  int ok;
  n = rd16(o);
  if (n > 16) return 0;
  vb = 0;
  fbs = 0;
  ok = 1;
  for (int m = 0; m < n; m++) {
    q = o + rd32(o + 2 + m * 4);
    nv = rd16(q);
    nf = rd16(q + 2);
    if (vb + nv > 800) ok = 0;
    if (fbs + nf > 650) ok = 0;
    if (nv > 256) ok = 0;
    if (ok == 1) {
      mVB[m] = vb;
      mNV[m] = nv;
      mNF[m] = nf;
      mFB[m] = fbs;
      q = q + 8;
      for (int i = 0; i < nv; i++) {
        mvx[vb + i] = rds16(q);
        mvy[vb + i] = rds16(q + 2);
        mvz[vb + i] = rds16(q + 4);
        q = q + 6;
      }
      mFO[m] = q;
      for (int i = 0; i < nf; i++) {
        for (int k = 0; k < 8; k++) mfv[(fbs + i) * 8 + k] = rd16(q + 8 + k * 2);
        q = q + 24;
      }
      mOO[m] = q;
      vb = vb + nv;
      fbs = fbs + nf;
    }
  }
  meshN = n;
  return ok;
}

// Loads the colours, the tables, the words, the models and the pictures. Returns 1 on success.
int loadAssets() {
  int n;
  int o;
  int v;
  n = wadLoad(wad, WAD_MAX);
  if (n < 24) return 0;
  if (wad[0] != 67) return 0;
  if (wad[1] != 87) return 0;
  o = findLump(67, 79, 76, 82);
  if (o == 0) return 0;
  for (int i = 0; i < NCOL * 5; i++) pal[i] = rgb(wad[o + i * 3], wad[o + i * 3 + 1], wad[o + i * 3 + 2]);
  o = findLump(83, 73, 78, 84);
  if (o == 0) return 0;
  for (int i = 0; i < 1024; i++) {
    v = rd16(o + i * 2);
    if (v >= 32768) v = v - 65536;
    sinT[i] = v;
  }
  o = findLump(70, 79, 78, 84);
  if (o == 0) return 0;
  for (int i = 0; i < 448; i++) font[i] = wad[o + i];
  o = findLump(84, 69, 88, 84);
  if (o == 0) return 0;
  txN = rd16(o);
  txO = o + 2;
  o = findLump(77, 69, 83, 72);
  if (o == 0) return 0;
  if (loadMeshes(o) == 0) return 0;
  o = findLump(80, 65, 76, 80);
  if (o == 0) return 0;
  for (int i = 0; i < 256; i++) picPal[i] = rgb(wad[o + i * 3], wad[o + i * 3 + 1], wad[o + i * 3 + 2]);
  o = findLump(80, 73, 67, 83);
  if (o == 0) return 0;
  n = rd16(o);
  if (n > 8) n = 8;
  for (int i = 0; i < n; i++) {
    picW[i] = rd16(o + 2 + i * 10);
    picH[i] = rd16(o + 4 + i * 10);
    picR[i] = rd16(o + 6 + i * 10);
    picO[i] = o + rd32(o + 8 + i * 10);
  }
  for (int i = 0; i < 64; i++) recol[i] = i;
  return 1;
}

// ===== 3. THE RENDERER =====
// --- the camera: where it is (256ths of a metre) and its three axes (2.12) ---
int camX = 0;
int camY = 0;
int camZ = 0;
int cRx = 4096;
int cRy = 0;
int cRz = 0;
int cUx = 0;
int cUy = 4096;
int cUz = 0;
int cFx = 0;
int cFy = 0;
int cFz = 4096;
// the middle of the view on the screen, and the row the view stops at
int vcx = 200;
int vcy = 92;
int clipH = 184;
// the axes axes() and rollAxes() work out: right, up, forward
int aRx = 4096;
int aRy = 0;
int aRz = 0;
int aUx = 0;
int aUy = 4096;
int aUz = 0;
int aFx = 0;
int aFy = 0;
int aFz = 4096;

// The axes of something heading yaw (from +z toward +x), its nose up by pitch.
void axes(int yaw, int pitch) {
  int sy;
  int cy;
  int sp;
  int cp;
  sy = sinT[yaw & 1023];
  cy = sinT[(yaw + 256) & 1023];
  sp = sinT[pitch & 1023];
  cp = sinT[(pitch + 256) & 1023];
  aRx = cy;
  aRy = 0;
  aRz = 0 - sy;
  aFx = (sy * cp) / 4096;
  aFy = sp;
  aFz = (cy * cp) / 4096;
  aUx = 0 - (sy * sp) / 4096;
  aUy = cp;
  aUz = 0 - (cy * sp) / 4096;
}

// Rolls those axes about their forward one.
void rollAxes(int roll) {
  int s;
  int c;
  int x;
  int y;
  int z;
  s = sinT[roll & 1023];
  c = sinT[(roll + 256) & 1023];
  x = (aRx * c + aUx * s) / 4096;
  y = (aRy * c + aUy * s) / 4096;
  z = (aRz * c + aUz * s) / 4096;
  aUx = (aUx * c - aRx * s) / 4096;
  aUy = (aUy * c - aRy * s) / 4096;
  aUz = (aUz * c - aRz * s) / 4096;
  aRx = x;
  aRy = y;
  aRz = z;
}

void camFromAxes() {
  cRx = aRx;
  cRy = aRy;
  cRz = aRz;
  cUx = aUx;
  cUy = aUy;
  cUz = aUz;
  cFx = aFx;
  cFy = aFy;
  cFz = aFz;
}

// A place in space against the camera: rX.. from the camera in 16ths of a
// metre, ocX.. the same in the camera's own axes (x right, y up, z forward).
int rX = 0;
int rY = 0;
int rZ = 0;
int ocX = 0;
int ocY = 0;
int ocZ = 0;

void toCam(int x, int y, int z) {
  int a;
  int b;
  int c;
  rX = (x - camX) / 16;
  rY = (y - camY) / 16;
  rZ = (z - camZ) / 16;
  if (iabs(rX) + iabs(rY) + iabs(rZ) < 400000) {
    ocX = (rX * cRx + rY * cRy + rZ * cRz) / 4096;
    ocY = (rX * cUx + rY * cUy + rZ * cUz) / 4096;
    ocZ = (rX * cFx + rY * cFy + rZ * cFz) / 4096;
  } else {
    // far away: whole metres keep the products in range
    a = rX / 64;
    b = rY / 64;
    c = rZ / 64;
    ocX = (a * cRx + b * cRy + c * cRz) / 64;
    ocY = (a * cUx + b * cUy + c * cUz) / 64;
    ocZ = (a * cFx + b * cFy + c * cFz) / 64;
  }
}

// Where ocX.. falls on the screen, in sX sY. Returns 0 when it is behind the camera.
int sX = 0;
int sY = 0;

int project() {
  int x;
  int y;
  int z;
  if (ocZ < NEAR_Z) return 0;
  x = ocX;
  y = ocY;
  z = ocZ;
  while (iabs(x) + iabs(y) > 4000000) {
    x = x / 16;
    y = y / 16;
    z = z / 16;
  }
  if (z < 1) z = 1;
  sX = vcx + (x * FOCAL) / z;
  sY = vcy - (y * FOCAL) / z;
  return 1;
}

// --- one bit a pixel: set once the pixel is drawn. Everything goes nearest
// first, so the picture is the painter's without painting anything twice. ---
int cov[3000];
int fbo = 0;            // fb index of pixel (0, 0) for this frame
int spanL[240];
int spanR[240];
int px[12];
int py[12];

void clearCov() {
  for (int i = 0; i < 3000; i++) cov[i] = 0;
}

// Pixels b to e - 1 (offsets into the 400-wide picture) in colour c, where
// not covered yet: a word of the mask at a time, its free pixels as (span
// bits) - (span bits & covered bits); none free: skipped, all free: one run.
void spanCov(int b, int e, int c) {
  int w;
  int lo;
  int n;
  int range;
  int m;
  int free;
  int d;
  // a span stays on one row: from mask offsets to the panel's
  d = fbo + (b / SCR_W) * (FB_W - SCR_W);
  while (b < e) {
    w = b >> 5;
    lo = b & 31;
    n = 32 - lo;
    if (e - b < n) n = e - b;
    range = 0 - 1;
    if (n < 32) range = ((1 << n) - 1) << lo;
    m = cov[w];
    free = range - (range & m);
    if (free != 0) {
      if (free == range) {
        for (int p = b + d; p < b + d + n; p++) fb[p] = c;
      } else {
        for (int i = 0; i < n; i++) {
          if (((free >> (lo + i)) & 1) == 1) fb[b + d + i] = c;
        }
      }
      cov[w] = m | range;
    }
    b = b + n;
  }
}

// One pixel of the view, if it is free.
void plotCov(int x, int y, int c) {
  int o;
  if (x < 0) return;
  if (y < 0) return;
  if (x >= SCR_W) return;
  if (y >= clipH) return;
  o = y * SCR_W + x;
  spanCov(o, o + 1, c);
}

// Fills the convex polygon in px/py (n corners, any order around the outline).
// Edges are always walked top to bottom, so two polygons sharing an edge meet
// without gaps. This is the hot loop: a native span fill would speed it up most.
void fillPoly(int n, int c) {
  int ymin;
  int ymax;
  int xmin;
  int xmax;
  int j;
  int x0;
  int y0;
  int x1;
  int y1;
  int slope;
  int ys;
  int ye;
  int xf;
  int x;
  int o;
  ymin = py[0];
  ymax = py[0];
  xmin = px[0];
  xmax = px[0];
  for (int i = 1; i < n; i++) {
    if (py[i] < ymin) ymin = py[i];
    if (py[i] > ymax) ymax = py[i];
    if (px[i] < xmin) xmin = px[i];
    if (px[i] > xmax) xmax = px[i];
  }
  if (ymax <= 0) return;
  if (ymin >= clipH) return;
  if (xmax <= 0) return;
  if (xmin >= SCR_W) return;
  if (ymin < 0) ymin = 0;
  if (ymax > clipH) ymax = clipH;
  polyCount++;
  for (int y = ymin; y < ymax; y++) {
    spanL[y] = 100000;
    spanR[y] = 0 - 100000;
  }
  for (int i = 0; i < n; i++) {
    j = i + 1;
    if (j == n) j = 0;
    x0 = px[i];
    y0 = py[i];
    x1 = px[j];
    y1 = py[j];
    if (y0 != y1) {
      if (y0 > y1) {
        x0 = px[j];
        y0 = py[j];
        x1 = px[i];
        y1 = py[i];
      }
      slope = ((x1 - x0) * 256) / (y1 - y0);
      ys = y0;
      if (ys < ymin) ys = ymin;
      ye = y1;
      if (ye > ymax) ye = ymax;
      xf = x0 * 256 + slope * (ys - y0) + 16777216;
      for (int y = ys; y < ye; y++) {
        x = (xf >> 8) - 65536;
        if (x < spanL[y]) spanL[y] = x;
        if (x > spanR[y]) spanR[y] = x;
        xf = xf + slope;
      }
    }
  }
  for (int y = ymin; y < ymax; y++) {
    x0 = spanL[y];
    x1 = spanR[y];
    if (x0 < 0) x0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    o = y * SCR_W;
    if (x1 > x0) spanCov(o + x0, o + x1, c);
  }
}

// --- a polygon anywhere in front of the camera ---
// Its corners in the camera's axes (16ths of a metre) in gx/gy/gz: clipped
// against the near plane, projected, filled in colour c.
int gx[12];
int gy[12];
int gz[12];
int ox[12];
int oy[12];
int oz[12];

void poly3(int n, int c) {
  int m;
  int j;
  int ina;
  int inb;
  int t;
  int any;
  int v;
  any = 0;
  for (int i = 0; i < n; i++) {
    if (gz[i] >= NEAR_Z) any = 1;
  }
  if (any == 0) return;
  m = 0;
  for (int i = 0; i < n; i++) {
    j = i + 1;
    if (j == n) j = 0;
    ina = 0;
    if (gz[i] >= NEAR_Z) ina = 1;
    inb = 0;
    if (gz[j] >= NEAR_Z) inb = 1;
    if (ina == 1) {
      ox[m] = gx[i];
      oy[m] = gy[i];
      oz[m] = gz[i];
      m++;
    }
    if (ina != inb) {
      t = ((NEAR_Z - gz[i]) * 1024) / (gz[j] - gz[i]);
      ox[m] = gx[i] + ((gx[j] - gx[i]) * t) / 1024;
      oy[m] = gy[i] + ((gy[j] - gy[i]) * t) / 1024;
      oz[m] = NEAR_Z;
      m++;
    }
  }
  if (m < 3) return;
  for (int k = 0; k < m; k++) {
    // kept within reach of the edge walker's fixed point
    v = vcx + (ox[k] * FOCAL) / oz[k];
    if (v > 30000) v = 30000;
    if (v < 0 - 30000) v = 0 - 30000;
    px[k] = v;
    v = vcy - (oy[k] * FOCAL) / oz[k];
    if (v > 30000) v = 30000;
    if (v < 0 - 30000) v = 0 - 30000;
    py[k] = v;
  }
  fillPoly(m, c);
}

// --- a model ---
// The sun's light, as a direction of length 127, and the model's set-up:
// where its middle is from the camera (ocX..), how its axes lie in the
// camera's (m00..m22, 2.12), the camera and the light in its own space.
int sunX = 60;
int sunY = 90;
int sunZ = 0;
int m00 = 0;
int m01 = 0;
int m02 = 0;
int m10 = 0;
int m11 = 0;
int m12 = 0;
int m20 = 0;
int m21 = 0;
int m22 = 0;
int eX = 0;
int eY = 0;
int eZ = 0;
int lX = 0;
int lY = 0;
int lZ = 0;
int mScale = 16;        // the model's size, in 16ths: a rock is one model at many sizes
int tvx[256];
int tvy[256];
int tvz[256];

// After toCam() for the model's place and axes() for its heading (rX.. and
// aRx.. are read). Only for a model near enough to draw: within 6 km.
void objMatrix() {
  m00 = (cRx * aRx + cRy * aRy + cRz * aRz) / 4096;
  m01 = (cRx * aUx + cRy * aUy + cRz * aUz) / 4096;
  m02 = (cRx * aFx + cRy * aFy + cRz * aFz) / 4096;
  m10 = (cUx * aRx + cUy * aRy + cUz * aRz) / 4096;
  m11 = (cUx * aUx + cUy * aUy + cUz * aUz) / 4096;
  m12 = (cUx * aFx + cUy * aFy + cUz * aFz) / 4096;
  m20 = (cFx * aRx + cFy * aRy + cFz * aRz) / 4096;
  m21 = (cFx * aUx + cFy * aUy + cFz * aUz) / 4096;
  m22 = (cFx * aFx + cFy * aFy + cFz * aFz) / 4096;
  // the camera from the model, in the model's axes, 64ths of a metre
  eX = 0 - (rX * aRx + rY * aRy + rZ * aRz) / 1024;
  eY = 0 - (rX * aUx + rY * aUy + rZ * aUz) / 1024;
  eZ = 0 - (rX * aFx + rY * aFy + rZ * aFz) / 1024;
  lX = (sunX * aRx + sunY * aRy + sunZ * aRz) / 4096;
  lY = (sunX * aUx + sunY * aUy + sunZ * aUz) / 4096;
  lZ = (sunX * aFx + sunY * aFy + sunZ * aFz) / 4096;
}

// Model m, set up by objMatrix(). Its faces come in the order stored for the
// side the camera sees it from, nearest first, so each pixel is written once
// and nothing is sorted here; a face turned away is skipped, a colour recol
// sends to HIDE too.
void drawMesh(int m) {
  int ex;
  int ey;
  int ez;
  int ax;
  int ay;
  int az;
  int axis;
  int face;
  int major;
  int a;
  int b;
  int cu;
  int cv;
  int s;
  int vb;
  int nv;
  int nf;
  int fo;
  int f8;
  int oo;
  int o;
  int f;
  int n;
  int col;
  int nx;
  int ny;
  int nz;
  int d;
  int i0;
  int sh;
  int lx;
  int ly;
  int lz;
  // the camera in the model's own size
  ex = (eX * 16) / mScale;
  ey = (eY * 16) / mScale;
  ez = (eZ * 16) / mScale;
  // which of the 54 stored orders: the side of the cube, then 3 x 3 across it
  ax = iabs(ex);
  ay = iabs(ey);
  az = iabs(ez);
  axis = 2;
  if (ax >= ay) {
    if (ax >= az) axis = 0;
  } else {
    if (ay >= az) axis = 1;
  }
  major = az;
  a = ex;
  b = ey;
  face = 5;
  if (ez > 0) face = 4;
  if (axis == 0) {
    major = ax;
    a = ey;
    b = ez;
    face = 1;
    if (ex > 0) face = 0;
  }
  if (axis == 1) {
    major = ay;
    a = ex;
    b = ez;
    face = 3;
    if (ey > 0) face = 2;
  }
  s = 0;
  if (major > 0) {
    cu = ((a + major) * 3) / (2 * major);
    if (cu > 2) cu = 2;
    cv = ((b + major) * 3) / (2 * major);
    if (cv > 2) cv = 2;
    s = face * 9 + cu * 3 + cv;
  }
  nf = mNF[m];
  oo = mOO[m] + s * nf;
  // the corners, to the camera's axes
  vb = mVB[m];
  nv = mNV[m];
  for (int i = 0; i < nv; i++) {
    lx = mvx[vb + i];
    ly = mvy[vb + i];
    lz = mvz[vb + i];
    if (mScale != 16) {
      lx = (lx * mScale) / 16;
      ly = (ly * mScale) / 16;
      lz = (lz * mScale) / 16;
    }
    tvx[i] = ocX + (m00 * lx + m01 * ly + m02 * lz) / 16384;
    tvy[i] = ocY + (m10 * lx + m11 * ly + m12 * lz) / 16384;
    tvz[i] = ocZ + (m20 * lx + m21 * ly + m22 * lz) / 16384;
  }
  fo = mFO[m];
  f8 = mFB[m] * 8;
  for (int q = 0; q < nf; q++) {
    f = wad[oo + q];
    o = fo + f * 24;
    col = recol[wad[o + 1]];
    if (col != HIDE) {
      nx = wad[o + 3];
      nx = nx - 128;
      ny = wad[o + 4];
      ny = ny - 128;
      nz = wad[o + 5];
      nz = nz - 128;
      i0 = vb + mfv[f8 + f * 8];
      d = nx * (ex - mvx[i0]) + ny * (ey - mvy[i0]) + nz * (ez - mvz[i0]);
      if (d > 0) {
        n = wad[o];
        for (int k = 0; k < n; k++) {
          i0 = mfv[f8 + f * 8 + k];
          gx[k] = tvx[i0];
          gy[k] = tvy[i0];
          gz[k] = tvz[i0];
        }
        // the shade: the face's normal against the sun, 0 the brightest
        sh = nx * lX + ny * lY + nz * lZ;
        if (sh > 10200) {
          sh = 0;
        } else {
          if (sh > 5400) {
            sh = 1;
          } else {
            if (sh > 0) {
              sh = 2;
            } else {
              if (sh > 0 - 5400) {
                sh = 3;
              } else {
                sh = 4;
              }
            }
          }
        }
        poly3(n, pal[col * 5 + sh]);
      }
    }
  }
}

// --- straight onto the frame, over whatever is there: the HUD's pieces ---
// A filled rectangle, clipped to the screen.
void hudRect(int x0, int y0, int w, int h, int c) {
  int o;
  int x1;
  int y1;
  x1 = x0 + w;
  y1 = y0 + h;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > SCR_W) x1 = SCR_W;
  if (y1 > SCR_H) y1 = SCR_H;
  for (int y = y0; y < y1; y++) {
    o = fbo + y * FB_W;
    for (int x = x0; x < x1; x++) fb[o + x] = c;
  }
}

// The outline of a rectangle.
void hudFrame(int x0, int y0, int w, int h, int c) {
  hudRect(x0, y0, w, 1, c);
  hudRect(x0, y0 + h - 1, w, 1, c);
  hudRect(x0, y0, 1, h, c);
  hudRect(x0 + w - 1, y0, 1, h, c);
}

// A line from (x0, y0) to (x1, y1), kept above row ymax.
void hudLine(int x0, int y0, int x1, int y1, int c, int ymax) {
  int dx;
  int dy;
  int n;
  int x;
  int y;
  int sx;
  int sy;
  // far off the screen: not worth walking
  if (iabs(x0) + iabs(y0) + iabs(x1) + iabs(y1) > 4000) return;
  dx = x1 - x0;
  dy = y1 - y0;
  n = iabs(dx);
  if (iabs(dy) > n) n = iabs(dy);
  if (n == 0) n = 1;
  sx = (dx * 4096) / n;
  sy = (dy * 4096) / n;
  x = x0 * 4096 + 16777216 + 2048;
  y = y0 * 4096 + 16777216 + 2048;
  for (int i = 0; i <= n; i++) {
    dx = (x >> 12) - 4096;
    dy = (y >> 12) - 4096;
    if (dx >= 0) {
      if (dx < SCR_W) {
        if (dy >= 0) {
          if (dy < ymax) fb[fbo + dy * FB_W + dx] = c;
        }
      }
    }
    x = x + sx;
    y = y + sy;
  }
}

// The four corners of a box round something, each arm n long.
void hudBracket(int x0, int y0, int x1, int y1, int n, int c) {
  hudLine(x0, y0, x0 + n, y0, c, clipH);
  hudLine(x0, y0, x0, y0 + n, c, clipH);
  hudLine(x1, y0, x1 - n, y0, c, clipH);
  hudLine(x1, y0, x1, y0 + n, c, clipH);
  hudLine(x0, y1, x0 + n, y1, c, clipH);
  hudLine(x0, y1, x0, y1 - n, c, clipH);
  hudLine(x1, y1, x1 - n, y1, c, clipH);
  hudLine(x1, y1, x1, y1 - n, c, clipH);
}

// --- words: built up in tb, then drawn ---
uint8_t tb[72];
int tbN = 0;

void tbClr() {
  tbN = 0;
}

void tbC(int ch) {
  if (tbN < 70) {
    tb[tbN] = ch;
    tbN++;
  }
}

// String id of the art file's TEXT lump.
void tbT(int id) {
  int a;
  int b;
  if (id < 0) return;
  if (id >= txN) return;
  a = rd16(txO + id * 2);
  b = rd16(txO + id * 2 + 2);
  a = a + txO + txN * 2 + 2;
  b = b + txO + txN * 2 + 2;
  for (int i = a; i < b; i++) tbC(wad[i]);
}

// A whole number, at least w characters wide (spaces first).
void tbNum(int v, int w) {
  int d;
  int k;
  if (v < 0) {
    tbC(45);
    v = 0 - v;
    w--;
  }
  d = 1;
  k = 1;
  while (d * 10 <= v) {
    d = d * 10;
    k++;
  }
  while (k < w) {
    tbC(32);
    k++;
  }
  while (d > 0) {
    tbC(48 + (v / d) % 10);
    d = d / 10;
  }
}

// Tenths, as 5.4
void tbFix(int v) {
  tbNum(v / 10, 1);
  tbC(46);
  tbC(48 + v % 10);
}

// tb at (x, y), sc pixels a dot.
void tbPut(int x, int y, int sc, int col) {
  int g;
  int bits;
  int o;
  int ch;
  for (int i = 0; i < tbN; i++) {
    ch = tb[i];
    if (ch < 32) ch = 32;
    if (ch > 95) ch = 32;
    g = (ch - 32) * 7;
    if (sc == 1) {
      if (x >= 0) {
        if (x + 5 <= SCR_W) {
          if (y >= 0) {
            if (y + 7 <= SCR_H) {
              for (int r = 0; r < 7; r++) {
                bits = font[g + r];
                if (bits != 0) {
                  o = fbo + (y + r) * FB_W + x;
                  if ((bits & 16) != 0) fb[o] = col;
                  if ((bits & 8) != 0) fb[o + 1] = col;
                  if ((bits & 4) != 0) fb[o + 2] = col;
                  if ((bits & 2) != 0) fb[o + 3] = col;
                  if ((bits & 1) != 0) fb[o + 4] = col;
                }
              }
            }
          }
        }
      }
    } else {
      for (int r = 0; r < 7; r++) {
        bits = font[g + r];
        for (int cc = 0; cc < 5; cc++) {
          if (((bits >> (4 - cc)) & 1) == 1) hudRect(x + cc * sc, y + r * sc, sc, sc, col);
        }
      }
    }
    x = x + 6 * sc;
  }
}

void tbLeft(int x, int y, int col) {
  tbPut(x, y, 1, col);
}

// tb with its right edge at x.
void tbRight(int x, int y, int col) {
  tbPut(x - tbN * 6 + 1, y, 1, col);
}

// tb centred on cx.
void tbMid(int cx, int y, int sc, int col) {
  tbPut(cx - (tbN * 6 * sc - sc) / 2, y, sc, col);
}

// One string at (x, y).
void say(int x, int y, int id, int col) {
  tbClr();
  tbT(id);
  tbPut(x, y, 1, col);
}

// A bar of small blocks, w wide, v out of vmax of them lit.
void hudBar(int x, int y, int w, int v, int vmax, int col, int back) {
  int n;
  int on;
  n = w / 4;
  on = (v * n + vmax / 2) / vmax;
  for (int i = 0; i < n; i++) {
    if (i < on) {
      hudRect(x + i * 4, y, 3, 6, col);
    } else {
      hudRect(x + i * 4, y, 3, 6, back);
    }
  }
}

// the HUD's own colours, set once
int uAmber = 0;
int uGreen = 0;
int uCyan = 0;
int uRed = 0;
int uWhite = 0;
int uDim = 0;
int uPanel = 0;
int uEdge = 0;
int uBack = 0;
int uDark = 0;
int uSel = 0;
int uBarBack = 0;
int uScope = 0;
int uScopeLn = 0;
int uScopeRim = 0;
int uGrid = 0;

void initColours() {
  uAmber = rgb(255, 190, 60);
  uGreen = rgb(90, 230, 120);
  uCyan = rgb(90, 210, 240);
  uRed = rgb(240, 70, 60);
  uWhite = rgb(236, 236, 240);
  uDim = rgb(120, 128, 144);
  uPanel = rgb(22, 25, 34);
  uEdge = rgb(70, 78, 96);
  uBack = rgb(12, 14, 20);
  uDark = rgb(8, 9, 13);
  uSel = rgb(40, 60, 90);
  uBarBack = rgb(30, 34, 44);
  uScope = rgb(10, 20, 18);
  uScopeLn = rgb(26, 70, 50);
  uScopeRim = rgb(40, 120, 80);
  uGrid = rgb(18, 24, 38);
}

// ===== 4. THE REACH: FORTY SYSTEMS, THEIR GOODS AND PRICES =====
#define NSYS 40
#define NGOODS 10
int syX[40];            // on the chart, in its pixels: 12 to a light year
int syY[40];
uint8_t syT[40];        // 0 farm world, 1 industry, 2 mining, 3 high tech
uint8_t syL[40];        // 0 lawless, 1 patrolled, 2 safe
uint8_t syP[40];        // people, in hundreds of millions
uint8_t syNm[320];      // names, 8 characters each at most
uint8_t syNl[40];
uint8_t cons[14] = {66, 68, 71, 75, 76, 77, 78, 82, 83, 84, 86, 90, 72, 80};
uint8_t vows[5] = {65, 69, 73, 79, 85};
uint8_t ends[6] = {78, 82, 83, 76, 88, 84};
// a tonne's usual price, and what each kind of world makes of it, in percent
int gBase[10] = {14, 6, 26, 30, 80, 140, 100, 55, 210, 390};
int gFac[40] = {60, 120, 130, 110, 70, 110, 150, 100, 75, 100, 125, 115, 120, 125, 55, 110, 120, 72, 112, 108, 130, 70, 125, 95, 115, 105, 130, 70, 110, 80, 120, 90, 70, 115, 112, 130, 125, 100, 128, 65};
int gSeed = 7;

int grnd(int n) {
  int r;
  gSeed = gSeed * 1103515245 + 12345;
  r = (gSeed >> 16) & 32767;
  return r % n;
}

// The same forty systems every time: places that keep their distance, a
// kind, a law, a name of two or three syllables.
void genGalaxy() {
  int n;
  int tries;
  int x;
  int y;
  int ok;
  int dx;
  int dy;
  int k;
  int l;
  gSeed = 777;
  n = 0;
  tries = 0;
  while (n < NSYS) {
    x = 10 + grnd(250);
    y = 28 + grnd(182);
    ok = 1;
    for (int i = 0; i < n; i++) {
      dx = x - syX[i];
      dy = y - syY[i];
      if (dx * dx + dy * dy < 500) ok = 0;
    }
    tries++;
    if (tries > 4000) ok = 1;
    if (ok == 1) {
      syX[n] = x;
      syY[n] = y;
      syT[n] = grnd(4);
      syL[n] = grnd(3);
      syP[n] = 2 + grnd(60);
      l = 0;
      k = 2 + grnd(2);
      for (int j = 0; j < k; j++) {
        syNm[n * 8 + l] = cons[grnd(14)];
        l++;
        syNm[n * 8 + l] = vows[grnd(5)];
        l++;
      }
      if (grnd(3) != 0) {
        if (l < 7) {
          syNm[n * 8 + l] = ends[grnd(6)];
          l++;
        }
      }
      syNl[n] = l;
      n++;
    }
  }
  // home is system 0: the one nearest the middle of the chart, a safe farm world
  k = 0;
  l = 1000000;
  for (int i = 0; i < NSYS; i++) {
    dx = syX[i] - 135;
    dy = syY[i] - 119;
    if (dx * dx + dy * dy < l) {
      l = dx * dx + dy * dy;
      k = i;
    }
  }
  x = syX[0];
  syX[0] = syX[k];
  syX[k] = x;
  y = syY[0];
  syY[0] = syY[k];
  syY[k] = y;
  syT[0] = 0;
  syL[0] = 2;
}

void tbSys(int s) {
  for (int i = 0; i < syNl[s]; i++) tbC(syNm[s * 8 + i]);
}

// From system a to b, in tenths of a light year.
int sysDist(int a, int b) {
  int dx;
  int dy;
  dx = syX[a] - syX[b];
  dy = syY[a] - syY[b];
  return isqrt((dx * dx + dy * dy) * 100) / 12;
}

// What a tonne of good g costs in system s on day d: the kind of world, and a few percent that change every other day.
int priceOf(int g, int s, int d) {
  int p;
  p = gBase[g] * gFac[g * 4 + syT[s]] * (92 + hash3(s, g, d / 2) % 17);
  p = p / 10000;
  if (p < 1) p = 1;
  return p;
}

// ===== 5. THE GAME'S STATE =====
int mode = 0;           // 1 flying, 2 docked, 3 the chart, 4 between systems, 5 the ship is lost
int sub = 0;            // docked: 0 the menu, 1 market, 2 shipyard, 3 bulletin, 4 status
int sel = 0;            // the line chosen on a docked screen
int chartFrom = 1;      // where the chart goes back to
int chartSel = 0;
int curSys = 0;
int destSys = 0;        // curSys: none chosen
int dockSys = 0;
int day = 1;
int tick = 0;
int flash = 0;
int goTitle = 0;
int started = 0;
// the pilot and the ship
int cash = 1000;
int cargo[10];
int holdMax = 20;
int fuel = 70;          // tenths of a light year, 70 to a tank
int eqLaser = 0;
int eqShield = 0;
int eqBay = 0;
int legal = 0;          // 1: fired on a trader or a patrol here
int kills = 0;
int pX = 0;
int pY = 0;
int pZ = 0;
int pYaw = 0;           // sixteenths of an angle step
int pPit = 0;
int pYawV = 0;
int pPitV = 0;
int pRoll = 0;
int pSpd = 0;           // 256ths of a metre a tick: 512 is 60 m/s
int pThr = 0;
int shF = 1000;         // shields fore and aft, the hull: 1000 is full
int shA = 1000;
int hull = 1000;
int heat = 0;
int hot = 0;            // 1: the laser is too hot to fire
int pCool = 0;
int view = 0;           // 0 from the cockpit, 1 from behind the ship
int cruising = 0;
int jumpT = 0;
int deadT = 0;
int hitT = 0;           // the frame flashes when the ship is hit
int pRx = 4096;         // the ship's axes
int pRy = 0;
int pRz = 0;
int pUx = 0;
int pUy = 4096;
int pUz = 0;
int pFx = 0;
int pFy = 0;
int pFz = 4096;
// the market of the station the ship is at
int mkPrice[10];
int mkStock[10];
// a line of news over the dashboard
int msgId = 0;
int msgT = 0;
int msgNum = 0;
int msgHas = 0;         // 1: msgNum follows the words, as credits; 2: the name of system msgNum; 3: good msgNum
int msgCol = 0;
int dockMsg = 0;        // what the station had to say on docking, 0 nothing
int dockNum = 0;
// the job taken from a bulletin board, 0 none
int mKind = 0;          // 1 a parcel for mSys, 2 a pirate to find in mSys, 3 mQty tonnes of mGood wanted in mSys
int mSys = 0;
int mDay = 0;
int mPay = 0;
int mGood = 0;
int mQty = 0;
int ofKind[3];
int ofSys[3];
int ofDays[3];
int ofPay[3];
int ofGood[3];
int ofQty[3];

void note(int id, int col) {
  msgId = id;
  msgT = 100;
  msgHas = 0;
  msgCol = col;
}

void noteNum(int id, int has, int num, int col) {
  msgId = id;
  msgT = 100;
  msgHas = has;
  msgNum = num;
  msgCol = col;
}

int cargoSum() {
  int n;
  n = 0;
  for (int g = 0; g < NGOODS; g++) n = n + cargo[g];
  return n;
}

// ===== 6. A SYSTEM: ITS STATION, PLANET, SUN, ROCKS AND SHIPS =====
#define NS 10
#define NR 10
#define NC 6
#define NB 5
#define NL 6
// the station is at the origin; its dock looks along (stAx, stAy, stAz)
int stYaw = 0;
int stRoll = 0;
int stAx = 0;
int stAy = 0;
int stAz = 4096;
int plX = 0;            // the planet's middle, its radius in metres, its picture
int plY = 0;
int plZ = 0;
int plR = 4000;
int plPic = 0;
int sdX = 0;            // toward the sun, 2.12
int sdY = 4096;
int sdZ = 0;
int sunKind = 0;
// ships: 1 a trader, 2 a hauler, 3 a pirate, 4 a patrol, 5 the pirate of a bulletin's bounty
int shT[10];
int shX[10];
int shY[10];
int shZ[10];
int shYaw[10];
int shPit[10];
int shRoll[10];
int shSpd[10];
int shHp[10];
int shSt[10];           // 0 attacking, 1 breaking off, 2 running, 10 on patrol, 20 21 coming in to dock, 22 leaving
int shTm[10];
int shCool[10];
int shTgt[10];          // who it fires on: 100 the player, else a ship
int shWX[10];           // where it is heading
int shWY[10];
int shWZ[10];
int rkOn[10];
int rkX[10];
int rkY[10];
int rkZ[10];
int rkS[10];            // radius, 16ths of a metre
int rkHp[10];
int rkA[10];
int rkM[10];
int cnOn[6];            // drums of cargo adrift: how long they last
int cnX[6];
int cnY[6];
int cnZ[6];
int cnG[6];
int cnA[6];
int bmT[5];             // blasts
int bmX[5];
int bmY[5];
int bmZ[5];
int bmS[5];
int lzT[6];             // the ships' laser shots, shown for a few frames
int lzAx[6];
int lzAy[6];
int lzAz[6];
int lzBx[6];
int lzBy[6];
int lzBz[6];
int lzC[6];
int lzAtPl[6];          // 1: it ends on the player's ship
int pBeam = 0;          // the player's own shot
int pbX = 0;
int pbY = 0;
int pbZ = 0;
int pirT = 300;         // until pirates may turn up
int trafT = 200;        // until the next trader
// dust near the ship, to see it move by: from the ship, 16ths of a metre
int dsX[14];
int dsY[14];
int dsZ[14];
// the stars: directions (2.12) and a brightness
int starX[110];
int starY[110];
int starZ[110];
int starC[110];
int starCol[4];
int sunCol[9];

void initStars() {
  seed = 4242;
  for (int i = 0; i < 110; i++) {
    int pitch = rnd(512) - 256;
    axes(rnd(1024), pitch);
    starX[i] = aFx;
    starY[i] = aFy;
    starZ[i] = aFz;
    starC[i] = rnd(4);
  }
  starCol[0] = rgb(230, 230, 240);
  starCol[1] = rgb(160, 164, 176);
  starCol[2] = rgb(112, 112, 124);
  starCol[3] = rgb(74, 74, 86);
  // three suns: the disc, its glow, the glow's edge
  sunCol[0] = rgb(255, 244, 200);
  sunCol[1] = rgb(150, 116, 46);
  sunCol[2] = rgb(64, 48, 22);
  sunCol[3] = rgb(255, 214, 170);
  sunCol[4] = rgb(160, 86, 40);
  sunCol[5] = rgb(70, 36, 20);
  sunCol[6] = rgb(226, 238, 255);
  sunCol[7] = rgb(90, 120, 170);
  sunCol[8] = rgb(36, 50, 80);
  for (int i = 0; i < 14; i++) {
    dsX[i] = rnd(8192) - 4096;
    dsY[i] = rnd(8192) - 4096;
    dsZ[i] = rnd(8192) - 4096;
  }
}

// Free slot of a ship, or NS.
int freeShip() {
  int r;
  r = NS;
  for (int k = NS - 1; k >= 0; k--) {
    if (shT[k] == 0) r = k;
  }
  return r;
}

// A ship of kind t at (x, y, z) heading yaw, in state st. Returns its slot, NS if none is free.
int spawnShip(int t, int x, int y, int z, int yaw, int st) {
  int k;
  k = freeShip();
  if (k == NS) return NS;
  shT[k] = t;
  shX[k] = x;
  shY[k] = y;
  shZ[k] = z;
  shYaw[k] = yaw & 1023;
  shPit[k] = 0;
  shRoll[k] = 0;
  shSt[k] = st;
  shTm[k] = 900;
  shCool[k] = 30 + rnd(30);
  shTgt[k] = 100;
  shWX[k] = x;
  shWY[k] = y;
  shWZ[k] = z;
  shSpd[k] = 300;
  shHp[k] = 50;
  if (t == 2) {
    shSpd[k] = 200;
    shHp[k] = 120;
  }
  if (t == 3) {
    shSpd[k] = 400;
    shHp[k] = 60;
  }
  if (t == 4) {
    shSpd[k] = 430;
    shHp[k] = 110;
  }
  if (t == 5) {
    shSpd[k] = 440;
    shHp[k] = 170;
  }
  return k;
}

// A point dist metres from the station, any way out: in wpX wpY wpZ.
int wpX = 0;
int wpY = 0;
int wpZ = 0;

void farPoint(int dist) {
  int pitch = rnd(160) - 80;
  axes(rnd(1024), pitch);
  wpX = (aFx * dist) / 16;
  wpY = (aFy * dist) / 16;
  wpZ = (aFz * dist) / 16;
}

// A trader or a hauler: coming in from far out, or leaving the dock.
void spawnTrader() {
  int k;
  int t;
  t = 1 + rnd(2);
  if (rnd(2) == 0) {
    farPoint(2600 + rnd(800));
    k = spawnShip(t, wpX, wpY, wpZ, rnd(1024), 20);
  } else {
    k = spawnShip(t, (stAx * 60) / 16, 0, (stAz * 60) / 16, stYaw, 22);
    if (k < NS) {
      farPoint(5000);
      // away on the dock's side
      shWX[k] = wpX / 2 + (stAx * 3000) / 16;
      shWY[k] = wpY;
      shWZ[k] = wpZ / 2 + (stAz * 3000) / 16;
      shTm[k] = 1500;
    }
  }
}

// Lays out system s: the same every visit.
void genSystem(int s) {
  int a;
  int p;
  int n;
  int cx;
  int cy;
  int cz;
  seed = hash2(s, 991) * 65536 + hash2(s, 17);
  stYaw = rnd(1024);
  stRoll = 0;
  axes(stYaw, 0);
  stAx = aFx;
  stAy = aFy;
  stAz = aFz;
  // the planet: behind the station, the dock looking away from it
  plR = 3500 + rnd(2000);
  a = plR + 4000 + rnd(1500);
  plX = 0 - (stAx * a) / 16;
  plY = (rnd(2400) - 1200) * 256;
  plZ = 0 - (stAz * a) / 16;
  plPic = rnd(5);
  // the sun: on the dock's side and above, so what comes in to dock is lit
  a = stYaw + 80 + rnd(350);
  p = 30 + rnd(130);
  axes(a, p);
  sdX = aFx;
  sdY = aFy;
  sdZ = aFz;
  sunKind = rnd(3);
  // rocks: a field in a mining system, a few strays elsewhere
  n = 3;
  if (syT[s] == 2) n = 9;
  axes(stYaw + 200 + rnd(112), 0);
  cx = (aFx * 2200) / 16;
  cy = (rnd(600) - 300) * 256;
  cz = (aFz * 2200) / 16;
  for (int i = 0; i < NR; i++) {
    rkOn[i] = 0;
    if (i < n) {
      rkOn[i] = 1;
      rkX[i] = cx + (rnd(1000) - 500) * 256;
      rkY[i] = cy + (rnd(500) - 250) * 256;
      rkZ[i] = cz + (rnd(1000) - 500) * 256;
      rkS[i] = 96 + rnd(300);
      rkHp[i] = rkS[i] / 4;
      rkA[i] = rnd(1024);
      rkM[i] = rnd(2);
    }
  }
  for (int i = 0; i < NS; i++) shT[i] = 0;
  for (int i = 0; i < NC; i++) cnOn[i] = 0;
  for (int i = 0; i < NB; i++) bmT[i] = 0;
  for (int i = 0; i < NL; i++) lzT[i] = 0;
  pBeam = 0;
  // from here on, no two visits are alike
  seed = (seed & 1073741823) + day * 7919 + (tick & 1048575);
}

// The ships a system starts with: patrols by its law, a trader or two, the pirate of a bounty.
void populate() {
  int k;
  int n;
  n = syL[curSys];
  for (int i = 0; i < n; i++) {
    farPoint(420 + rnd(200));
    k = spawnShip(4, wpX, wpY, wpZ, rnd(1024), 10);
  }
  spawnTrader();
  spawnTrader();
  if (mKind == 2) {
    if (mSys == curSys) {
      axes(stYaw + 100, 0);
      k = spawnShip(5, (aFx * 1800) / 16, 60000, (aFz * 1800) / 16, rnd(1024), 0);
    }
  }
  pirT = 240 + rnd(300);
  trafT = 300 + rnd(200);
  legal = 0;
}

void setPlayerAxes() {
  axes(pYaw / 16, pPit / 16);
  pRx = aRx;
  pRy = aRy;
  pRz = aRz;
  pUx = aUx;
  pUy = aUy;
  pUz = aUz;
  pFx = aFx;
  pFy = aFy;
  pFz = aFz;
}

// A place against the player's ship, in its axes: qX right, qY up, qZ ahead, 16ths of a metre.
int qX = 0;
int qY = 0;
int qZ = 0;

void toPl(int x, int y, int z) {
  int a;
  int b;
  int c;
  a = (x - pX) / 16;
  b = (y - pY) / 16;
  c = (z - pZ) / 16;
  if (iabs(a) + iabs(b) + iabs(c) < 400000) {
    qX = (a * pRx + b * pRy + c * pRz) / 4096;
    qY = (a * pUx + b * pUy + c * pUz) / 4096;
    qZ = (a * pFx + b * pFy + c * pFz) / 4096;
  } else {
    a = a / 64;
    b = b / 64;
    c = c / 64;
    qX = (a * pRx + b * pRy + c * pRz) / 64;
    qY = (a * pUx + b * pUy + c * pUz) / 64;
    qZ = (a * pFx + b * pFy + c * pFz) / 64;
  }
}

// The ship arrives dist metres out from the dock, facing it; off to one side when spread is 1.
void arrive(int dist, int spread) {
  int off;
  genSystem(curSys);
  populate();
  off = 0;
  pY = 0;
  if (spread == 1) {
    off = rnd(dist / 2) - dist / 4;
    pY = (rnd(dist / 4) - dist / 8) * 256;
  }
  axes(stYaw + 256, 0);
  pX = (stAx * dist) / 16 + (aFx * off) / 16;
  pZ = (stAz * dist) / 16 + (aFz * off) / 16;
  pYaw = ((stYaw + 512) & 1023) * 16;
  pPit = 0;
  pYawV = 0;
  pPitV = 0;
  pRoll = 0;
  pSpd = 300;
  pThr = 300;
  cruising = 0;
  jumpT = 0;
  hitT = 0;
  mode = 1;
  setPlayerAxes();
}

// The market of the station the ship has docked at.
void genMarket() {
  int f;
  int h;
  for (int g = 0; g < NGOODS; g++) {
    mkPrice[g] = priceOf(g, curSys, day);
    f = gFac[g * 4 + syT[curSys]];
    h = hash3(curSys * 31 + g, day, 77);
    mkStock[g] = h % 3;
    if (f <= 115) mkStock[g] = h % 8;
    if (f <= 100) mkStock[g] = 8 + h % 20;
    if (f <= 80) mkStock[g] = 30 + h % 50;
  }
}

// Three jobs on the bulletin board, from the system and the day.
void genOffers() {
  int h;
  int s;
  int d;
  int tries;
  for (int i = 0; i < 3; i++) {
    h = hash3(curSys * 7 + i, day, 311);
    ofKind[i] = 1 + i;
    // somewhere else, near enough: two jumps at most for a parcel, one for a bounty
    s = h % NSYS;
    tries = 0;
    d = sysDist(curSys, s);
    while (tries < NSYS) {
      if (s != curSys) {
        if (d >= 20) {
          if (d <= 130 - i * 60) tries = NSYS;
        }
      }
      if (tries < NSYS) {
        s = (s + 1) % NSYS;
        d = sysDist(curSys, s);
        tries++;
        if (tries == NSYS) ofKind[i] = 0;
      }
    }
    ofSys[i] = s;
    ofGood[i] = 0;
    ofQty[i] = 0;
    if (i == 0) {
      ofPay[i] = 60 + d * 6;
      ofDays[i] = 4 + d / 8;
    }
    if (i == 1) {
      ofPay[i] = 500 + (h / 8) % 400;
      ofDays[i] = 30;
    }
    if (i == 2) {
      // something this world is short of
      ofSys[i] = curSys;
      ofGood[i] = (h / 4) % NGOODS;
      tries = 0;
      while (tries < NGOODS) {
        if (gFac[ofGood[i] * 4 + syT[curSys]] >= 110) {
          tries = NGOODS;
        } else {
          ofGood[i] = (ofGood[i] + 1) % NGOODS;
          tries++;
        }
      }
      ofQty[i] = 4 + (h / 64) % 9;
      ofPay[i] = (ofQty[i] * gBase[ofGood[i]] * 9) / 5;
      ofDays[i] = 12;
      ofKind[i] = 3;
    }
  }
}

// ===== 7. FLYING =====
#define SPD_MAX 512
#define LASER_RANGE 14400

// A blast of size metres at (x, y, z).
void boom(int x, int y, int z, int size) {
  int k;
  k = 0;
  for (int i = 0; i < NB; i++) {
    if (bmT[i] < bmT[k]) k = i;
  }
  bmT[k] = 24;
  bmX[k] = x;
  bmY[k] = y;
  bmZ[k] = z;
  bmS[k] = size;
}

// A drum of good g adrift near (x, y, z).
void dropCan(int x, int y, int z, int g) {
  int k;
  k = NC;
  for (int i = NC - 1; i >= 0; i--) {
    if (cnOn[i] == 0) k = i;
  }
  if (k == NC) return;
  cnOn[k] = 1800;
  cnX[k] = x + (rnd(60) - 30) * 256;
  cnY[k] = y + (rnd(60) - 30) * 256;
  cnZ[k] = z + (rnd(60) - 30) * 256;
  cnG[k] = g;
  cnA[k] = rnd(1024);
}

// A ship's laser shot from a to b, shown for a few frames.
void addBeam(int k, int bx, int by, int bz, int c, int atPl) {
  int j;
  j = 0;
  for (int i = 0; i < NL; i++) {
    if (lzT[i] < lzT[j]) j = i;
  }
  lzT[j] = 4;
  lzAx[j] = shX[k];
  lzAy[j] = shY[k];
  lzAz[j] = shZ[k];
  lzBx[j] = bx;
  lzBy[j] = by;
  lzBz[j] = bz;
  lzC[j] = c;
  lzAtPl[j] = atPl;
}

// The ship is lost: a blast, a pause, then the last station's rescue.
void lost() {
  if (mode != 1) return;
  mode = 5;
  deadT = 80;
  hull = 0;
  boom(pX, pY, pZ, 26);
  note(TX_SHIP_LOST, uRed);
}

// The player's ship takes d, on the fore shield or the aft one, then the hull.
void hurtPlayer(int d, int front) {
  hitT = 5;
  if (front == 1) {
    shF = shF - d;
    if (shF < 0) {
      hull = hull + shF;
      shF = 0;
    }
  } else {
    shA = shA - d;
    if (shA < 0) {
      hull = hull + shA;
      shA = 0;
    }
  }
  if (hull <= 0) lost();
}

// Ship k is gone: a blast, perhaps a drum or two, the bounty if the player did it.
void killShip(int k, int byPlayer) {
  int t;
  int n;
  t = shT[k];
  boom(shX[k], shY[k], shZ[k], 22);
  n = rnd(2);
  if (t == 2) n = 2 + rnd(2);
  for (int i = 0; i < n; i++) dropCan(shX[k], shY[k], shZ[k], rnd(NGOODS));
  shT[k] = 0;
  if (byPlayer == 1) {
    if (t == 3) {
      n = 40 + rnd(120);
      cash = cash + n;
      kills++;
      noteNum(TX_PIRATE_DOWN_BOUNTY, 1, n, uAmber);
    }
    if (t == 5) {
      kills++;
      if (mKind == 2) {
        cash = cash + mPay;
        noteNum(TX_THE_RED_FINCH_IS_DOWN_PAID, 1, mPay, uAmber);
        mKind = 0;
      }
    }
  }
}

// Ship k takes d.
void hurtShip(int k, int d, int byPlayer) {
  int t;
  t = shT[k];
  if (t == 0) return;
  shHp[k] = shHp[k] - d;
  if (byPlayer == 1) {
    if (t != 3) {
      if (t != 5) {
        if (legal == 0) note(TX_YOU_FIRED_ON_A_LAWFUL_SHIP, uRed);
        legal = 1;
        if (t == 4) {
          shSt[k] = 0;
          shTgt[k] = 100;
        }
      }
    }
  }
  if (shHp[k] <= 0) killShip(k, byPlayer);
}

// Turns ship k toward (tx, ty, tz), rate steps at most. Leaves the target in
// the ship's own axes in stR stU stF (scaled down when far): ahead when stF
// is positive and stR, stU are small beside it.
int stR = 0;
int stU = 0;
int stF = 0;

void steer(int k, int tx, int ty, int tz, int rate) {
  int dx;
  int dy;
  int dz;
  int dead;
  int p;
  dx = tx - shX[k];
  dy = ty - shY[k];
  dz = tz - shZ[k];
  while (iabs(dx) + iabs(dy) + iabs(dz) > 200000) {
    dx = dx / 2;
    dy = dy / 2;
    dz = dz / 2;
  }
  axes(shYaw[k], shPit[k]);
  stR = (dx * aRx + dy * aRy + dz * aRz) / 4096;
  stU = (dx * aUx + dy * aUy + dz * aUz) / 4096;
  stF = (dx * aFx + dy * aFy + dz * aFz) / 4096;
  dead = iabs(stF) / 24 + 2;
  if (stF < 0) {
    // behind: turn hard, either way if it is dead astern
    dead = 0;
    if (stR == 0) stR = 1;
  }
  if (stR > dead) {
    shYaw[k] = (shYaw[k] + rate) & 1023;
    if (shRoll[k] > 0 - 70) shRoll[k] = shRoll[k] - 6;
  } else {
    if (stR < 0 - dead) {
      shYaw[k] = (shYaw[k] - rate) & 1023;
      if (shRoll[k] < 70) shRoll[k] = shRoll[k] + 6;
    } else {
      shRoll[k] = (shRoll[k] * 7) / 8;
    }
  }
  p = shPit[k];
  if (stU > dead) p = p + rate;
  if (stU < 0 - dead) p = p - rate;
  if (p > 200) p = 200;
  if (p < 0 - 200) p = 0 - 200;
  shPit[k] = p;
}

// How far ship k is from (x, y, z), in metres.
int shipDist(int k, int x, int y, int z) {
  return dist3(x - shX[k], y - shY[k], z - shZ[k]) / 256;
}

// One tick of ship k.
void shipStep(int k) {
  int t;
  int st;
  int g;
  int tx;
  int ty;
  int tz;
  int d;
  int best;
  t = shT[k];
  st = shSt[k];
  if (shCool[k] > 0) shCool[k] = shCool[k] - 1;
  if (st == 0) {
    // attacking: the player, or the ship it picked
    g = shTgt[k];
    tx = pX;
    ty = pY;
    tz = pZ;
    if (g != 100) {
      if (shT[g] == 0) {
        // its quarry is gone
        g = 100;
        shTgt[k] = 100;
        if (t == 4) {
          if (legal == 0) shSt[k] = 10;
        }
      } else {
        tx = shX[g];
        ty = shY[g];
        tz = shZ[g];
      }
    }
    if (mode != 1) {
      // nobody to fire on while the player is away
      if (g == 100) shSt[k] = 1;
    }
    steer(k, tx, ty, tz, 4);
    d = shipDist(k, tx, ty, tz);
    if (shCool[k] == 0) {
      if (d < 700) {
        if (stF > 0) {
          if (iabs(stR) * 9 < stF) {
            if (iabs(stU) * 9 < stF) {
              shCool[k] = 20 + rnd(14);
              if (g == 100) {
                addBeam(k, pX, pY, pZ, 0, 1);
                if (rnd(100) < 55) {
                  toPl(shX[k], shY[k], shZ[k]);
                  if (qZ > 0) {
                    hurtPlayer(60, 1);
                  } else {
                    hurtPlayer(60, 0);
                  }
                }
              } else {
                addBeam(k, tx, ty, tz, 1, 0);
                if (rnd(100) < 55) hurtShip(g, 14, 0);
              }
            }
          }
        }
      }
    }
    if (d < 100) {
      // too close: break off, come round again
      shSt[k] = 1;
      shTm[k] = 50 + rnd(30);
      int pitch = rnd(240) - 120;
      axes(rnd(1024), pitch);
      shWX[k] = shX[k] + (aFx * 700) / 16;
      shWY[k] = shY[k] + (aFy * 700) / 16;
      shWZ[k] = shZ[k] + (aFz * 700) / 16;
    }
    if (t == 3) {
      if (shHp[k] < 20) shSt[k] = 2;
    }
  }
  if (st == 1) {
    steer(k, shWX[k], shWY[k], shWZ[k], 4);
    shTm[k] = shTm[k] - 1;
    if (shTm[k] <= 0) shSt[k] = 0;
  }
  if (st == 2) {
    // running: straight away from the player, gone when far enough
    steer(k, shX[k] * 2 - pX, shY[k] * 2 - pY, shZ[k] * 2 - pZ, 3);
    if (shipDist(k, pX, pY, pZ) > 4500) shT[k] = 0;
  }
  if (st == 10) {
    // on patrol round the station, an eye out for pirates and for the player's record
    steer(k, shWX[k], shWY[k], shWZ[k], 3);
    shTm[k] = shTm[k] - 1;
    if (shipDist(k, shWX[k], shWY[k], shWZ[k]) < 90) shTm[k] = 0;
    if (shTm[k] <= 0) {
      farPoint(380 + rnd(300));
      shWX[k] = wpX;
      shWY[k] = wpY;
      shWZ[k] = wpZ;
      shTm[k] = 700;
    }
    if (((tick + k * 5) & 15) == 0) {
      best = 4000;
      for (int j = 0; j < NS; j++) {
        if (shT[j] == 3) {
          d = shipDist(k, shX[j], shY[j], shZ[j]);
          if (d < best) {
            best = d;
            shTgt[k] = j;
            shSt[k] = 0;
          }
        }
        if (shT[j] == 5) {
          d = shipDist(k, shX[j], shY[j], shZ[j]);
          if (d < best) {
            best = d;
            shTgt[k] = j;
            shSt[k] = 0;
          }
        }
      }
      if (legal == 1) {
        if (mode == 1) {
          shTgt[k] = 100;
          shSt[k] = 0;
        }
      }
    }
  }
  if (st == 20) {
    // to the head of the way in, 380 m out from the dock
    tx = (stAx * 380) / 16;
    tz = (stAz * 380) / 16;
    steer(k, tx, 0, tz, 3);
    if (shipDist(k, tx, 0, tz) < 70) shSt[k] = 21;
  }
  if (st == 21) {
    tx = (stAx * 40) / 16;
    tz = (stAz * 40) / 16;
    steer(k, tx, 0, tz, 4);
    if (shipDist(k, tx, 0, tz) < 50) shT[k] = 0;
  }
  if (st == 22) {
    steer(k, shWX[k], shWY[k], shWZ[k], 2);
    shTm[k] = shTm[k] - 1;
    if (shTm[k] <= 0) shT[k] = 0;
    if (shipDist(k, shWX[k], shWY[k], shWZ[k]) < 300) shT[k] = 0;
  }
  // on its way
  axes(shYaw[k], shPit[k]);
  shX[k] = shX[k] + (aFx * shSpd[k]) / 4096;
  shY[k] = shY[k] + (aFy * shSpd[k]) / 4096;
  shZ[k] = shZ[k] + (aFz * shSpd[k]) / 4096;
}

// Pirates, when the law is thin and the station far: one to three, a kilometre off.
void pirateStep() {
  int n;
  int k;
  int chance;
  pirT--;
  if (pirT > 0) return;
  pirT = 500 + rnd(700);
  if (dist3(pX, pY, pZ) / 256 < 1300) return;
  chance = 90 - syL[curSys] * 38;
  if (rnd(100) >= chance) return;
  n = 1 + rnd(3 - syL[curSys]);
  for (int i = 0; i < n; i++) {
    int pitch = rnd(120) - 60;
    axes(pYaw / 16 + rnd(300) - 150, pitch);
    int yaw = rnd(1024);
    k = spawnShip(3, pX + (aFx * 1100) / 16 + (rnd(300) - 150) * 256, pY + (aFy * 1100) / 16, pZ + (aFz * 1100) / 16, yaw, 0);
  }
  note(TX_PIRATES, uRed);
}

// The player fires: the nearest ship or rock in the sights takes it.
void playerFire() {
  int best;
  int kind;
  int bz;
  int r;
  best = 0 - 1;
  kind = 0;
  bz = LASER_RANGE;
  for (int k = 0; k < NS; k++) {
    if (shT[k] != 0) {
      toPl(shX[k], shY[k], shZ[k]);
      if (qZ > 0) {
        if (qZ < bz) {
          r = 240 + qZ / 30;
          if (iabs(qX) < r) {
            if (iabs(qY) < r) {
              best = k;
              kind = 0;
              bz = qZ;
            }
          }
        }
      }
    }
  }
  for (int k = 0; k < NR; k++) {
    if (rkOn[k] != 0) {
      toPl(rkX[k], rkY[k], rkZ[k]);
      if (qZ > 0) {
        if (qZ < bz) {
          r = rkS[k] + qZ / 60;
          if (iabs(qX) < r) {
            if (iabs(qY) < r) {
              best = k;
              kind = 1;
              bz = qZ;
            }
          }
        }
      }
    }
  }
  pBeam = 3;
  pbX = pX + (pFx * 900) / 16;
  pbY = pY + (pFy * 900) / 16;
  pbZ = pZ + (pFz * 900) / 16;
  if (best >= 0) {
    if (kind == 0) {
      pbX = shX[best];
      pbY = shY[best];
      pbZ = shZ[best];
      hurtShip(best, 14, 1);
    } else {
      pbX = rkX[best];
      pbY = rkY[best];
      pbZ = rkZ[best];
      rkHp[best] = rkHp[best] - 14;
      if (rkHp[best] <= 0) {
        rkOn[best] = 0;
        boom(rkX[best], rkY[best], rkZ[best], rkS[best] / 12 + 6);
        dropCan(rkX[best], rkY[best], rkZ[best], 3);
        if (rnd(3) == 0) dropCan(rkX[best], rkY[best], rkZ[best], 4);
      }
    }
  }
  if (eqLaser == 1) {
    heat = heat + 30;
    pCool = 3;
  } else {
    heat = heat + 60;
    pCool = 6;
  }
  if (heat >= 1000) {
    heat = 1000;
    hot = 1;
    note(TX_LASER_TOO_HOT, uRed);
  }
}

int wantDock = 0;

// 1 when a pirate has the player in its sights within 3 km, or a patrol does.
int hunted() {
  int r;
  r = 0;
  for (int k = 0; k < NS; k++) {
    if (shT[k] != 0) {
      if (shSt[k] < 3) {
        if (shTgt[k] == 100) {
          if (shipDist(k, pX, pY, pZ) < 3000) r = 1;
        }
      }
    }
  }
  return r;
}

// Sets out for the system chosen on the chart, if the tank and the place allow.
void tryJump() {
  int d;
  if (jumpT > 0) return;
  if (destSys == curSys) {
    note(TX_NO_DESTINATION_CHOOSE_ONE, uAmber);
    return;
  }
  d = sysDist(curSys, destSys);
  if (d > fuel) {
    note(TX_NOT_ENOUGH_FUEL_FOR_THAT_J, uRed);
    return;
  }
  if (dist3(pX, pY, pZ) / 256 < 600) {
    note(TX_TOO_CLOSE_TO_THE_STATION_T, uAmber);
    return;
  }
  jumpT = 110;
}

// One tick of flight: the controls, the ship, what it runs into, its laser.
void flightStep() {
  int k;
  int v;
  int ox0;
  int oy0;
  int oz0;
  int d;
  int zs;
  int lat;
  int bump;
  // the stick: left and right turn, up and down raise and lower the nose
  k = keyDown(KEY_RIGHT) - keyDown(KEY_LEFT);
  if (k != 0) {
    pYawV = pYawV + k * 10;
    if (pYawV > 88) pYawV = 88;
    if (pYawV < 0 - 88) pYawV = 0 - 88;
  } else {
    pYawV = (pYawV * 3) / 4;
  }
  k = keyDown(KEY_UP) - keyDown(KEY_DOWN);
  if (k != 0) {
    pPitV = pPitV + k * 10;
    if (pPitV > 72) pPitV = 72;
    if (pPitV < 0 - 72) pPitV = 0 - 72;
  } else {
    pPitV = (pPitV * 3) / 4;
  }
  pYaw = (pYaw + pYawV) & 16383;
  pPit = pPit + pPitV;
  if (pPit > 3700) {
    pPit = 3700;
    pPitV = 0;
  }
  if (pPit < 0 - 3700) {
    pPit = 0 - 3700;
    pPitV = 0;
  }
  pRoll = 0 - (pYawV * 2) / 3;
  // the throttle
  if (keyDown(KEY_FAST) != 0) pThr = pThr + 10;
  if (keyDown(KEY_SLOW) != 0) pThr = pThr - 10;
  if (pThr > SPD_MAX) pThr = SPD_MAX;
  if (pThr < 0) pThr = 0;
  if (pSpd < pThr) {
    pSpd = pSpd + 8;
    if (pSpd > pThr) pSpd = pThr;
  }
  if (pSpd > pThr) {
    pSpd = pSpd - 12;
    if (pSpd < pThr) pSpd = pThr;
  }
  // the cruise drive: twelve times the speed, away from the station and from trouble
  d = dist3(pX, pY, pZ) / 256;
  k = cruising;
  cruising = 0;
  if (keyDown(KEY_CRUISE) != 0) {
    cruising = 1;
    if (d < 1200) cruising = 0;
    if (cruising == 1) {
      if (hunted() == 1) cruising = 0;
    }
    if (cruising == 0) {
      if (msgT == 0) note(TX_CRUISE_DRIVE_HELD_TOO_NEAR, uAmber);
    }
  }
  v = pSpd;
  if (cruising == 1) v = v * 12;
  setPlayerAxes();
  ox0 = pX;
  oy0 = pY;
  oz0 = pZ;
  pX = pX + (pFx * v) / 4096;
  pY = pY + (pFy * v) / 4096;
  pZ = pZ + (pFz * v) / 4096;
  // the dust goes by
  for (int i = 0; i < 14; i++) {
    dsX[i] = dsX[i] - (pFx * v) / 65536;
    dsY[i] = dsY[i] - (pFy * v) / 65536;
    dsZ[i] = dsZ[i] - (pFz * v) / 65536;
    if (dsX[i] > 4096) dsX[i] = dsX[i] - 8192;
    if (dsX[i] < 0 - 4096) dsX[i] = dsX[i] + 8192;
    if (dsY[i] > 4096) dsY[i] = dsY[i] - 8192;
    if (dsY[i] < 0 - 4096) dsY[i] = dsY[i] + 8192;
    if (dsZ[i] > 4096) dsZ[i] = dsZ[i] - 8192;
    if (dsZ[i] < 0 - 4096) dsZ[i] = dsZ[i] + 8192;
  }
  // the station: the dock takes the ship in, the hub and the ring stop it
  bump = 0;
  d = dist3(pX, pY, pZ) / 256;
  if (d < 400) {
    zs = ((pX / 16) * stAx + (pY / 16) * stAy + (pZ / 16) * stAz) / 65536;
    lat = isqrt(d * d - zs * zs);
    if (zs > 26) {
      if (zs < 80) {
        if (lat < 17) {
          wantDock = 1;
          return;
        }
      }
    }
    if (d < 48) bump = 1;
    if (iabs(lat - 117) < 16) {
      if (iabs(zs) < 17) bump = 1;
    }
  }
  if (d > 60000) {
    bump = 2;
    if (msgT == 0) note(TX_TOO_FAR_OUT_TURN_BACK_TO_T, uAmber);
  }
  if (dist3(pX - plX, pY - plY, pZ - plZ) / 256 < plR + 250) {
    bump = 2;
    if (msgT == 0) note(TX_TOO_CLOSE_TO_THE_PLANET, uRed);
  }
  if (bump != 0) {
    pX = ox0;
    pY = oy0;
    pZ = oz0;
    if (bump == 1) hurtPlayer(pSpd / 2 + 20, 1);
    pSpd = 0;
    pThr = 0;
  }
  // ships in the way
  for (int i = 0; i < NS; i++) {
    if (shT[i] != 0) {
      if (shipDist(i, pX, pY, pZ) < 16) {
        hurtPlayer(120, 1);
        hurtShip(i, 40, 0);
        pX = ox0;
        pY = oy0;
        pZ = oz0;
        pSpd = pSpd / 2;
      }
    }
  }
  // drums of cargo: flown into, they are the ship's
  for (int i = 0; i < NC; i++) {
    if (cnOn[i] != 0) {
      if (dist3(cnX[i] - pX, cnY[i] - pY, cnZ[i] - pZ) / 256 < 16) {
        if (cargoSum() < holdMax) {
          cargo[cnG[i]] = cargo[cnG[i]] + 1;
          cnOn[i] = 0;
          noteNum(TX_SCOOPED_A_TONNE_OF, 3, cnG[i], uGreen);
        } else {
          if (msgT == 0) note(TX_THE_HOLD_IS_FULL, uAmber);
        }
      }
    }
  }
  // the laser
  if (pCool > 0) pCool--;
  if (heat > 0) heat = heat - 6;
  if (heat < 0) heat = 0;
  if (hot == 1) {
    if (heat < 600) hot = 0;
  }
  if (keyDown(KEY_FIRE) != 0) {
    if (pCool == 0) {
      if (hot == 0) {
        if (mode == 1) playerFire();
      }
    }
  }
  // the shields come back
  k = 1;
  if (eqShield == 1) k = 2;
  if ((tick & 1) == 0) {
    if (shF < 1000) shF = shF + k;
    if (shA < 1000) shA = shA + k;
  }
}

// One tick of everything that is not the player: ships, rocks, drums, blasts.
void worldStep() {
  int n;
  for (int k = 0; k < NS; k++) {
    if (shT[k] != 0) shipStep(k);
  }
  for (int i = 0; i < NR; i++) rkA[i] = (rkA[i] + 1 + (i & 1)) & 1023;
  for (int i = 0; i < NC; i++) {
    if (cnOn[i] > 0) cnOn[i] = cnOn[i] - 1;
    cnA[i] = (cnA[i] + 5) & 1023;
  }
  for (int i = 0; i < NB; i++) {
    if (bmT[i] > 0) bmT[i] = bmT[i] - 1;
  }
  for (int i = 0; i < NL; i++) {
    if (lzT[i] > 0) lzT[i] = lzT[i] - 1;
  }
  if (pBeam > 0) pBeam--;
  if (hitT > 0) hitT--;
  if ((tick & 3) == 0) stRoll = (stRoll + 1) & 1023;
  // traders come and go
  trafT--;
  if (trafT <= 0) {
    trafT = 400 + rnd(400);
    n = 0;
    for (int k = 0; k < NS; k++) {
      if (shT[k] == 1) n++;
      if (shT[k] == 2) n++;
    }
    if (n < 3) spawnTrader();
  }
}

// ===== 8. DRAWING THE FLIGHT =====
// What is in view this frame, to draw nearest first: 1 a ship, 2 the
// station, 3 a rock, 4 a drum, 5 a blast, 6 the player's own ship.
int itT[40];
int itI[40];
int itZ[40];
int itOrd[40];
int itN = 0;
// the scope's dots: across and ahead, 3 km to its rim
int blX[40];
int blY[40];
int blC[40];
int blN = 0;
// the ship nearest the sights: NS when there is none
int tgK = 0;
int tgX = 0;
int tgY = 0;
int tgD = 0;
int tgBest = 0;
int scopeW[45];
int hueOf[4];

void initScope() {
  int dy;
  for (int i = 0; i < 45; i++) {
    dy = i - 22;
    scopeW[i] = isqrt(((484 - dy * dy) * 3844) / 484);
  }
  hueOf[0] = C_STRIPE;
  hueOf[1] = C_TEAL;
  hueOf[2] = C_GREEN;
  hueOf[3] = C_GOLD;
}

// The camera: in the cockpit, or 44 m behind the ship and 6 m above it.
void placeCamera() {
  axes(pYaw / 16, pPit / 16);
  camFromAxes();
  camX = pX;
  camY = pY;
  camZ = pZ;
  if (view == 1) {
    camX = pX - (cFx * 44) / 16 + (cUx * 6) / 16;
    camY = pY - (cFy * 44) / 16 + (cUy * 6) / 16;
    camZ = pZ - (cFz * 44) / 16 + (cUz * 6) / 16;
  }
}

// Something at (x, y, z), rad across (16ths of a metre): a dot on the scope
// in colour bc (0: none), and on the list if any of it can be in view.
void addItem(int t, int i, int x, int y, int z, int rad, int bc) {
  int bx;
  int by;
  toCam(x, y, z);
  if (bc != 0) {
    bx = ocX / 800;
    by = ocZ / 2400;
    if (t == 2) {
      // the station stays on the scope: on its rim when it is farther than 3 km
      while ((bx * bx) / 9 + by * by >= 400) {
        bx = (bx * 7) / 8;
        by = (by * 7) / 8;
      }
    }
    if (iabs(bx) < 62) {
      if (iabs(by) < 21) {
        if ((bx * bx) / 9 + by * by < 430) {
          if (blN < 40) {
            blX[blN] = bx;
            blY[blN] = by;
            blC[blN] = bc;
            blN++;
          }
        }
      }
    }
  }
  if (ocZ + rad < NEAR_Z) return;
  if ((iabs(ocX) - rad) * 5 > (ocZ + rad) * 4 + 400) return;
  if ((iabs(ocY) - rad) * 2 > ocZ + rad + 400) return;
  if (itN >= 40) return;
  itT[itN] = t;
  itI[itN] = i;
  itZ[itN] = ocZ;
  itN++;
}

void collect() {
  int c;
  int d;
  int j;
  int b;
  int go;
  itN = 0;
  blN = 0;
  tgK = NS;
  tgBest = 90;
  addItem(2, 0, 0, 0, 0, 2100, uWhite);
  for (int k = 0; k < NS; k++) {
    if (shT[k] != 0) {
      c = uGreen;
      if (shT[k] == 3) c = uRed;
      if (shT[k] == 5) c = uRed;
      if (shT[k] == 4) c = uCyan;
      addItem(1, k, shX[k], shY[k], shZ[k], 220, c);
      // the one nearest the sights, within 2.5 km
      if (ocZ < 40000) {
        if (project() == 1) {
          d = iabs(sX - vcx) + iabs(sY - vcy);
          if (d < tgBest) {
            tgBest = d;
            tgK = k;
            tgX = sX;
            tgY = sY;
            tgD = ocZ / 16;
          }
        }
      }
    }
  }
  for (int k = 0; k < NR; k++) {
    if (rkOn[k] != 0) addItem(3, k, rkX[k], rkY[k], rkZ[k], rkS[k], uDim);
  }
  for (int k = 0; k < NC; k++) {
    if (cnOn[k] != 0) addItem(4, k, cnX[k], cnY[k], cnZ[k], 64, uAmber);
  }
  for (int k = 0; k < NB; k++) {
    if (bmT[k] != 0) addItem(5, k, bmX[k], bmY[k], bmZ[k], bmS[k] * 40, 0);
  }
  if (view == 1) {
    if (mode != 5) addItem(6, 0, pX, pY, pZ, 220, 0);
  }
  // nearest first
  for (int a = 0; a < itN; a++) itOrd[a] = a;
  for (int a = 1; a < itN; a++) {
    j = itOrd[a];
    b = a - 1;
    go = 1;
    while (go == 1) {
      if (b < 0) {
        go = 0;
      } else {
        if (itZ[itOrd[b]] > itZ[j]) {
          itOrd[b + 1] = itOrd[b];
          b--;
        } else {
          go = 0;
        }
      }
    }
    itOrd[b + 1] = j;
  }
}

void resetRecol() {
  for (int i = 0; i < 64; i++) recol[i] = i;
}

// Two pixels where ocX.. is: something too small or too far for its model.
void drawDot(int c) {
  if (project() == 1) {
    plotCov(sX, sY, c);
    plotCov(sX + 1, sY, c);
  }
}

// How many pixels rad (16ths of a metre) is at the depth of ocZ.
int sizeAt(int rad) {
  int z;
  z = ocZ;
  if (z < 64) z = 64;
  return (rad * FOCAL) / z;
}

// A ship of kind t (0: the player's) where toCam() has put it.
void shipModel(int t, int yaw, int pit, int roll, int hue) {
  int s;
  int lod;
  int m;
  s = sizeAt(208);
  if (iabs(rX) + iabs(rY) + iabs(rZ) >= 150000) s = 0;
  if (s < 2) {
    m = pal[C_HULL * 5];
    if (t == 3) m = pal[C_RED * 5];
    if (t == 5) m = pal[C_VIOLET * 5];
    if (t == 4) m = pal[C_PATROL * 5];
    drawDot(m);
    return;
  }
  lod = 1;
  if (s >= 14) lod = 0;
  axes(yaw, pit);
  rollAxes(roll);
  objMatrix();
  mScale = 16;
  m = M_KESTREL;
  if (t == 1) recol[C_STRIPE] = hueOf[hue & 3];
  if (t == 2) m = M_HAULER;
  if (t == 3) m = M_DART;
  if (t == 4) {
    recol[C_HULL] = C_PATROL;
    recol[C_HULL2] = C_PATROL2;
    recol[C_STRIPE] = C_HULL;
  }
  if (t == 5) {
    m = M_DART;
    recol[C_RED] = C_VIOLET;
    recol[C_RED2] = C_DARK;
  }
  drawMesh(m + lod);
  resetRecol();
}

// A ragged eight-cornered patch of fire.
void blob(int cx, int cy, int r, int c, int salt) {
  int rr;
  // well off the screen: nothing of it shows
  if (iabs(cx) > 3000) return;
  if (iabs(cy) > 3000) return;
  for (int k = 0; k < 8; k++) {
    rr = (r * (62 + hash3(salt, k, 7) % 39)) / 100;
    px[k] = cx + (rr * sinT[(k * 128 + 256) & 1023]) / 4096;
    py[k] = cy + (rr * sinT[k * 128]) / 4096;
  }
  fillPoly(8, pal[c * 5]);
}

void drawItem(int j) {
  int t;
  int i;
  int s;
  int r;
  int tt;
  t = itT[j];
  i = itI[j];
  if (t == 1) {
    toCam(shX[i], shY[i], shZ[i]);
    shipModel(shT[i], shYaw[i], shPit[i], shRoll[i], i);
  }
  if (t == 2) {
    toCam(0, 0, 0);
    s = sizeAt(2100);
    if (iabs(rX) + iabs(rY) + iabs(rZ) >= 380000) s = 0;
    if (s < 3) {
      drawDot(pal[C_HULL * 5]);
    } else {
      r = 1;
      if (s >= 40) r = 0;
      axes(stYaw, 0);
      rollAxes(stRoll);
      objMatrix();
      mScale = 16;
      drawMesh(M_STATION + r);
    }
  }
  if (t == 3) {
    toCam(rkX[i], rkY[i], rkZ[i]);
    s = sizeAt(rkS[i]);
    if (iabs(rX) + iabs(rY) + iabs(rZ) >= 150000) s = 0;
    if (s < 2) {
      drawDot(pal[C_ROCK1 * 5 + 2]);
    } else {
      axes(rkA[i], rkA[i] * 3 + i * 97);
      rollAxes(i * 61);
      objMatrix();
      mScale = rkS[i];
      drawMesh(M_ROCK_A + rkM[i]);
      mScale = 16;
    }
  }
  if (t == 4) {
    toCam(cnX[i], cnY[i], cnZ[i]);
    s = sizeAt(58);
    if (iabs(rX) + iabs(rY) + iabs(rZ) >= 150000) s = 0;
    if (s < 2) {
      drawDot(pal[C_STRIPE * 5]);
    } else {
      axes(cnA[i], cnA[i] * 2);
      objMatrix();
      mScale = 32;
      drawMesh(M_CAN);
      mScale = 16;
    }
  }
  if (t == 5) {
    toCam(bmX[i], bmY[i], bmZ[i]);
    if (project() == 1) {
      // grows, its bright heart going first, then shrinks away
      tt = 24 - bmT[i];
      r = (bmS[i] * 16 * (6 + tt)) / 14;
      r = sizeAt(r);
      if (tt > 18) r = (r * (24 - tt)) / 6;
      if (r > 500) r = 500;
      if (r < 1) r = 1;
      if (tt < 14) blob(sX, sY, (r * 2) / 5, C_BOOM1, i);
      if (tt < 19) blob(sX, sY, (r * 7) / 10, C_BOOM2, i + 7);
      blob(sX, sY, r, C_BOOM3, i + 13);
    }
  }
  if (t == 6) {
    toCam(pX, pY, pZ);
    shipModel(0, pYaw / 16, pPit / 16, pRoll, 0);
  }
}

// Picture p of the art file, its disc rp pixels in radius round (cx, cy),
// where nothing is drawn yet; mirrored across (fx) or down (fy).
void drawPic(int p, int cx, int cy, int rp, int fx, int fy) {
  int W;
  int H;
  int tr;
  int du;
  int hw;
  int hh;
  int x0;
  int y0;
  int xa;
  int xb;
  int ya;
  int yb;
  int tv;
  int trow;
  int u;
  int b;
  int e;
  int d;
  int w;
  int lo;
  int n;
  int m;
  int tu;
  int t;
  W = picW[p];
  H = picH[p];
  tr = picR[p];
  if (rp < 1) return;
  if (rp > 2000) return;
  du = (tr * 65536) / rp;
  hw = (W * rp) / (2 * tr);
  hh = (H * rp) / (2 * tr);
  x0 = cx - hw;
  y0 = cy - hh;
  xa = x0;
  if (xa < 0) xa = 0;
  xb = cx + hw;
  if (xb > SCR_W) xb = SCR_W;
  ya = y0;
  if (ya < 0) ya = 0;
  yb = cy + hh;
  if (yb > clipH) yb = clipH;
  if (xa >= xb) return;
  if (ya >= yb) return;
  for (int y = ya; y < yb; y++) {
    tv = ((y - y0) * du) / 65536;
    if (tv > H - 1) tv = H - 1;
    if (fy == 1) tv = H - 1 - tv;
    trow = picO[p] + tv * W;
    u = (xa - x0) * du;
    b = y * SCR_W + xa;
    e = y * SCR_W + xb;
    d = fbo + y * (FB_W - SCR_W);
    while (b < e) {
      w = b >> 5;
      lo = b & 31;
      n = 32 - lo;
      if (e - b < n) n = e - b;
      m = cov[w];
      if (m == 0 - 1) {
        // all of this word is drawn already
        u = u + du * n;
      } else {
        for (int i = 0; i < n; i++) {
          if (((m >> (lo + i)) & 1) == 0) {
            tu = u >> 16;
            if (tu > W - 1) tu = W - 1;
            if (fx == 1) tu = W - 1 - tu;
            t = wad[trow + tu];
            if (t != 0) {
              fb[b + d + i] = picPal[t];
              m = m | (1 << (lo + i));
            }
          }
          u = u + du;
        }
        cov[w] = m;
      }
      b = b + n;
    }
  }
}

// The planet: a picture lit from its upper right, turned toward the sun.
void drawPlanet() {
  int x;
  int y;
  int z;
  int rp;
  int fx;
  int fy;
  toCam(plX, plY, plZ);
  x = ocX / 16;
  y = ocY / 16;
  z = ocZ / 16;
  if (z < plR / 4) return;
  if (z < 1) return;
  rp = (plR * FOCAL) / z;
  x = vcx + (x * FOCAL) / z;
  y = vcy - (y * FOCAL) / z;
  if (rp < 2) {
    plotCov(x, y, picPal[40]);
    return;
  }
  fx = 0;
  if ((sdX * cRx + sdY * cRy + sdZ * cRz) / 4096 < 0) fx = 1;
  fy = 0;
  if ((sdX * cUx + sdY * cUy + sdZ * cUz) / 4096 < 0) fy = 1;
  drawPic(plPic, x, y, rp, fx, fy);
}

// The sun: a disc and two rings of glow, thinned out.
void drawSun() {
  int x;
  int y;
  int z;
  int d2;
  int c0;
  int c1;
  int c2;
  z = (sdX * cFx + sdY * cFy + sdZ * cFz) / 4096;
  if (z < 500) return;
  x = (sdX * cRx + sdY * cRy + sdZ * cRz) / 4096;
  y = (sdX * cUx + sdY * cUy + sdZ * cUz) / 4096;
  x = vcx + (x * FOCAL) / z;
  y = vcy - (y * FOCAL) / z;
  if (x < 0 - 20) return;
  if (x > SCR_W + 20) return;
  if (y < 0 - 20) return;
  if (y > clipH + 20) return;
  c0 = sunCol[sunKind * 3];
  c1 = sunCol[sunKind * 3 + 1];
  c2 = sunCol[sunKind * 3 + 2];
  for (int dy = 0 - 17; dy <= 17; dy++) {
    for (int dx = 0 - 17; dx <= 17; dx++) {
      d2 = dx * dx + dy * dy;
      if (d2 < 44) {
        plotCov(x + dx, y + dy, c0);
      } else {
        if (d2 < 130) {
          if (((dx + dy) & 1) == 0) plotCov(x + dx, y + dy, c1);
        } else {
          if (d2 < 290) {
            if (((dx + dy * 2) & 3) == 0) plotCov(x + dx, y + dy, c2);
          }
        }
      }
    }
  }
}

void drawStars() {
  int x;
  int y;
  int z;
  for (int i = 0; i < 110; i++) {
    z = (starX[i] * cFx + starY[i] * cFy + starZ[i] * cFz) / 4096;
    if (z > 700) {
      x = (starX[i] * cRx + starY[i] * cRy + starZ[i] * cRz) / 4096;
      y = (starX[i] * cUx + starY[i] * cUy + starZ[i] * cUz) / 4096;
      plotCov(vcx + (x * FOCAL) / z, vcy - (y * FOCAL) / z, starCol[starC[i]]);
    }
  }
}

// Specks near the ship: they show how it moves. Streaks under the cruise drive.
void drawDust() {
  int x;
  int y;
  int z;
  for (int i = 0; i < 14; i++) {
    z = (dsX[i] * cFx + dsY[i] * cFy + dsZ[i] * cFz) / 4096;
    if (z > 64) {
      x = (dsX[i] * cRx + dsY[i] * cRy + dsZ[i] * cRz) / 4096;
      y = (dsX[i] * cUx + dsY[i] * cUy + dsZ[i] * cUz) / 4096;
      x = vcx + (x * FOCAL) / z;
      y = vcy - (y * FOCAL) / z;
      plotCov(x, y, starCol[2]);
      if (cruising == 1) {
        plotCov(x + (x - vcx) / 16, y + (y - vcy) / 16, starCol[2]);
        plotCov(x + (x - vcx) / 8, y + (y - vcy) / 8, starCol[3]);
      }
    }
  }
}

// The laser shots: the player's from the ship's two guns, the others' from ship to ship.
void drawBeams() {
  int ax;
  int ay;
  int c;
  int c2;
  if (pBeam > 0) {
    toCam(pbX, pbY, pbZ);
    if (project() == 1) {
      c = pal[C_BOOM2 * 5];
      c2 = pal[C_BOOM1 * 5];
      if (view == 0) {
        hudLine(69, clipH - 1, sX - 1, sY, c, clipH);
        hudLine(71, clipH - 1, sX + 1, sY, c, clipH);
        hudLine(70, clipH - 1, sX, sY, c2, clipH);
        hudLine(329, clipH - 1, sX - 1, sY, c, clipH);
        hudLine(331, clipH - 1, sX + 1, sY, c, clipH);
        hudLine(330, clipH - 1, sX, sY, c2, clipH);
      } else {
        ax = sX;
        ay = sY;
        toCam(pX, pY, pZ);
        if (project() == 1) {
          hudLine(sX - 9, sY, ax, ay, c, clipH);
          hudLine(sX + 9, sY, ax, ay, c, clipH);
          hudLine(sX - 9, sY + 1, ax, ay + 1, c2, clipH);
          hudLine(sX + 9, sY + 1, ax, ay + 1, c2, clipH);
        }
        sX = ax;
        sY = ay;
      }
      hudLine(sX - 4, sY, sX + 4, sY, c2, clipH);
      hudLine(sX, sY - 4, sX, sY + 4, c2, clipH);
    }
  }
  for (int i = 0; i < NL; i++) {
    if (lzT[i] > 0) {
      toCam(lzAx[i], lzAy[i], lzAz[i]);
      if (project() == 1) {
        ax = sX;
        ay = sY;
        c = uGreen;
        if (lzC[i] == 1) c = uCyan;
        if (lzAtPl[i] * (1 - view) == 1) {
          // at the cockpit: off the bottom of the view
          hudLine(ax, ay, 200 + (ax - 200) / 3, clipH - 1, c, clipH);
          hudLine(ax + 1, ay, 201 + (ax - 200) / 3, clipH - 1, c, clipH);
        } else {
          toCam(lzBx[i], lzBy[i], lzBz[i]);
          if (project() == 1) {
            hudLine(ax, ay, sX, sY, c, clipH);
            hudLine(ax + 1, ay, sX + 1, sY, c, clipH);
          }
        }
      }
    }
  }
}

// How far, as "850 M" or "4.2 KM", onto tb.
void tbDist(int m) {
  if (m >= 1000) {
    tbFix(m / 100);
    tbT(TX_KM);
  } else {
    tbNum(m, 1);
    tbT(TX_M);
  }
}

// The sights, the station's box, the ship in the sights, the news.
void drawFlightHud() {
  int c;
  int d;
  int s;
  int zs;
  int lat;
  int t;
  int y;
  if (view == 0) {
    c = uGreen;
    if (hot == 1) c = uRed;
    hudRect(vcx - 10, vcy, 7, 1, c);
    hudRect(vcx + 4, vcy, 7, 1, c);
    hudRect(vcx, vcy - 10, 1, 7, c);
    hudRect(vcx, vcy + 4, 1, 7, c);
  }
  // the station: a box round it, its name, how far
  d = dist3(pX, pY, pZ) / 256;
  toCam(0, 0, 0);
  if (project() == 1) {
    if (sX > 0) {
      if (sX < SCR_W) {
        if (sY > 0) {
          if (sY < clipH) {
            s = sizeAt(2100) + 4;
            if (s < 6) s = 6;
            if (s < 70) {
              hudBracket(sX - s, sY - s, sX + s, sY + s, 5, uGreen);
              if (sY + s + 12 < clipH) {
                tbClr();
                tbSys(curSys);
                tbC(32);
                tbDist(d);
                tbMid(sX, sY + s + 4, 1, uGreen);
              }
            }
          }
        }
      }
    }
  }
  // the way in, once the ship is near
  if (mode == 1) {
    if (d < 2500) {
      if (jumpT == 0) {
        zs = ((pX / 16) * stAx + (pY / 16) * stAy + (pZ / 16) * stAz) / 65536;
        lat = isqrt(d * d - zs * zs);
        tbClr();
        c = uAmber;
        if (zs < 60) {
          tbT(TX_THE_DOCK_IS_ON_THE_FAR_SID);
        } else {
          if (lat * 3 > zs + 40) {
            tbT(TX_LINE_UP_ON_THE_MARK_THEN_F);
            // the mark: 380 m out from the dock
            toCam((stAx * 380) / 16, 0, (stAz * 380) / 16);
            if (project() == 1) {
              hudLine(sX - 6, sY, sX, sY - 6, uAmber, clipH);
              hudLine(sX, sY - 6, sX + 6, sY, uAmber, clipH);
              hudLine(sX + 6, sY, sX, sY + 6, uAmber, clipH);
              hudLine(sX, sY + 6, sX - 6, sY, uAmber, clipH);
            }
          } else {
            tbT(TX_DOCKING_CLEARED_STRAIGHT_I);
            c = uGreen;
          }
        }
        tbMid(200, 16, 1, c);
      }
    }
  }
  // the ship in the sights
  if (tgK < NS) {
    t = shT[tgK];
    if (t != 0) {
      c = uGreen;
      if (t == 3) c = uRed;
      if (t == 5) c = uRed;
      if (t == 4) c = uCyan;
      s = (208 * FOCAL) / (tgD * 16 + 64) + 6;
      if (s > 60) s = 60;
      hudBracket(tgX - s, tgY - s, tgX + s, tgY + s, 4, c);
      y = tgY - s - 20;
      if (y < 28) y = tgY + s + 4;
      tbClr();
      tbT(TX_SHIPN0 + t);
      tbC(32);
      tbDist(tgD);
      tbMid(tgX, y, 1, c);
      s = 50;
      if (t == 2) s = 120;
      if (t == 3) s = 60;
      if (t == 4) s = 110;
      if (t == 5) s = 170;
      hudBar(tgX - 20, y + 10, 40, shHp[tgK], s, c, uBarBack);
    }
  }
  // where the next jump goes, and the job in hand
  if (destSys != curSys) {
    tbClr();
    tbT(TX_JUMP_J);
    tbSys(destSys);
    tbC(32);
    tbFix(sysDist(curSys, destSys));
    tbT(TX_LY);
    tbLeft(50, 4, uDim);
  }
  if (cruising == 1) {
    tbClr();
    tbT(TX_CRUISE_DRIVE);
    tbMid(200, 28, 1, uCyan);
  }
  if (jumpT > 50) {
    tbClr();
    tbT(TX_JUMP_IN);
    tbNum((jumpT - 50) / 20 + 1, 1);
    tbMid(200, 60, 2, uAmber);
  }
  if (msgT > 0) {
    tbClr();
    tbT(msgId);
    if (msgHas == 1) {
      tbNum(msgNum, 1);
      tbT(TX_CR);
    }
    if (msgHas == 2) tbSys(msgNum);
    if (msgHas == 3) tbT(TX_GOOD0 + msgNum);
    tbMid(200, clipH - 13, 1, msgCol);
  }
  if (hitT > 0) {
    hudFrame(0, 0, SCR_W, clipH, uRed);
    hudFrame(1, 1, SCR_W - 2, clipH - 2, uRed);
  }
  if (mode == 5) {
    tbClr();
    tbT(TX_SHIP_LOST);
    tbMid(200, 70, 3, uRed);
  }
}

// The dashboard: shields, hull and fuel; the scope; speed, the laser's heat, the hold, the cash.
void drawDash() {
  int y0;
  int cx;
  int cy;
  int w;
  int c;
  y0 = VIEW_H;
  hudRect(0, y0, SCR_W, SCR_H - y0, uPanel);
  hudRect(0, y0, SCR_W, 1, uEdge);
  for (int i = 0; i < 4; i++) say(6, y0 + 8 + i * 12, TX_DASH0 + i, uDim);
  c = uCyan;
  if (shF < 300) c = uRed;
  hudBar(40, y0 + 8, 80, shF, 1000, c, uBarBack);
  c = uCyan;
  if (shA < 300) c = uRed;
  hudBar(40, y0 + 20, 80, shA, 1000, c, uBarBack);
  c = uGreen;
  if (hull < 400) c = uRed;
  hudBar(40, y0 + 32, 80, hull, 1000, c, uBarBack);
  hudBar(40, y0 + 44, 80, fuel, 70, uAmber, uBarBack);
  // the scope: the ship in the middle, ahead is up, 3 km to the rim
  cx = 200;
  cy = y0 + 28;
  for (int dy = 0 - 22; dy <= 22; dy++) {
    w = scopeW[dy + 22];
    hudRect(cx - w, cy + dy, w * 2 + 1, 1, uScope);
    hudRect(cx - w, cy + dy, 2, 1, uScopeRim);
    hudRect(cx + w - 1, cy + dy, 2, 1, uScopeRim);
  }
  hudRect(cx - 18, cy - 22, 37, 1, uScopeRim);
  hudRect(cx - 18, cy + 22, 37, 1, uScopeRim);
  hudRect(cx - 61, cy, 123, 1, uScopeLn);
  hudRect(cx, cy - 21, 1, 43, uScopeLn);
  for (int i = 0; i < blN; i++) hudRect(cx + blX[i] - 1, cy - blY[i] - 1, 3, 3, blC[i]);
  hudRect(cx, cy - 2, 1, 1, uWhite);
  hudRect(cx - 1, cy - 1, 3, 1, uWhite);
  hudRect(cx - 2, cy, 5, 1, uWhite);
  // the flight
  say(278, y0 + 8, TX_SPEED, uDim);
  c = uGreen;
  if (cruising == 1) c = uCyan;
  hudBar(314, y0 + 8, 80, pSpd, SPD_MAX, c, uBarBack);
  say(278, y0 + 20, TX_HEAT, uDim);
  c = uAmber;
  if (hot == 1) c = uRed;
  hudBar(314, y0 + 20, 80, heat, 1000, c, uBarBack);
  say(278, y0 + 32, TX_CARGO, uDim);
  tbClr();
  tbNum(cargoSum(), 1);
  tbC(47);
  tbNum(holdMax, 1);
  tbT(TX_T);
  tbLeft(314, y0 + 32, uWhite);
  say(278, y0 + 44, TX_CASH, uDim);
  tbClr();
  tbNum(cash, 1);
  tbT(TX_CR);
  tbLeft(314, y0 + 44, uAmber);
}

// One frame of flight, nearest first: the ships, the station and the rocks;
// the planet; the sun; the stars; black where nothing else is; then the HUD.
void renderFlight() {
  fbo = frameOffset();
  polyCount = 0;
  vcx = 200;
  vcy = 92;
  clipH = VIEW_H;
  sunX = (sdX * 127) / 4096;
  sunY = (sdY * 127) / 4096;
  sunZ = (sdZ * 127) / 4096;
  placeCamera();
  clearCov();
  collect();
  for (int a = 0; a < itN; a++) drawItem(itOrd[a]);
  drawPlanet();
  drawSun();
  drawStars();
  drawDust();
  for (int y = 0; y < VIEW_H; y++) spanCov(y * SCR_W, y * SCR_W + SCR_W, 0);
  drawBeams();
  drawFlightHud();
  drawDash();
  flash++;
}

// Between two systems: streaks rushing out from the middle.
void renderTunnel() {
  int t;
  int a;
  int r0;
  int r1;
  int c;
  int cb;
  int x0;
  int y0;
  fbo = frameOffset();
  polyCount = 0;
  clipH = VIEW_H;
  hudRect(0, 0, SCR_W, VIEW_H, 0);
  t = 50 - jumpT;
  cb = rgb(110, 130, 230);
  for (int i = 0; i < 80; i++) {
    a = hash3(i, 5, 11) & 1023;
    r0 = (hash3(i, 9, 3) % 150 + t * (4 + i % 5)) % 170 + 6;
    r1 = r0 + r0 / 3 + 4;
    c = cb;
    if (r0 < 50) c = starCol[0];
    if (r0 > 120) c = rgb(60, 70, 150);
    if (i % 7 == 0) c = rgb(255, 200, 140);
    x0 = 200 + (r0 * 3 * sinT[(a + 256) & 1023]) / 8192;
    y0 = 92 + (r0 * sinT[a]) / 4096;
    hudLine(x0, y0, 200 + (r1 * 3 * sinT[(a + 256) & 1023]) / 8192, 92 + (r1 * sinT[a]) / 4096, c, VIEW_H);
    if (r0 > 90) hudLine(x0 + 1, y0, 201 + (r1 * 3 * sinT[(a + 256) & 1023]) / 8192, 92 + (r1 * sinT[a]) / 4096, c, VIEW_H);
  }
  hudRect(186, 84, 28, 16, rgb(40, 50, 120));
  hudRect(191, 87, 18, 10, cb);
  hudRect(195, 89, 10, 6, uWhite);
  tbClr();
  tbT(TX_JUMP_TO);
  tbSys(destSys);
  tbMid(200, 140, 2, uAmber);
  blN = 0;
  drawDash();
  flash++;
}

// ===== 9. KEYS =====
// How many ticks each key has been down: 1 is the tick it went down.
int kHold[16];

void keysStep() {
  for (int k = 1; k < 14; k++) {
    if (keyDown(k) != 0) {
      if (kHold[k] < 1000) kHold[k] = kHold[k] + 1;
    } else {
      kHold[k] = 0;
    }
  }
}

int hit(int k) {
  if (kHold[k] == 1) return 1;
  return 0;
}

// As hit(), and again and again while the key stays down.
int rep(int k) {
  if (kHold[k] == 1) return 1;
  if (kHold[k] > 10) {
    if ((kHold[k] % 3) == 0) return 1;
  }
  return 0;
}

// ===== 10. AT THE STATION =====
// The job in hand, in words, onto tb.
void tbJob() {
  if (mKind == 0) tbT(TX_NO_JOB_IN_HAND);
  if (mKind == 1) {
    tbT(TX_JOB_A_PARCEL_FOR);
    tbSys(mSys);
    tbT(TX_BY_DAY);
    tbNum(mDay, 1);
  }
  if (mKind == 2) {
    tbT(TX_JOB_FIND_THE_RED_FINCH_AT);
    tbSys(mSys);
  }
  if (mKind == 3) {
    tbT(TX_JOB);
    tbNum(mQty, 1);
    tbT(TX_T_OF);
    tbT(TX_GOOD0 + mGood);
    tbT(TX_FOR);
    tbSys(mSys);
    tbT(TX_BY_DAY);
    tbNum(mDay, 1);
  }
}

// What the ship and its cargo are worth.
int worth() {
  int w;
  w = cash;
  for (int g = 0; g < NGOODS; g++) w = w + cargo[g] * gBase[g];
  if (eqBay == 1) w = w + 1500;
  if (eqLaser == 1) w = w + 3000;
  if (eqShield == 1) w = w + 2200;
  return w;
}

// Docked: shields up again, fines and jobs settled, the market and the board read.
void dock() {
  int pay;
  mode = 2;
  sub = 0;
  sel = 0;
  dockSys = curSys;
  dockMsg = 0;
  dockNum = 0;
  shF = 1000;
  shA = 1000;
  heat = 0;
  hot = 0;
  pSpd = 0;
  pThr = 0;
  cruising = 0;
  jumpT = 0;
  msgT = 0;
  if (legal == 1) {
    pay = 200;
    if (cash < pay) pay = cash;
    cash = cash - pay;
    legal = 0;
    dockMsg = TX_FINED_FOR_FIRING_ON_LAWFUL;
    dockNum = pay;
  }
  if (mKind == 1) {
    if (mSys == curSys) {
      if (day <= mDay) {
        cash = cash + mPay;
        dockMsg = TX_PARCEL_DELIVERED_PAID;
        dockNum = mPay;
      } else {
        dockMsg = TX_THE_PARCEL_CAME_LATE_NO_PA;
      }
      mKind = 0;
    }
  }
  if (mKind == 3) {
    if (mSys == curSys) {
      if (cargo[mGood] >= mQty) {
        if (day <= mDay) {
          cargo[mGood] = cargo[mGood] - mQty;
          cash = cash + mPay;
          dockMsg = TX_CARGO_DELIVERED_PAID;
          dockNum = mPay;
          mKind = 0;
        }
      }
    }
  }
  if (mKind != 0) {
    if (day > mDay) {
      mKind = 0;
      dockMsg = TX_YOUR_JOB_RAN_OUT_OF_TIME;
    }
  }
  genMarket();
  genOffers();
}

// Out of the dock, along its axis.
void launch() {
  pX = (stAx * 150) / 16;
  pY = 0;
  pZ = (stAz * 150) / 16;
  pYaw = stYaw * 16;
  pPit = 0;
  pYawV = 0;
  pPitV = 0;
  pSpd = 200;
  pThr = 300;
  mode = 1;
  seed = (seed & 1073741823) + tick;
  setPlayerAxes();
  note(TX_LAUNCHED, uGreen);
}

// The last station fetches what is left: the cargo is gone, a tenth of the cash with it.
void rescue() {
  int fee;
  curSys = dockSys;
  destSys = curSys;
  day = day + 2;
  genSystem(curSys);
  populate();
  for (int g = 0; g < NGOODS; g++) cargo[g] = 0;
  fee = cash / 10;
  cash = cash - fee;
  hull = 1000;
  dock();
  dockMsg = TX_RESCUED_AND_REFITTED_THE_C;
  dockNum = fee;
}

// The jump itself: fuel, days, and the far end.
void doJump() {
  int d;
  d = sysDist(curSys, destSys);
  fuel = fuel - d;
  if (fuel < 0) fuel = 0;
  day = day + 1 + d / 20;
  curSys = destSys;
  arrive(2800, 1);
  noteNum(TX_ARRIVED_AT, 2, curSys, uGreen);
}

void newGame() {
  cash = 1000;
  for (int g = 0; g < NGOODS; g++) cargo[g] = 0;
  holdMax = 20;
  fuel = 70;
  eqLaser = 0;
  eqShield = 0;
  eqBay = 0;
  legal = 0;
  kills = 0;
  day = 1;
  curSys = 0;
  destSys = 0;
  dockSys = 0;
  mKind = 0;
  hull = 1000;
  shF = 1000;
  shA = 1000;
  heat = 0;
  hot = 0;
  view = 0;
  arrive(600, 0);
  pSpd = 200;
  pThr = 200;
  started = 1;
  note(TX_WELCOME_PILOT_FLY_INTO_THE, uGreen);
}

// The price of line i of the shipyard; 0 when there is nothing to buy.
int yardPrice(int i) {
  int p;
  p = 0;
  if (i == 0) p = (70 - fuel) * 3;
  if (i == 1) p = ((1000 - hull) * 4) / 10;
  if (i == 2) {
    if (eqBay == 0) p = 1500;
  }
  if (i == 3) {
    if (eqLaser == 0) p = 3000;
  }
  if (i == 4) {
    if (eqShield == 0) p = 2200;
  }
  return p;
}

void yardBuy(int i) {
  int p;
  p = yardPrice(i);
  if (p == 0) return;
  if (i == 0) {
    // as much as the cash buys
    if (p > cash) {
      fuel = fuel + cash / 3;
      cash = cash - (cash / 3) * 3;
      return;
    }
    fuel = 70;
  }
  if (p > cash) {
    dockMsg = TX_NOT_ENOUGH_CASH;
    dockNum = 0;
    return;
  }
  cash = cash - p;
  if (i == 1) hull = 1000;
  if (i == 2) {
    eqBay = 1;
    holdMax = 35;
  }
  if (i == 3) eqLaser = 1;
  if (i == 4) eqShield = 1;
}

// One tick at the station: the menu and its four screens.
void dockStep() {
  int n;
  int g;
  n = 6;
  if (sub == 1) n = NGOODS;
  if (sub == 2) n = 5;
  if (sub == 3) n = 4;
  if (sub == 4) n = 1;
  if (rep(KEY_UP) == 1) sel = sel - 1;
  if (rep(KEY_DOWN) == 1) sel = sel + 1;
  if (sel < 0) sel = n - 1;
  if (sel >= n) sel = 0;
  if (sub == 0) {
    if (hit(KEY_QUIT) == 1) goTitle = 1;
    if (hit(KEY_ENTER) == 1) {
      dockMsg = 0;
      if (sel < 3) {
        sub = sel + 1;
        sel = 0;
      } else {
        if (sel == 3) {
          mode = 3;
          chartFrom = 2;
          chartSel = destSys;
        }
        if (sel == 4) {
          sub = 4;
          sel = 0;
        }
        if (sel == 5) launch();
      }
    }
    return;
  }
  if (hit(KEY_QUIT) == 1) {
    sel = sub - 1;
    sub = 0;
    return;
  }
  if (sub == 1) {
    g = sel;
    if (rep(KEY_RIGHT) == 1) {
      if (mkStock[g] > 0) {
        if (cash >= mkPrice[g]) {
          if (cargoSum() < holdMax) {
            cash = cash - mkPrice[g];
            mkStock[g] = mkStock[g] - 1;
            cargo[g] = cargo[g] + 1;
          }
        }
      }
    }
    if (rep(KEY_LEFT) == 1) {
      if (cargo[g] > 0) {
        // the station keeps four percent
        n = (mkPrice[g] * 96) / 100;
        if (n < 1) n = 1;
        cash = cash + n;
        mkStock[g] = mkStock[g] + 1;
        cargo[g] = cargo[g] - 1;
      }
    }
  }
  if (sub == 2) {
    if (hit(KEY_ENTER) == 1) yardBuy(sel);
  }
  if (sub == 3) {
    if (hit(KEY_ENTER) == 1) {
      if (sel == 3) {
        mKind = 0;
      } else {
        if (mKind == 0) {
          if (ofKind[sel] != 0) {
            mKind = ofKind[sel];
            mSys = ofSys[sel];
            mDay = day + ofDays[sel];
            mPay = ofPay[sel];
            mGood = ofGood[sel];
            mQty = ofQty[sel];
            ofKind[sel] = 0;
          }
        }
      }
    }
  }
  if (sub == 4) {
    if (hit(KEY_ENTER) == 1) {
      sel = 4;
      sub = 0;
    }
  }
}

void topBar(int id) {
  hudRect(0, 0, SCR_W, 17, uPanel);
  hudRect(0, 17, SCR_W, 1, uEdge);
  tbClr();
  tbSys(curSys);
  tbT(TX_STATION);
  tbT(id);
  tbLeft(8, 5, uAmber);
  tbClr();
  tbT(TX_DAY);
  tbNum(day, 1);
  tbRight(392, 5, uDim);
}

void bottomBar(int id) {
  hudRect(0, 220, SCR_W, 1, uEdge);
  hudRect(0, 221, SCR_W, 19, uPanel);
  say(8, 227, id, uDim);
}

// The right of every docked screen: cash, hold and fuel, over the ship in its bay.
void sidePanel() {
  hudFrame(262, 24, 131, 70, uEdge);
  say(270, 30, TX_CASH, uDim);
  tbClr();
  tbNum(cash, 1);
  tbT(TX_CR);
  tbRight(386, 30, uAmber);
  say(270, 44, TX_HOLD, uDim);
  tbClr();
  tbNum(cargoSum(), 1);
  tbC(47);
  tbNum(holdMax, 1);
  tbT(TX_T);
  tbRight(386, 44, uWhite);
  hudBar(270, 56, 116, cargoSum(), holdMax, uCyan, uBarBack);
  say(270, 68, TX_DASH3, uDim);
  tbClr();
  tbFix(fuel);
  tbT(TX_LY);
  tbRight(386, 68, uWhite);
  hudBar(270, 80, 116, fuel, 70, uAmber, uBarBack);
  hudFrame(269, 97, 124, 80, uEdge);
  say(274, 101, TX_KESTREL_MK_II, uDim);
}

void screenMenu() {
  int y;
  int c;
  topBar(TX_DOCKED);
  tbClr();
  tbT(TX_TYPE0 + syT[curSys]);
  tbT(TX_S);
  tbT(TX_LAW0 + syL[curSys]);
  tbLeft(20, 28, uDim);
  for (int i = 0; i < 6; i++) {
    y = 46 + i * 22;
    c = uDim;
    if (i == sel) {
      hudRect(12, y - 4, 150, 22, uSel);
      c = uWhite;
    }
    tbClr();
    tbT(TX_MENU0 + i);
    tbPut(20, y, 2, c);
  }
  if (dockMsg != 0) {
    tbClr();
    tbT(dockMsg);
    if (dockNum != 0) {
      tbNum(dockNum, 1);
      tbT(TX_CR);
    }
    tbLeft(12, 188, uGreen);
  }
  tbClr();
  tbJob();
  tbLeft(12, 204, uCyan);
  bottomBar(TX_UP_DOWN_CHOOSE_ENTER_GO_ES);
}

void screenMarket() {
  int y;
  int c;
  topBar(TX_MENU0);
  say(10, 26, TX_GOODS, uDim);
  say(112, 26, TX_PRICE, uDim);
  say(162, 26, TX_STOCK, uDim);
  say(214, 26, TX_HOLD, uDim);
  hudRect(8, 37, 245, 1, uEdge);
  for (int g = 0; g < NGOODS; g++) {
    y = 42 + g * 14;
    c = uDim;
    if (g == sel) {
      hudRect(6, y - 3, 248, 13, uSel);
      c = uWhite;
    }
    say(10, y, TX_GOOD0 + g, c);
    tbClr();
    tbNum(mkPrice[g], 1);
    tbRight(142, y, c);
    // dear or cheap here, against the usual price
    tbClr();
    if (mkPrice[g] * 100 > gBase[g] * 108) {
      tbC(94);
      tbLeft(148, y, uRed);
    }
    if (mkPrice[g] * 100 < gBase[g] * 92) {
      tbC(92);
      tbLeft(148, y, uGreen);
    }
    tbClr();
    tbNum(mkStock[g], 1);
    tbRight(192, y, c);
    tbClr();
    if (cargo[g] > 0) {
      tbNum(cargo[g], 1);
      tbRight(238, y, uAmber);
    } else {
      tbC(45);
      tbRight(238, y, uDim);
    }
  }
  tbClr();
  tbC(94);
  tbLeft(10, 190, uRed);
  say(20, 190, TX_DEAR_HERE_SELL, uDim);
  tbClr();
  tbC(92);
  tbLeft(130, 190, uGreen);
  say(140, 190, TX_CHEAP_HERE_BUY, uDim);
  tbClr();
  tbJob();
  tbLeft(10, 204, uCyan);
  bottomBar(TX_UP_DOWN_CHOOSE_RIGHT_BUY_L);
}

void screenYard() {
  int y;
  int c;
  int p;
  topBar(TX_MENU1);
  for (int i = 0; i < 5; i++) {
    y = 40 + i * 20;
    c = uDim;
    if (i == sel) {
      hudRect(6, y - 5, 248, 17, uSel);
      c = uWhite;
    }
    say(12, y, TX_YARD0 + i, c);
    p = yardPrice(i);
    tbClr();
    if (p > 0) {
      tbNum(p, 1);
      tbT(TX_CR);
      if (p > cash) {
        if (i > 0) c = uRed;
      }
    } else {
      if (i < 2) {
        tbT(TX_NO_NEED);
      } else {
        tbT(TX_FITTED);
      }
    }
    tbRight(246, y, c);
  }
  say(12, 150, TX_YDESC0 + sel, uCyan);
  if (dockMsg != 0) say(12, 188, dockMsg, uRed);
  tbClr();
  tbT(TX_HULL);
  tbNum(hull / 10, 1);
  tbC(37);
  tbLeft(12, 204, uDim);
  bottomBar(TX_UP_DOWN_CHOOSE_ENTER_BUY_E);
}

void screenBoard() {
  int y;
  int c;
  int k;
  topBar(TX_MENU2);
  for (int i = 0; i < 3; i++) {
    y = 30 + i * 38;
    c = uDim;
    if (i == sel) {
      hudRect(6, y - 4, 248, 32, uSel);
      c = uWhite;
    }
    k = ofKind[i];
    tbClr();
    if (k == 0) tbT(TX_NOTHING_MORE_ON_THIS_BOARD);
    if (k == 1) {
      tbT(TX_A_PARCEL_FOR);
      tbSys(ofSys[i]);
      tbT(TX_S_2);
      tbFix(sysDist(curSys, ofSys[i]));
      tbT(TX_LY);
    }
    if (k == 2) {
      tbT(TX_PIRATE_HUNT_THE_RED_FINCH);
      tbSys(ofSys[i]);
    }
    if (k == 3) {
      tbT(TX_WANTED_HERE);
      tbNum(ofQty[i], 1);
      tbT(TX_T_OF);
      tbT(TX_GOOD0 + ofGood[i]);
    }
    tbLeft(12, y, c);
    if (k != 0) {
      tbClr();
      tbT(TX_PAYS);
      tbNum(ofPay[i], 1);
      tbT(TX_CR_WITHIN);
      tbNum(ofDays[i], 1);
      tbT(TX_DAYS);
      tbLeft(12, y + 14, uAmber);
    }
  }
  y = 148;
  c = uDim;
  if (sel == 3) {
    hudRect(6, y - 4, 248, 15, uSel);
    c = uWhite;
  }
  say(12, y, TX_DROP_THE_JOB_IN_HAND, c);
  if (mKind != 0) say(12, 172, TX_ONE_JOB_AT_A_TIME, uDim);
  tbClr();
  tbJob();
  tbLeft(12, 204, uCyan);
  bottomBar(TX_UP_DOWN_CHOOSE_ENTER_TAKE);
}

void screenStatus() {
  int w;
  int r;
  topBar(TX_MENU4);
  w = worth();
  r = 0;
  if (w >= 2500) r = 1;
  if (w >= 6000) r = 2;
  if (w >= 12000) r = 3;
  if (w >= 25000) r = 4;
  say(12, 30, TX_PILOT_S_RATING, uDim);
  tbClr();
  tbT(TX_RANK0 + r);
  tbPut(12, 42, 2, uAmber);
  tbClr();
  tbT(TX_WORTH);
  tbNum(w, 1);
  tbT(TX_CR_A_MAGNATE_25000);
  tbLeft(12, 66, uWhite);
  tbClr();
  tbT(TX_PIRATES_DOWN);
  tbNum(kills, 1);
  tbLeft(12, 82, uWhite);
  tbClr();
  tbT(TX_LASER);
  if (eqLaser == 1) {
    tbT(TX_BEAM);
  } else {
    tbT(TX_PULSE);
  }
  tbLeft(12, 104, uDim);
  tbClr();
  tbT(TX_SHIELDS);
  if (eqShield == 1) {
    tbT(TX_BOOSTED);
  } else {
    tbT(TX_STANDARD);
  }
  tbLeft(12, 118, uDim);
  tbClr();
  tbT(TX_HULL_2);
  tbNum(hull / 10, 1);
  tbC(37);
  tbLeft(12, 132, uDim);
  tbClr();
  tbT(TX_HOME_PORT);
  tbSys(0);
  tbLeft(12, 146, uDim);
  tbClr();
  tbJob();
  tbLeft(12, 204, uCyan);
  bottomBar(TX_ESC_BACK);
}

// A docked screen: the ship in its bay first, then everything round it.
void renderDocked() {
  fbo = frameOffset();
  polyCount = 0;
  clearCov();
  vcx = 331;
  vcy = 140;
  clipH = SCR_H;
  camX = 0;
  camY = 0;
  camZ = 0;
  axes(0, 0 - 100);
  camFromAxes();
  sunX = 60;
  sunY = 100;
  sunZ = 0 - 50;
  toCam((cFx * 52) / 16, (cFy * 52) / 16, (cFz * 52) / 16);
  shipModel(0, flash * 3, 0, 0, 0);
  for (int y = 98; y < 176; y++) spanCov(y * SCR_W + 270, y * SCR_W + 392, uDark);
  hudRect(0, 18, 262, 202, uBack);
  hudRect(262, 18, 138, 80, uBack);
  hudRect(262, 176, 138, 44, uBack);
  hudRect(262, 98, 8, 78, uBack);
  hudRect(392, 98, 8, 78, uBack);
  sidePanel();
  if (sub == 0) screenMenu();
  if (sub == 1) screenMarket();
  if (sub == 2) screenYard();
  if (sub == 3) screenBoard();
  if (sub == 4) screenStatus();
  flash++;
}

// ===== 11. THE CHART =====
int typeCol[4];
int typeDim[4];

void initChart() {
  typeCol[0] = rgb(90, 200, 110);
  typeCol[1] = rgb(240, 150, 60);
  typeCol[2] = rgb(150, 170, 200);
  typeCol[3] = rgb(90, 210, 240);
  typeDim[0] = rgb(44, 96, 54);
  typeDim[1] = rgb(116, 72, 30);
  typeDim[2] = rgb(72, 82, 98);
  typeDim[3] = rgb(44, 100, 116);
}

// The good a world of kind t pays most for (hi 1) or sells cheapest (hi 0), leaving out good skip.
int extreme(int t, int hi, int skip) {
  int best;
  int f;
  int bf;
  best = 0;
  bf = 0 - 1;
  for (int g = 0; g < NGOODS; g++) {
    if (g != skip) {
      f = gFac[g * 4 + t];
      if (hi == 0) f = 1000 - f;
      if (f > bf) {
        bf = f;
        best = g;
      }
    }
  }
  return best;
}

// The nearest system from the one chosen, the way an arrow key points.
void chartMove(int dx, int dy) {
  int best;
  int bd;
  int ddx;
  int ddy;
  int along;
  int across;
  best = NSYS;
  bd = 100000;
  for (int i = 0; i < NSYS; i++) {
    if (i != chartSel) {
      ddx = syX[i] - syX[chartSel];
      ddy = syY[i] - syY[chartSel];
      along = ddx * dx + ddy * dy;
      across = iabs(ddx * dy) + iabs(ddy * dx);
      if (along > 0) {
        if (across <= along * 2) {
          if (along + across * 2 < bd) {
            bd = along + across * 2;
            best = i;
          }
        }
      }
    }
  }
  if (best < NSYS) chartSel = best;
}

void chartStep() {
  if (rep(KEY_LEFT) == 1) chartMove(0 - 1, 0);
  if (rep(KEY_RIGHT) == 1) chartMove(1, 0);
  if (rep(KEY_UP) == 1) chartMove(0, 0 - 1);
  if (rep(KEY_DOWN) == 1) chartMove(0, 1);
  if (hit(KEY_ENTER) == 1) {
    if (chartSel != curSys) {
      if (sysDist(curSys, chartSel) <= fuel) destSys = chartSel;
    }
  }
  if (hit(KEY_QUIT) + hit(KEY_MAP) > 0) mode = chartFrom;
}

void renderChart() {
  int x;
  int y;
  int r;
  int d;
  int c;
  int s;
  int g;
  fbo = frameOffset();
  polyCount = 0;
  clipH = 220;
  hudRect(0, 18, 272, 202, uDark);
  for (int i = 0; i < 8; i++) hudRect(i * 34, 18, 1, 202, uGrid);
  for (int i = 0; i < 6; i++) hudRect(0, 18 + i * 34, 272, 1, uGrid);
  // how far the tank, as it is, reaches: a dotted ring
  r = (fuel * 12) / 10;
  for (int i = 0; i < 85; i++) {
    x = syX[curSys] + (r * sinT[(i * 12 + 256) & 1023]) / 4096;
    y = syY[curSys] + (r * sinT[i * 12]) / 4096;
    if (x > 0) {
      if (x < 271) {
        if (y > 18) {
          if (y < 220) hudRect(x, y, 1, 1, uScopeRim);
        }
      }
    }
  }
  if (destSys != curSys) hudLine(syX[curSys], syY[curSys], syX[destSys], syY[destSys], uAmber, 220);
  for (int i = 0; i < NSYS; i++) {
    d = sysDist(curSys, i);
    c = typeCol[syT[i]];
    if (d > fuel) c = typeDim[syT[i]];
    s = 1;
    if (syP[i] > 30) s = 2;
    hudRect(syX[i] - s, syY[i] - s, s * 2 + 1, s * 2 + 1, c);
  }
  // names: where the tank reaches, then over them the three that matter
  for (int pass = 1; pass < 3; pass++) {
    for (int i = 0; i < NSYS; i++) {
      g = 0;
      if (sysDist(curSys, i) <= fuel) g = 1;
      if (i == chartSel) g = 2;
      if (i == destSys) g = 2;
      if (i == curSys) g = 2;
      if (g == pass) {
        tbClr();
        tbSys(i);
        c = uDim;
        if (g == 2) c = uWhite;
        if (i == destSys) {
          if (i != curSys) c = uAmber;
        }
        x = syX[i] + 7;
        if (x + tbN * 6 > 270) x = syX[i] - 6 - tbN * 6;
        if (g == 2) hudRect(x - 1, syY[i] - 4, tbN * 6 + 1, 9, uDark);
        tbLeft(x, syY[i] - 3, c);
      }
    }
  }
  hudFrame(syX[curSys] - 5, syY[curSys] - 5, 11, 11, uWhite);
  hudBracket(syX[chartSel] - 7, syY[chartSel] - 7, syX[chartSel] + 7, syY[chartSel] + 7, 3, uAmber);
  // the chosen system, in words
  hudRect(272, 18, 128, 202, uBack);
  hudRect(272, 18, 1, 202, uEdge);
  s = chartSel;
  d = sysDist(curSys, s);
  tbClr();
  tbSys(s);
  tbPut(280, 26, 2, uAmber);
  say(280, 50, TX_DISTANCE, uDim);
  tbClr();
  tbFix(d);
  tbT(TX_LY);
  tbRight(394, 50, uWhite);
  say(280, 62, TX_DASH3, uDim);
  tbClr();
  c = uGreen;
  if (d <= fuel) {
    tbT(TX_ENOUGH);
  } else {
    tbT(TX_TOO_FAR);
    c = uRed;
  }
  if (s == curSys) {
    tbClr();
    tbT(TX_YOU_ARE_HERE);
    c = uWhite;
  }
  tbRight(394, 62, c);
  tbClr();
  tbT(TX_TYPE0 + syT[s]);
  tbLeft(280, 82, typeCol[syT[s]]);
  say(280, 94, TX_PEOPLE, uDim);
  tbClr();
  tbFix(syP[s]);
  tbT(TX_BN);
  tbRight(394, 94, uWhite);
  say(280, 106, TX_LAW, uDim);
  tbClr();
  tbT(TX_LAW0 + syL[s]);
  c = uGreen;
  if (syL[s] == 0) c = uRed;
  if (syL[s] == 1) c = uAmber;
  tbRight(394, 106, c);
  say(280, 126, TX_PAYS_WELL_FOR, uDim);
  g = extreme(syT[s], 1, NGOODS);
  say(286, 138, TX_GOOD0 + g, uWhite);
  say(286, 150, TX_GOOD0 + extreme(syT[s], 1, g), uWhite);
  say(280, 164, TX_SELLS_CHEAP, uDim);
  g = extreme(syT[s], 0, NGOODS);
  say(286, 176, TX_GOOD0 + g, uWhite);
  say(286, 188, TX_GOOD0 + extreme(syT[s], 0, g), uWhite);
  if (s == destSys) {
    if (s != curSys) say(280, 206, TX_COURSE_SET, uAmber);
  }
  hudRect(0, 0, SCR_W, 17, uPanel);
  hudRect(0, 17, SCR_W, 1, uEdge);
  say(8, 5, TX_CHART_THE_LANTERN_REACH, uAmber);
  tbClr();
  tbT(TX_DAY);
  tbNum(day, 1);
  tbRight(392, 5, uDim);
  bottomBar(TX_ARROWS_CHOOSE_ENTER_SET_CO);
  flash++;
}

// ===== 12. THE TITLE SCREEN =====
int windowed = 0;

void titleFrame(int t, int choice) {
  int yaw;
  int pit;
  int roll;
  int c;
  fbo = frameOffset();
  polyCount = 0;
  vcx = 200;
  vcy = 120;
  clipH = SCR_H;
  camX = 0;
  camY = 0;
  camZ = 0;
  axes(0, 0);
  camFromAxes();
  sunX = 0 - 80;
  sunY = 50;
  sunZ = 0 - 84;
  clearCov();
  // the ship, swaying, over a ringed world
  yaw = 101 + (sinT[(t * 5) & 1023] * 12) / 4096;
  pit = 0 - 26 + (sinT[(t * 3) & 1023] * 8) / 4096;
  roll = 0 - 49 + (sinT[(t * 4 + 300) & 1023] * 14) / 4096;
  toCam(0 - 1792, 0 - 1152, 10240);
  shipModel(0, yaw, pit, roll, 0);
  drawPic(P_RINGED, 318, 150, 104, 1, 0);
  sunKind = 0;
  sdX = 0 - 2371;
  sdY = 266;
  sdZ = 3330;
  drawSun();
  drawStars();
  for (int y = 0; y < SCR_H; y++) spanCov(y * SCR_W, y * SCR_W + SCR_W, 0);
  tbClr();
  tbT(TX_FAR_LANTERN);
  tbPut(20, 20, 4, uDark);
  tbPut(18, 18, 4, uAmber);
  say(20, 52, TX_TRADE_HAUL_FIGHT, uCyan);
  c = uDim;
  if (choice == 0) c = uWhite;
  say(30, 176, TX_FULL_SCREEN, c);
  c = uDim;
  if (choice == 1) c = uWhite;
  say(30, 190, TX_WINDOW, c);
  tbClr();
  tbC(62);
  tbLeft(20, 176 + choice * 14, uAmber);
  if ((t / 12) % 2 == 0) {
    if (started == 1) {
      say(20, 208, TX_ENTER_BACK_TO_THE_SHIP, uGreen);
    } else {
      say(20, 208, TX_ENTER_START, uGreen);
    }
  }
  say(20, 226, TX_ARROWS_FLY_A_W_SPEED_SPACE, uDim);
  flash++;
}

// Up and down choose the full screen or the window; Enter goes on.
void titleScreen() {
  int t;
  int k;
  int last;
  int go;
  int choice;
  int sk;
  int sx;
  int sy;
  int sz;
  // the game's own sun comes back after the title's
  sk = sunKind;
  sx = sdX;
  sy = sdY;
  sz = sdZ;
  t = 0;
  last = 1;
  go = 1;
  choice = windowed;
  while (go == 1) {
    titleFrame(t, choice);
    present();
    if (keyDown(KEY_UP) != 0) choice = 0;
    if (keyDown(KEY_DOWN) != 0) choice = 1;
    if (choice != windowed) {
      windowed = choice;
      setWindow(windowed);
    }
    k = keyDown(KEY_ENTER);
    if (k != 0) {
      if (last == 0) go = 0;
    }
    last = k;
    t++;
  }
  sunKind = sk;
  sdX = sx;
  sdY = sy;
  sdZ = sz;
}

// ===== 13. THE MAIN LOOP =====
// One tick, 30 a second.
void update() {
  tick++;
  keysStep();
  if (msgT > 0) msgT--;
  if (mode == 1) {
    if (hit(KEY_QUIT) == 1) {
      goTitle = 1;
      return;
    }
    if (hit(KEY_VIEW) == 1) view = 1 - view;
    if (hit(KEY_MAP) == 1) {
      mode = 3;
      chartFrom = 1;
      chartSel = destSys;
      return;
    }
    if (hit(KEY_JUMP) == 1) tryJump();
    flightStep();
    if (wantDock == 1) {
      wantDock = 0;
      dock();
      return;
    }
    if (mode == 1) {
      worldStep();
      pirateStep();
      if (jumpT > 0) {
        jumpT--;
        if (jumpT == 50) mode = 4;
      }
    }
    return;
  }
  if (mode == 4) {
    jumpT--;
    if (jumpT <= 0) doJump();
    return;
  }
  if (mode == 5) {
    worldStep();
    deadT--;
    if (deadT <= 0) rescue();
    return;
  }
  if (mode == 2) {
    dockStep();
    return;
  }
  if (mode == 3) chartStep();
}

void render() {
  if (mode == 1) renderFlight();
  if (mode == 5) renderFlight();
  if (mode == 4) renderTunnel();
  if (mode == 2) renderDocked();
  if (mode == 3) renderChart();
}

// Fixed 30 Hz update decoupled from rendering, at most 3 steps per frame.
int main() {
  int last;
  int now;
  int acc;
  int run;
  if (loadAssets() == 0) return 1;
  initColours();
  initStars();
  initScope();
  initChart();
  genGalaxy();
  titleScreen();
  newGame();
  last = millis();
  acc = 0;
  run = 1;
  while (run == 1) {
    now = millis();
    acc = acc + now - last;
    last = now;
    if (acc > 99) acc = 99;
    while (acc >= TICK_MS) {
      update();
      acc = acc - TICK_MS;
    }
    render();
    present();
    // Escape: the title screen (to change the screen), then on
    if (goTitle == 1) {
      goTitle = 0;
      titleScreen();
      last = millis();
      acc = 0;
    }
  }
  return 0;
}
)EOF";

// lcd.init() on core 0 so Bus_RGB's line copy interrupts stay off core 1, where the script draws
static void lcdInitTask(void *done) {
  lcd.init();
  lcd.setBrightness(255);
  xTaskNotifyGive((TaskHandle_t)done);
  vTaskDelete(NULL);
}

void setup() {
  Serial.begin(115200);
  xTaskCreatePinnedToCore(lcdInitTask, "lcdInit", 4096, xTaskGetCurrentTaskHandle(), 5, NULL, 0);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;
  memset(frame_buffer, 0, 800 * 480 * 2);
  lcd._bus_instance.show();
  frame_buffer = (uint16_t *)lcd._bus_instance._frame_buffer;
  memset(frame_buffer, 0, 800 * 480 * 2);
  lcd._bus_instance.offset = 0;
  lcd._bus_instance.pixel_size = 2;

  fb = (uint16_t *)lcd._bus_instance.frame_buffers[0];
  if ((uint16_t *)lcd._bus_instance.frame_buffers[1] < fb)
    fb = (uint16_t *)lcd._bus_instance.frame_buffers[1];
  bindVariable((char *)"uint16_t", (char *)"fb", (char *)"[384000]", (void *)fb);
  bindFunction((char *)"void", (char *)"present", NULL, (void *)scriptPresent);
  bindFunction((char *)"int", (char *)"millis", NULL, (void *)scriptMillis);
  bindFunction((char *)"int", (char *)"keyDown", (char *)"int", (void *)scriptKeyDown);
  bindFunction((char *)"int", (char *)"wadLoad", (char *)"uint8_t*,int", (void *)scriptWadLoad);
  bindFunction((char *)"void", (char *)"setWindow", (char *)"int", (void *)scriptSetWindow);
  bindFunction((char *)"int", (char *)"frameOffset", NULL, (void *)scriptFrameOffset);

  uint32_t t0 = millis();
  static ScriptExecutable exec = parseScript(farlantern);
  if (!exec.isExeExists()) {
    showCompileError();
    return;
  }
  printf("far lantern: %u bytes of code, compiled in %u ms\n", (unsigned)exec.exe.binary_size, (unsigned)(millis() - t0));

  hid_keyboard_print_char = print_char;
  hid_keyboard_release_char = release_char;
  app_main_keyboard();
  touchKeysBegin(lcd, HID_KEY_SPACE, HID_KEY_ENTER, HID_KEY_ESC, HID_KEY_M, HID_KEY_J, HID_KEY_C); // the panel as keys (Touch5.h)

  statStart = micros();
  exec.execute("main");
  printf("far lantern: the script has ended\n");
}

void loop() {
  delay(1000);
}
