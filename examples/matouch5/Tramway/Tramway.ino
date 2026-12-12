// On the Makerfabs MaTouch ESP32-S3 Parallel TFT with Touch 5.0" V2.0: the
// sketch of examples/matouch/Tramway with this board's panel (Matouch5.h) and
// its touch panel as keys (Touch5.h: left and right bands the arrows, the
// middle's top and bottom up and down, its centre two keys, the corners
// more): A Space (brake), B Enter (in or out of the car), top-left Escape, top-right V (view), bottom-left T (clock), bottom-right W (wanted). A USB keyboard works too.
// Board: ESP32S3 Dev Module, PSRAM "OPI PSRAM", Flash Size 16MB.
//
// Tramway: Old Town, a city sandbox in the manner of GT 32 (CitySandbox),
// in the old centre of a northern European city: gabled houses with shop
// fronts, cobbled streets, trams on their rails, a belfry over the great
// square. Drive a hot hatch or walk, among cars, vans, scooters, trams and
// people; the police and a wanted level, missions, day and night, a round
// minimap, all in an ESPLiveScript2 script (tools/tramway.sc), on the MaTouch
// ESP32-S3 7" (800x480). The script renders 400x240 straight into the
// panel's frame buffer, shown full screen at pixel size 2 or in a window in
// the middle at pixel size 1; present() only swaps the buffers.
// The sketch's side is GT 32's: the same bindings, keys and scripted tour.
// Keys: on the title screen up/down choose full screen or the window,
// Enter starts. Then arrows (or Z Q S D) drive or walk, Space brakes,
// Enter (or E) gets in or out of the car, V changes the view, W adds a
// wanted star (to try the police), T moves the clock three hours on,
// Escape goes back to the title screen.
//
// The art (colours, models, cobbles) is tram_wad.h, written with the script's
// copy below by tools/mkwad.py and tools/embed.py.
//
// Built with RUN_TOUR=1, the first 240 frames are a scripted tour on a
// simulated clock (50 ms a frame): 40 frames of title (the window, then full
// screen again), then the town with two stars at the start (the police
// chase it), printing a checksum of every 10th frame: the same as the
// script compiled as C on a computer (tools/check_ref.py). Then the real
// clock and the keyboard.
// Every 100 frames: frames per second, script and present() times.
#include "Matouch5.h"
#include "keyboard.h"
#include "Touch5.h"
#include "script_executable.h"
#include "binding.h"
#include "tram_wad.h"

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
#define TOUR_FRAMES (RUN_TOUR ? 240 : 0)
static int frameNo = 0;
static uint32_t realStart = 0;

int scriptMillis() {
  if (frameNo < TOUR_FRAMES)
    return frameNo * 50;
  return TOUR_FRAMES * 50 + (int)(millis() - realStart);
}

// the scripted tour: drive, brake, get out, walk, get back in, the views
static int tourKey(int f, int key) {
  // 40 frames of title: the window, full screen again, then Enter pressed and let go
  if (f < 40) return (key == 4 && f == 10) || (key == 3 && f == 20) || (key == 6 && (f == 38 || f == 39));
  f -= 40;
  switch (key) {
  case 3: return f < 90 || (f >= 106 && f < 130) || f >= 180;
  case 2: return f >= 60 && f < 90;
  case 8: return f >= 90 && f < 105;
  case 6: return f == 105 || f == 179;
  case 4: return f >= 131 && f < 179;
  case 7: return f == 130 || f == 185 || f == 195;
  case 9: return f == 3 || f == 6;
  case 10: return f == 50 || f == 100;
  }
  return 0;
}

// KEY_LEFT 1, KEY_RIGHT 2, KEY_UP 3, KEY_DOWN 4, KEY_QUIT 5, KEY_ENTER 6,
// KEY_VIEW 7, KEY_BRAKE 8, KEY_WANTED 9, KEY_TIME 10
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
  case 9: return keyIsDown['w'];
  case 10: return keyIsDown['t'];
  }
  return 0;
}

int scriptWadLoad(uint8_t *dst, int maxlen) {
  int n = sizeof(tramWad) < (size_t)maxlen ? sizeof(tramWad) : maxlen;
  memcpy(dst, tramWad, n);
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

// Around the window: dusk blue fading to black, a gilt frame and a cream one.
static void paintBackdrop() {
  for (int y = 0; y < 480; y++) {
    uint16_t c = windowed ? rgb565(22 - y / 22, 28 - y / 18, 66 - y / 8) : 0;
    uint16_t *row = frame_buffer + y * 800;
    for (int x = 0; x < 800; x++)
      row[x] = c;
  }
  if (!windowed)
    return;
  const int frames[2][2] = {{3, 0}, {7, 1}};
  for (int f = 0; f < 2; f++) {
    int d = frames[f][0];
    uint16_t c = frames[f][1] ? rgb565(244, 240, 226) : rgb565(255, 206, 84);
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
    printf("tour done: arrows (or Z Q S D), Space brakes, Enter gets in or out, V the view, W a star, T three hours on, Escape the title screen\n");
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

char tramway[] = R"EOF(// ============================================================
// TRAMWAY: OLD TOWN
// A city sandbox in the manner of GT 32 (examples/matouch/CitySandbox), in
// the old centre of a northern European city: gabled houses with shop
// fronts, cobbles, trams on their rails, a belfry over the great square.
// Drive a hot hatch or walk; traffic, trams, people, the police, missions,
// day and night. 400x240 RGB565, drawn straight into the panel's frame buffer.
//
// What is new against GT 32:
//   - models are meshes of polygons (sloping bonnets, leaning glass, round
//     wheels), read from the art file with the order to draw their faces in
//     from 96 directions, so nothing is sorted while the game runs;
//   - streets are rows of houses, each with its windows, shop front, gable
//     and roof, drawn in three passes (what sticks out, the fronts, the roofs);
//   - the road is cobbled: a small pattern cast on the ground near the camera;
//   - every object of the street is put in order against the blocks of houses
//     by which side of their fronts it stands on.
//
// Language subset, as in GT 32: int / uint8_t / uint16_t globals and arrays,
// define with one numeric token, if / else / for / while, functions defined
// before use, at most 6 parameters. No struct, switch, ternary, macro, float
// or local arrays. Signed values are divided, never shifted. && and || are
// not used.
//
// Fixed point: world and camera space are 24.8 (256 = 1 unit, about 0.5 m),
// sin/cos are 2.12 (4096 = 1.0), angles are 0..1023 for a full turn.
// ============================================================

// ===== BINDINGS: the same as GT 32's =====
external uint16_t fb[384000];                     // the panel's frame buffers (800 wide), drawn straight into
external int frameOffset();                        // where pixel (0, 0) of this frame goes in fb
external void present();                          // show the frame
external int millis();                            // milliseconds since boot
external int keyDown(int key);                    // 1 while the key is held
external int wadLoad(uint8_t *dst, int maxlen);   // reads tram.wad, returns its byte count
external void setWindow(int on);                  // 1: a 400x240 window, 0: full screen

// ===== 1. CONSTANTS =====
// --- screen and camera ---
#define SCR_W 400
// the panel's rows are 800 pixels apart; its colours are RGB565 with the two bytes swapped
#define FB_W 800
#define SCR_H 240
#define HALF_W 200
#define HORIZON 96
#define FOCAL 250
#define NEAR_Z 640
// --- the town's layout (24.8): 12 x 12 blocks, a street every 76 units ---
#define CITY_N 12
#define PITCH 19456
#define HALF_PITCH 9728
#define ROAD_HALF 1792
#define PAD 15872
// the houses stand 4 units back from the road, round a square of 54 units
#define H0 2816
#define H1 16640
#define HSPAN 13824
#define HDEPTH 3072
#define CITY_MIN 2048
#define CITY_MAX 231424
// --- draw distance, fog, level of detail ---
#define VIEW_R 3
#define DRAW_DIST 56320
#define FOG_START 15000
#define FOG_SPAN 40000
#define BLOCK_RAD 13800
#define CULL_MARGIN 90000
// houses, by the square of their distance in units: whole, plainer, bare
#define D2_HOUSE0 1024
#define D2_HOUSE1 5184
#define D2_HOUSE2 16900
// models: cars and trams, people, street furniture
#define D2_CAR0 576
#define D2_CAR1 4096
#define D2_CAR2 25600
#define D2_PED0 225
#define D2_PED1 1600
#define D2_PED2 8100
#define D2_PROP0 900
#define D2_PROP1 3600
#define D2_PROP2 12100
#define D2_MARKS 8100
// the cobbles are cast on the ground nearer than this (24.8), finer nearer than COBBLE_FINE; 0: plain road
#define COBBLE_Z 9216
#define COBBLE_FINE 3584
// --- polygons a frame: past each, something plainer is drawn ---
#define DETAIL_BUDGET 700
#define WIN_BUDGET 900
#define PROP_BUDGET 1050
#define MAX_POLY 1200
// --- controls and timing ---
#define KEY_LEFT 1
#define KEY_RIGHT 2
#define KEY_UP 3
#define KEY_DOWN 4
#define KEY_QUIT 5
#define KEY_ENTER 6
#define KEY_VIEW 7
#define KEY_BRAKE 8
#define KEY_WANTED 9
#define KEY_TIME 10
#define TICK_MS 33
#define WAD_MAX 327680
// --- colours of the art file (tools/mkwad.py) ---
#define NCOL 120
#define C_COBBLE 0
#define C_PAVE 1
#define C_COBBLE_L 2
#define C_COBBLE_D 3
#define C_WHITE 4
#define C_WATER 5
#define C_LEAF 7
#define C_IRON 8
#define C_LAMP 9
#define C_GLASS 10
#define C_GLASS_L 11
#define C_WALL0 12
#define C_TRIM 22
#define C_SLATE 23
#define C_WOOD0 24
#define C_GOLD 29
#define C_STALL 30
#define C_FLOWER 31
#define C_RAIL 36
#define C_MORTAR 37
#define C_PLAZA 38
#define C_CHIMNEY 39
#define C_PAINT 40
#define C_HEAD 46
#define C_TAIL 47
#define C_STRIPE_W 49
#define C_STRIPE_Y 50
#define C_FLAP 51
#define C_RALLY 52
#define C_TRAM_W 57
#define C_VAN_SIGN 58
#define C_SKIN 60
#define C_HAIR 65
#define C_TOP 70
#define C_LOW 71
#define C_HEM 72
#define C_HAT 73
#define C_SCARF 74
#define C_BAG 75
#define C_CLOTH0 78
#define C_LIT 90
#define C_POOL 91
#define C_BEAM 92
#define C_GREEN 93
#define C_YELLOW 94
#define C_RED 95
#define C_GREEN_L 96
#define C_AMBER 97
#define C_BLUE 98
#define C_HEAD_LIT 99
#define C_TAIL_LIT 100
#define C_PAPER 101
#define C_OFF 103
#define C_RALLY_K 104
#define C_BAR 105
#define C_BAR_L 106
#define C_BAR_R 107
#define C_TL 108
#define C_MARK 114
#define C_MCAP 115
#define C_SHADOW 116
#define C_SKYLINE 117
#define HIDE 255
// --- models of the art file: the first of each one's levels of detail ---
#define M_HATCH 0
#define M_VAN 3
#define M_TRAM 6
#define M_SCOOTER 9
#define M_MAN 12
#define M_WOMAN 15
#define M_TREE 18
#define M_LAMP 21
#define M_TLIGHT 24
#define M_STALL 25
#define M_TABLE 28
#define M_BENCH 31
#define M_FOUNTAIN 33
#define M_STOP 35
#define M_BUNTING 38
#define M_POLES 40
#define M_BELFRY 41
#define M_MARKER 44

// ===== 2. MATHS TABLES AND ASSETS (filled from the art file) =====
uint8_t wad[327680];
int sinT[1024];
uint16_t pal[4800];     // 120 colours x 5 shades x 8 depths of fog
uint16_t skyC[8];
uint16_t rowCol[240];
uint8_t font[448];      // 5x7 characters 32..95
uint8_t colRGB[360];    // the colours' r g b by day: relit by the time of day
uint8_t glowT[120];     // 1: a light, the night does not dim it
uint8_t cobT[320];      // the cobbles: 16 x 16 fine, then 8 x 8 coarse
uint8_t skyH[256];      // the far town against the sky, round the horizon
uint8_t recol[256];     // colour substitutions for the next model; HIDE leaves a face out

int camX = 0;
int camZ = 0;
int camA = 0;
int camH = 1792;   // camera height, 24.8: set by the view
int sinA = 0;
int cosA = 4096;
int tX = 0;
int tZ = 0;
int polyCount = 0;
int seed = 20261210;

// Pseudo random 0..n-1 from the fixed seed.
int rnd(int n) {
  int r;
  seed = seed * 1103515245 + 12345;
  r = (seed >> 16) & 32767;
  return r % n;
}

// Stateless hash 0..32767 of two small integers.
int hash2(int a, int b) {
  int v;
  v = a * 7919 + b * 104729 + 12345;
  v = v * 1103515245 + 12345;
  return (v >> 16) & 32767;
}

// Unsigned 16-bit little-endian read from the WAD buffer.
int rd16(int o) {
  int v;
  v = wad[o];
  v = v + wad[o + 1] * 256;
  return v;
}

// 32-bit little-endian read from the WAD buffer.
int rd32(int o) {
  return rd16(o) + rd16(o + 2) * 65536;
}

// Offset of the lump whose name starts with the four given characters, 0 if absent.
int findLump(int a, int b, int c, int d) {
  int n;
  int o;
  n = rd16(4);
  for (int i = 0; i < n; i++) {
    o = 8 + i * 16;
    if (wad[o] == a) {
      if (wad[o + 1] == b) {
        if (wad[o + 2] == c) {
          if (wad[o + 3] == d) {
            return rd32(o + 8);
          }
        }
      }
    }
  }
  return 0;
}

// Signed 16-bit read from the art file.
int rds16(int o) {
  int v;
  v = rd16(o);
  if (v >= 32768) v = v - 65536;
  return v;
}

// --- the models ---
// Corners are kept as x y z + 32768 and a group (1: the sprung body of a car,
// 2 and 3: the limbs that swing as a person walks); faces stay in the art
// file (24 bytes each: corner count, colour, shade and two-sided bit, normal,
// then the corners' numbers, copied to mfv); then come the orders, one byte a
// face: 3 heights of the camera x 32 directions round (16 for a model only
// seen from afar).
uint16_t mvx[4400];
uint16_t mvy[4400];
uint16_t mvz[4400];
uint8_t mvg[4400];
uint16_t mfv[18000];
int mVB[48];      // first corner
int mNV[48];
int mNF[48];
int mFB[48];      // first face in mfv
int mFO[48];      // the faces' records in wad
int mOO[48];      // the orders in wad
int mYM[48];      // half height, for the camera's height class
int mNY[48];      // directions round: 32 or 16
int meshN = 0;

// Reads every model of the MESH lump at o. Returns 1 when they fit.
int loadMeshes(int o) {
  int n;
  int q;
  int nv;
  int nf;
  int vb;
  int fbs;
  n = rd16(o);
  if (n > 48) return 0;
  vb = 0;
  fbs = 0;
  for (int m = 0; m < n; m++) {
    q = o + rd32(o + 2 + m * 4);
    nv = rd16(q);
    nf = rd16(q + 2);
    if (vb + nv > 4400) return 0;
    if (fbs + nf > 2250) return 0;
    mVB[m] = vb;
    mNV[m] = nv;
    mNF[m] = nf;
    mFB[m] = fbs;
    mYM[m] = rds16(q + 4);
    mNY[m] = rd16(q + 8);
    q = q + 12;
    for (int i = 0; i < nv; i++) {
      mvx[vb + i] = rds16(q) + 32768;
      mvy[vb + i] = rds16(q + 2) + 32768;
      mvz[vb + i] = rds16(q + 4) + 32768;
      mvg[vb + i] = wad[q + 6];
      q = q + 8;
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
  meshN = n;
  return 1;
}

// Loads the colours, the tables and the models. Returns 1 on success.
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
  for (int i = 0; i < 360; i++) colRGB[i] = wad[o + i];
  o = findLump(71, 76, 79, 87);
  if (o == 0) return 0;
  for (int i = 0; i < NCOL; i++) glowT[i] = wad[o + i];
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
  o = findLump(67, 79, 66, 84);
  if (o == 0) return 0;
  for (int i = 0; i < 320; i++) cobT[i] = wad[o + i];
  o = findLump(83, 75, 89, 76);
  if (o == 0) return 0;
  for (int i = 0; i < 256; i++) skyH[i] = wad[o + i];
  o = findLump(77, 69, 83, 72);
  if (o == 0) return 0;
  if (loadMeshes(o) == 0) return 0;
  for (int i = 0; i < 256; i++) recol[i] = i;
  return 1;
}

// ===== 3. THE TOWN =====
// A block is 0 houses round a yard, 1 a square, 2 the river (the west
// column), 3 the great square with the cloth hall and its belfry. Blocks are
// numbered iz * 16 + ix. Each block of houses has four rows of four houses:
// side 0 looks south (-z), 1 east (+x), 2 north (+z), 3 west (-x); a house is
// b * 16 + side * 4 + k.
#define BELFRY_B 85
uint8_t blkType[192];
uint8_t sqKind[192];    // a square: 0 a market, 1 a fountain and café tables
uint8_t hsU[3072];      // where the house starts along its row, in 64ths of 24.8 (the row ends at 216)
uint8_t hsFl[3072];     // upper floors: 2 or 3, a few with 4
uint8_t hsCol[3072];    // the wall's colour
uint8_t hsGab[3072];    // 0 a stepped gable, 1 a neck gable, 2 a pointed one, 3 eaves to the street
uint8_t hsShop[3072];   // 0 a house door, else the colour of the shop's woodwork
uint8_t hsBits[3072];   // 1 an awning, 2 a hanging sign, 4 window boxes, 8 a lantern, 16 a chimney

// the corner each end of a row stands on: SW 0, SE 1, NE 2, NW 3
int cornerOf[8] = {0, 1, 1, 2, 3, 2, 0, 3};

void genCity() {
  int b;
  int i;
  int t;
  int c;
  int last;
  int h;
  for (int iz = 0; iz < CITY_N; iz++) {
    for (int ix = 0; ix < CITY_N; ix++) {
      b = iz * 16 + ix;
      t = 0;
      if (ix == 0) {
        t = 2;
      } else {
        if (rnd(100) < 13) t = 1;
      }
      // the streets round the start stay built up
      if (ix >= 5) {
        if (ix <= 6) {
          if (iz >= 2) {
            if (iz <= 4) t = 0;
          }
        }
      }
      if (b == BELFRY_B) t = 3;
      blkType[b] = t;
      sqKind[b] = rnd(2);
      for (int s = 0; s < 4; s++) {
        last = 0 - 1;
        for (int k = 0; k < 4; k++) {
          i = b * 16 + s * 4 + k;
          hsU[i] = k * 54;
          if (k > 0) hsU[i] = k * 54 - 6 + rnd(13);
          hsFl[i] = 2 + rnd(2);
          if (rnd(8) == 0) hsFl[i] = 4;
          c = 12 + rnd(10);
          if (c == last) c = 12 + (c - 11) % 10;
          last = c;
          hsCol[i] = c;
          hsGab[i] = rnd(3);
          if (rnd(5) == 0) hsGab[i] = 3;
          hsShop[i] = 0;
          if (rnd(100) < 72) hsShop[i] = 24 + rnd(5);
          hsBits[i] = rnd(32);
        }
      }
      // a corner house is one house on both its streets: eaves to the street, one colour, one height
      for (int s = 0; s < 4; s++) {
        for (int e = 0; e < 2; e++) {
          i = b * 16 + s * 4 + e * 3;
          h = hash2(b, 100 + cornerOf[s * 2 + e]);
          hsCol[i] = 12 + h % 10;
          hsFl[i] = 2 + (h / 16) % 2;
          hsGab[i] = 3;
        }
      }
    }
  }
}

// ===== 4. RENDERER =====
#define FOCAL16 16384000
int spanL[240];
int spanR[240];
int px[12];
int py[12];
int ax[4];
int az[4];
int ox[12];
int oy[12];
int oz[12];

// World point to camera space: tX is right, tZ is forward.
void toCam(int wx, int wz) {
  int dx;
  int dz;
  dx = wx - camX;
  dz = wz - camZ;
  tX = (dx * cosA - dz * sinA) / 4096;
  tZ = (dx * sinA + dz * cosA) / 4096;
}

// Fog level 0..7 for a camera-space depth.
int fogOf(int z) {
  int f;
  if (z <= FOG_START) return 0;
  f = ((z - FOG_START) * 8) / FOG_SPAN;
  if (f > 7) f = 7;
  return f;
}

// --- front to back: a coverage mask ---
// The frame is drawn nearest first: each pixel is written once, by the first
// polygon that reaches it (the frame buffer is in PSRAM, where every write
// costs). One bit a pixel, 32 to a word; whole words are skipped or filled
// at once. Every drawing sequence runs in the reverse of the painter's
// order, so the picture is the painter's.
int cov[3000];
int fbo = 0;            // fb index of pixel (0, 0) for this frame

void clearCov() {
  for (int i = 0; i < 3000; i++) cov[i] = 0;
}

// Pixels b to e - 1 (offsets into fb) in colour c, where not covered yet:
// a word of the mask at a time, its free pixels as (span bits) - (span bits
// & covered bits); none free: skipped, all free: one run.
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

// Fills the convex polygon in px/py (n vertices, any order around the outline).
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
  if (ymin >= SCR_H) return;
  if (xmax <= 0) return;
  if (xmin >= SCR_W) return;
  if (ymin < 0) ymin = 0;
  if (ymax > SCR_H) ymax = SCR_H;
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

// the time of day (section 4b) and the night's stars
int light[13];          // the current values, as in a keyframe
int clockMin = 960;     // 16:00
int clockSub = 0;
int night = 0;          // 1 when windows, lamps and headlights are on
int starA[60];
int starY[60];

// A walker's looks, from a random sequence of their own (the city's stays as
// it was): man or woman, skin, hair, trousers or skirt (the top is walkShirt).
int lookSeed = 4242;

int lookRnd(int n) {
  lookSeed = lookSeed * 1103515245 + 12345;
  return ((lookSeed / 65536) & 32767) % n;
}

// Precomputes the ground colour of every screen row (depth only depends on the row).
void initRows() {
  int z;
  for (int y = 0; y < SCR_H; y++) {
    if (y <= HORIZON) {
      rowCol[y] = skyC[6];
    } else {
      z = (camH * FOCAL) / (y - HORIZON);
      rowCol[y] = pal[fogOf(z)];
    }
  }
}

// ===== 4b. DAY AND NIGHT =====
// A day lasts 12 minutes: the clock moves 2 minutes a second. The light, its
// tint, the fog and the sky follow keyframes; the palette is recomputed from
// the WAD's base colours whenever the clock moves. Lamps, lights, lit windows
// and markers glow: the light does not dim them.
// keyframes: time in minutes, then light, tint r g b, fog r g b, sky top r g b, sky horizon r g b
int keyT[8] = {0, 300, 390, 480, 1050, 1140, 1230, 1440};
int keyV[104] = {60, 190, 205, 256, 16, 20, 40, 2, 4, 14, 16, 20, 40,
                 60, 190, 205, 256, 16, 20, 40, 2, 4, 14, 16, 20, 40,
                 170, 256, 200, 170, 220, 170, 150, 60, 80, 150, 240, 170, 140,
                 256, 256, 250, 240, 211, 218, 220, 104, 138, 178, 226, 232, 234,
                 256, 256, 250, 240, 211, 218, 220, 104, 138, 178, 226, 232, 234,
                 170, 256, 190, 150, 230, 150, 110, 70, 60, 130, 250, 140, 90,
                 60, 190, 205, 256, 16, 20, 40, 2, 4, 14, 16, 20, 40,
                 60, 190, 205, 256, 16, 20, 40, 2, 4, 14, 16, 20, 40};
int shade256[5] = {256, 230, 200, 169, 138};

int rgbC(int r, int g, int b) {
  int v;
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  v = (r / 8) * 2048 + (g / 4) * 32 + b / 8;
  return (v & 255) * 256 + v / 256;
}

int glows(int c) {
  return glowT[c];
}

// The light at clockMin, then the palette, the sky and the ground rows.
void relight() {
  int k;
  int u;
  int span;
  int a;
  int b;
  int lr;
  int lg;
  int lb;
  int r;
  int g;
  int bl;
  int t;
  int o;
  k = 0;
  while (keyT[k + 1] <= clockMin) k++;
  if (k > 6) k = 6;
  span = keyT[k + 1] - keyT[k];
  u = ((clockMin - keyT[k]) * 256) / span;
  for (int i = 0; i < 13; i++) {
    a = keyV[k * 13 + i];
    b = keyV[k * 13 + 13 + i];
    light[i] = a + ((b - a) * u) / 256;
  }
  night = 0;
  if (light[0] < 200) night = 1;
  lr = (light[0] * light[1]) / 256;
  lg = (light[0] * light[2]) / 256;
  lb = (light[0] * light[3]) / 256;
  for (int c = 0; c < NCOL; c++) {
    for (int sh = 0; sh < 5; sh++) {
      r = (colRGB[c * 3] * shade256[sh]) / 256;
      g = (colRGB[c * 3 + 1] * shade256[sh]) / 256;
      bl = (colRGB[c * 3 + 2] * shade256[sh]) / 256;
      if (glows(c) == 0) {
        r = (r * lr) / 256;
        g = (g * lg) / 256;
        bl = (bl * lb) / 256;
      }
      o = (c * 5 + sh) * 8;
      for (int f = 0; f < 8; f++) {
        t = (f * 256) / 7;
        pal[o + f] = rgbC(r + ((light[4] - r) * t) / 256, g + ((light[5] - g) * t) / 256, bl + ((light[6] - bl) * t) / 256);
      }
    }
  }
  for (int i = 0; i < 6; i++) {
    t = (i * 256) / 5;
    skyC[i] = rgbC(light[7] + ((light[10] - light[7]) * t) / 256, light[8] + ((light[11] - light[8]) * t) / 256, light[9] + ((light[12] - light[9]) * t) / 256);
  }
  skyC[6] = rgbC(light[4], light[5], light[6]);
  initRows();
}

// The clock: two minutes a second (a step is 1/30 s).
void clockStep() {
  clockSub++;
  if (clockSub >= 15) {
    clockSub = 0;
    clockMin++;
    if (clockMin >= 1440) clockMin = 0;
    relight();
  }
}

// --- stars, for the night sky ---

void initStars() {
  for (int i = 0; i < 60; i++) {
    starA[i] = lookRnd(1024);
    starY[i] = 2 + lookRnd(HORIZON - 30);
  }
}

// Draws the horizontal quad held in ax/az (camera space) at height y,
// clipped against the near plane.
void flatCam(int y, int ci, int sh) {
  int m;
  int j;
  int ina;
  int inb;
  int t;
  int s;
  int zs;
  m = 0;
  zs = 0;
  for (int i = 0; i < 4; i++) {
    j = i + 1;
    if (j == 4) j = 0;
    ina = 0;
    if (az[i] >= NEAR_Z) ina = 1;
    inb = 0;
    if (az[j] >= NEAR_Z) inb = 1;
    if (ina == 1) {
      ox[m] = ax[i];
      oz[m] = az[i];
      m++;
    }
    if (ina != inb) {
      t = ((NEAR_Z - az[i]) * 1024) / (az[j] - az[i]);
      ox[m] = ax[i] + ((ax[j] - ax[i]) * t) / 1024;
      oz[m] = NEAR_Z;
      m++;
    }
  }
  if (m < 3) return;
  for (int k = 0; k < m; k++) {
    s = FOCAL16 / oz[k];
    px[k] = HALF_W + (ox[k] * FOCAL) / oz[k];
    py[k] = HORIZON - ((y - camH) * s) / 65536;
    zs = zs + oz[k];
  }
  fillPoly(m, pal[(ci * 5 + sh) * 8 + fogOf(zs / m)]);
}

// Loads the axis-aligned world rectangle into ax/az as camera-space corners.
void setQuad(int x0, int z0, int x1, int z1) {
  toCam(x0, z0);
  ax[0] = tX;
  az[0] = tZ;
  toCam(x1, z0);
  ax[1] = tX;
  az[1] = tZ;
  toCam(x1, z1);
  ax[2] = tX;
  az[2] = tZ;
  toCam(x0, z1);
  ax[3] = tX;
  az[3] = tZ;
}

// Squared distance in whole units from the camera to a world point.
int dist2(int wx, int wz) {
  int dx;
  int dz;
  dx = (wx - camX) / 256;
  dz = (wz - camZ) / 256;
  return dx * dx + dz * dz;
}

// --- a polygon anywhere in space ---
// Its corners in camera space (x right, y up from the camera's height, z
// forward) in gx/gy/gz: clipped against the near plane, projected, filled.
int gx[12];
int gy[12];
int gz[12];
int gn = 0;

void poly3(int n, int ci, int sh) {
  int m;
  int j;
  int ina;
  int inb;
  int t;
  int zs;
  int any;
  any = 0;
  for (int i = 0; i < n; i++) {
    if (gz[i] >= NEAR_Z) any = 1;
  }
  if (any == 0) return;
  m = 0;
  zs = 0;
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
    px[k] = HALF_W + (ox[k] * FOCAL) / oz[k];
    py[k] = HORIZON - (oy[k] * FOCAL) / oz[k];
    zs = zs + oz[k];
  }
  fillPoly(m, pal[(ci * 5 + sh) * 8 + fogOf(zs / m)]);
}

// ===== 5. MODELS =====
// The light comes from the south-east, high: a face's shade is its normal
// against it, 0 the brightest (a roof) to 4 (a wall turned away).
#define LIGHT_X 60
#define LIGHT_Y 107
#define LIGHT_Z 33
int tvx[560];
int tvy[560];
int tvz[560];
int mPitch = 0;         // the sprung body's pitch and roll, 24.8 per 2 units
int mRoll = 0;
int mSwing = 0;         // the limbs' swing, 24.8
int mBaseY = 0;         // the model's height above the ground

// Which of 32 directions round (x, z) lies in, from +z toward +x: each is
// 11.25 degrees wide, centred on its direction.
int sector32(int x, int z) {
  int ax0;
  int az0;
  int t;
  ax0 = x;
  if (ax0 < 0) ax0 = 0 - ax0;
  az0 = z;
  if (az0 < 0) az0 = 0 - az0;
  // keep the products in range
  while (ax0 + az0 > 1000000) {
    ax0 = ax0 / 2;
    az0 = az0 / 2;
  }
  // t: thirty-seconds of a turn from the z axis, 0 to 8
  if (az0 >= ax0) {
    t = 0;
    if (ax0 * 1024 > az0 * 101) t = 1;
    if (ax0 * 1024 > az0 * 311) t = 2;
    if (ax0 * 1024 > az0 * 547) t = 3;
    if (ax0 * 1024 > az0 * 840) t = 4;
  } else {
    t = 8;
    if (az0 * 1024 > ax0 * 101) t = 7;
    if (az0 * 1024 > ax0 * 311) t = 6;
    if (az0 * 1024 > ax0 * 547) t = 5;
    if (az0 * 1024 > ax0 * 840) t = 4;
  }
  if (x >= 0) {
    if (z >= 0) return t;
    return 16 - t;
  }
  if (z < 0) return 16 + t;
  return (32 - t) & 31;
}

// Model m at (cx, cz) turned by heading a. Its faces come in the order
// stored for the direction the camera sees it from, nearest first, so each
// pixel is written once and nothing is sorted here; a face turned away is
// skipped, a colour recol sends to HIDE too.
void drawMesh(int m, int cx, int cz, int a) {
  int s;
  int c;
  int clx;
  int cly;
  int clz;
  int llx;
  int llz;
  int lx;
  int ly;
  int lz;
  int g;
  int wx;
  int wz;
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
  int hi;
  int lo;
  s = sinT[a];
  c = sinT[(a + 256) & 1023];
  // the camera and the light in the model's own space
  wx = camX - cx;
  wz = camZ - cz;
  clx = (wx * c - wz * s) / 4096;
  clz = (wx * s + wz * c) / 4096;
  cly = camH - mBaseY;
  llx = (LIGHT_X * c - LIGHT_Z * s) / 4096;
  llz = (LIGHT_X * s + LIGHT_Z * c) / 4096;
  // the stored order for this direction: 32 (or 16) round, 3 heights
  hi = clx;
  if (hi < 0) hi = 0 - hi;
  lo = clz;
  if (lo < 0) lo = 0 - lo;
  if (lo > hi) {
    d = hi;
    hi = lo;
    lo = d;
  }
  hi = hi + (lo * 3) / 8;
  d = cly - mYM[m];
  o = sector32(clx, clz);
  g = mNY[m];
  if (g == 16) o = ((o + 1) / 2) & 15;
  if (d * 13 > hi * 3) o = o + g;
  if (d * 5 > hi * 3) o = o + g;
  nf = mNF[m];
  oo = mOO[m] + o * nf;
  // the corners, to camera space
  vb = mVB[m];
  nv = mNV[m];
  for (int i = 0; i < nv; i++) {
    // (the unsigned values go into an int before anything is taken off them)
    lx = mvx[vb + i];
    lx = lx - 32768;
    ly = mvy[vb + i];
    ly = ly - 32768;
    lz = mvz[vb + i];
    lz = lz - 32768;
    g = mvg[vb + i];
    if (g == 1) ly = ly + (lz * mPitch + lx * mRoll) / 512;
    if (g == 2) lz = lz + mSwing;
    if (g == 3) lz = lz - mSwing;
    wx = cx + (lx * c + lz * s) / 4096 - camX;
    wz = cz + (lz * c - lx * s) / 4096 - camZ;
    tvx[i] = (wx * cosA - wz * sinA) / 4096;
    tvz[i] = (wx * sinA + wz * cosA) / 4096;
    tvy[i] = ly + mBaseY - camH;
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
      lx = mvx[i0];
      ly = mvy[i0];
      lz = mvz[i0];
      d = nx * (clx - lx + 32768) + ny * (cly - ly + 32768) + nz * (clz - lz + 32768);
      sh = nx * llx + ny * LIGHT_Y + nz * llz;
      g = wad[o + 2];
      if (g >= 128) {
        // seen from both sides
        g = g - 128;
        if (d < 0) {
          d = 0 - d;
          sh = 0 - sh;
        }
        if (d == 0) d = 1;
      }
      if (d > 0) {
        n = wad[o];
        for (int k = 0; k < n; k++) {
          i0 = mfv[f8 + f * 8 + k];
          gx[k] = tvx[i0];
          gy[k] = tvy[i0];
          gz[k] = tvz[i0];
        }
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
        sh = sh + g;
        if (sh > 4) sh = 4;
        poly3(n, col, sh);
      }
    }
  }
}

// ===== 6. HOUSES =====
// A row of houses is drawn in its own frame: u along the row from its first
// house, d out from the fronts into the street (negative: behind them, the
// roofs), y up. The frame is set once a row; every piece is a few corners.
#define GF 1792
#define FH 1408
int rOx = 0;            // the row's origin in camera space
int rOz = 0;
int raX = 0;            // one unit along the row, in camera space (2.12)
int raZ = 0;
int roX = 0;            // one unit out from the fronts
int roZ = 0;
int rWx = 0;            // the origin in the world, and the row's side
int rWz = 0;
int rSide = 0;
int rCamU = 0;          // the camera in the row's frame
int rCamD = 0;
int rShade = 0;         // the fronts' shade, then the faces looking back and on along the row
int rShLo = 0;
int rShHi = 0;
int rD = 0;             // how far out the next flat pieces stand
int rowAx[4] = {1, 0, 1, 0};
int rowAz[4] = {0, 1, 0, 1};
int rowOx[4] = {0, 1, 0, -1};
int rowOz[4] = {-1, 0, 1, 0};
int rowSh[4] = {3, 1, 2, 4};
int rowShLo[4] = {4, 3, 4, 3};
int rowShHi[4] = {1, 2, 1, 2};

// The frame of side s of the block whose cell starts at (wx, wz).
void setRow(int wx, int wz, int s) {
  rWx = wx + H0;
  rWz = wz + H0;
  if (s == 1) rWx = wx + H1;
  if (s == 2) rWz = wz + H1;
  toCam(rWx, rWz);
  rOx = tX;
  rOz = tZ;
  raX = rowAx[s] * cosA - rowAz[s] * sinA;
  raZ = rowAx[s] * sinA + rowAz[s] * cosA;
  roX = rowOx[s] * cosA - rowOz[s] * sinA;
  roZ = rowOx[s] * sinA + rowOz[s] * cosA;
  rCamU = (camX - rWx) * rowAx[s] + (camZ - rWz) * rowAz[s];
  rCamD = (camX - rWx) * rowOx[s] + (camZ - rWz) * rowOz[s];
  rSide = s;
  rShade = rowSh[s];
  rShLo = rowShLo[s];
  rShHi = rowShHi[s];
  rD = 0;
}

// A corner at (u, d, y) of the row's frame, added to the polygon being built.
void rpt(int u, int d, int y) {
  gx[gn] = rOx + (u * raX + d * roX) / 4096;
  gz[gn] = rOz + (u * raZ + d * roZ) / 4096;
  gy[gn] = y - camH;
  gn++;
}

// A flat piece on the fronts (rD out from them): u0..u1, y0..y1.
void rquad(int u0, int u1, int y0, int y1, int ci, int sh) {
  gn = 0;
  rpt(u0, rD, y0);
  rpt(u1, rD, y0);
  rpt(u1, rD, y1);
  rpt(u0, rD, y1);
  poly3(4, ci, sh);
}

int bxU0 = 0;
int bxU1 = 0;
int bxD0 = 0;
int bxD1 = 0;

// A box in the row's frame, bxU0..bxU1 along and bxD0..bxD1 out, y0..y1:
// the faces the camera can see.
void rbox(int y0, int y1, int ci) {
  int keep;
  keep = rD;
  if (camH > y1) {
    gn = 0;
    rpt(bxU0, bxD0, y1);
    rpt(bxU1, bxD0, y1);
    rpt(bxU1, bxD1, y1);
    rpt(bxU0, bxD1, y1);
    poly3(4, ci, 0);
  }
  if (camH < y0) {
    gn = 0;
    rpt(bxU0, bxD0, y0);
    rpt(bxU1, bxD0, y0);
    rpt(bxU1, bxD1, y0);
    rpt(bxU0, bxD1, y0);
    poly3(4, ci, 4);
  }
  if (rCamD > bxD1) {
    rD = bxD1;
    rquad(bxU0, bxU1, y0, y1, ci, rShade);
    rD = keep;
  }
  if (rCamU < bxU0) {
    gn = 0;
    rpt(bxU0, bxD0, y0);
    rpt(bxU0, bxD1, y0);
    rpt(bxU0, bxD1, y1);
    rpt(bxU0, bxD0, y1);
    poly3(4, ci, rShLo);
  }
  if (rCamU > bxU1) {
    gn = 0;
    rpt(bxU1, bxD0, y0);
    rpt(bxU1, bxD1, y0);
    rpt(bxU1, bxD1, y1);
    rpt(bxU1, bxD0, y1);
    poly3(4, ci, rShHi);
  }
}

// --- one house ---
int hId = 0;
int hU0 = 0;
int hU1 = 0;
int hW = 0;
int hMid = 0;
int hFl = 0;
int hH = 0;             // the eave's height
int hCol = 0;
int hGab = 0;
int hShop = 0;
int hBits = 0;
int hNb = 0;            // windows a floor
int hRise = 0;          // the roof's height above the eave
int hLod = 0;           // 0 whole, 1 plainer, 2 bands for windows, 3 a wall and its gable

// House k of side s of block b: its place, and how it is to be drawn from
// where the camera is. 0 when it is out of sight.
int setHouse(int b, int s, int k) {
  int i;
  int wx;
  int wz;
  int d;
  i = b * 16 + s * 4 + k;
  hId = i;
  hU0 = hsU[i] * 64;
  hU1 = HSPAN;
  if (k < 3) hU1 = hsU[i + 1] * 64;
  hW = hU1 - hU0;
  hMid = (hU0 + hU1) / 2;
  wx = rWx + rowAx[s] * hMid;
  wz = rWz + rowAz[s] * hMid;
  toCam(wx, wz);
  if (tZ < 0 - 2048) return 0;
  if (tX * 5 - tZ * 4 > 20000) return 0;
  if (0 - tX * 5 - tZ * 4 > 20000) return 0;
  hFl = hsFl[i];
  hH = GF + hFl * FH;
  hCol = hsCol[i];
  hGab = hsGab[i];
  hShop = hsShop[i];
  hBits = hsBits[i];
  hNb = 2;
  if (hW >= 3300) hNb = 3;
  hRise = 1600;
  if (hGab == 1) hRise = 1300;
  if (hGab == 2) hRise = (hW * 6) / 10;
  if (hGab == 3) hRise = 1200;
  d = dist2(wx, wz);
  hLod = 3;
  if (d < D2_HOUSE2) hLod = 2;
  if (d < D2_HOUSE1) hLod = 1;
  if (d < D2_HOUSE0) hLod = 0;
  // a busy frame: plainer from nearer
  if (polyCount > DETAIL_BUDGET) {
    if (hLod == 0) hLod = 1;
  }
  if (polyCount > WIN_BUDGET) {
    if (hLod < 2) hLod = 2;
  }
  if (polyCount > PROP_BUDGET) hLod = 3;
  return 1;
}

// A window: the glass, then its frame behind it.
void window(int c, int y0, int y1, int k) {
  int g;
  g = C_GLASS;
  if (((hId * 7 + k * 5) & 3) == 0) g = C_GLASS_L;
  if (night == 1) {
    if ((hId * 3 + k * 7) % 5 < 2) g = C_LIT;
  }
  rquad(c - 270, c + 270, y0, y1, g, rShade);
  if (hLod == 0) {
    rquad(c - 16, c + 16, y0, y1, C_TRIM, rShade);
    rquad(c - 350, c + 350, y0 - 70, y1 + 90, C_TRIM, rShade);
  }
}

// The gable, in the plane of the front, above the eave.
void gable() {
  int half;
  int y;
  if (hGab == 3) return;
  if (hLod == 3) {
    // from afar: a wedge of wall
    gn = 0;
    rpt(hU0, 0, hH);
    rpt(hU1, 0, hH);
    rpt(hMid, 0, hH + hRise);
    poly3(3, hCol, rShade);
    return;
  }
  if (hLod < 2) rquad(hMid - 150, hMid + 150, hH + 150, hH + 600, C_GLASS, rShade);
  if (hGab == 0) {
    // steps: four, each a fifth narrower, capped in stone
    for (int i = 3; i >= 0; i--) {
      half = (hW * (5 - i)) / 10;
      y = hH + i * 400;
      if (hLod == 0) rquad(hMid - half, hMid + half, y + 350, y + 400, C_TRIM, rShade);
      rquad(hMid - half, hMid + half, y, y + 400, hCol, rShade);
    }
    return;
  }
  if (hGab == 1) {
    // a neck: shoulders, a tall neck, a pediment
    gn = 0;
    rpt(hMid - (hW * 26) / 100, 0, hH + 1300);
    rpt(hMid + (hW * 26) / 100, 0, hH + 1300);
    rpt(hMid, 0, hH + 1650);
    poly3(3, C_TRIM, rShade);
    if (hLod == 0) rquad(hMid - (hW * 24) / 100, hMid + (hW * 24) / 100, hH + 1240, hH + 1300, C_TRIM, rShade);
    rquad(hMid - (hW * 22) / 100, hMid + (hW * 22) / 100, hH + 500, hH + 1300, hCol, rShade);
    gn = 0;
    rpt(hU0, 0, hH);
    rpt(hU1, 0, hH);
    rpt(hMid + (hW * 30) / 100, 0, hH + 500);
    rpt(hMid - (hW * 30) / 100, 0, hH + 500);
    poly3(4, hCol, rShade);
    return;
  }
  gn = 0;
  rpt(hU0, 0, hH);
  rpt(hU1, 0, hH);
  rpt(hMid, 0, hH + hRise);
  poly3(3, hCol, rShade);
}

// The front of the current house: everything in its plane, what lies on top
// first (the frame is drawn nearest first, each pixel once).
void houseFront() {
  int c;
  int y0;
  int y1;
  int g;
  if (hLod < 2) {
    for (int fl = 0; fl < hFl; fl++) {
      y0 = GF + fl * FH + 330;
      y1 = y0 + 820 - fl * 40;
      for (int j = 0; j < hNb; j++) {
        c = hU0 + (hW * (2 * j + 1)) / (2 * hNb);
        window(c, y0, y1, fl * 3 + j);
      }
    }
    if (hShop > 0) {
      // a shop: its window and glazed door in painted woodwork, a gilt name board
      g = C_GLASS;
      if (night == 1) {
        if ((hId & 3) != 0) g = C_LIT;
      }
      rquad(hU0 + 260, hU0 + (hW * 58) / 100, 260, 1230, g, rShade);
      rquad(hU0 + (hW * 66) / 100, hU1 - 260, 40, 1230, C_GLASS_L, rShade);
      if (hLod == 0) rquad(hU0 + 360, hU1 - 360, 1365, 1440, hShop, rShade);
      rquad(hU0 + 200, hU1 - 200, 1300, 1500, C_GOLD, rShade);
      rquad(hU0 + 90, hU1 - 90, 0, 1580, hShop, rShade);
    } else {
      // a house: its door in the first bay, a window in each of the others
      for (int j = 0; j < hNb; j++) {
        c = hU0 + (hW * (2 * j + 1)) / (2 * hNb);
        if (j == 0) {
          if (hLod == 0) rquad(c - 70, c + 70, 760, 1000, C_GLASS, rShade);
          rquad(c - 200, c + 200, 0, 1150, 26 + (hId & 1), rShade);
          if (hLod == 0) rquad(c - 270, c + 270, 0, 1240, C_TRIM, rShade);
        } else {
          window(c, 430, 1250, 15 + j);
        }
      }
    }
    if (hLod == 0) rquad(hU0, hU1, GF - 100, GF, C_TRIM, rShade);
  } else {
    if (hLod == 2) {
      if (polyCount < WIN_BUDGET) {
        // from farther: the windows of a floor as one band, the ground floor as another
        g = C_GLASS;
        for (int fl = 0; fl < hFl; fl++) {
          y0 = GF + fl * FH + 330;
          if (night == 1) {
            g = C_GLASS;
            if ((hId + fl) % 3 == 0) g = C_LIT;
          }
          rquad(hU0 + 420, hU1 - 420, y0, y0 + 780, g, rShade);
        }
        g = C_GLASS;
        if (hShop > 0) g = hShop;
        rquad(hU0 + 200, hU1 - 200, 100, 1400, g, rShade);
      }
    }
  }
  gable();
  if (hLod == 0) rquad(hU0, hU1, hH - 70, hH, C_TRIM, rShade);
  rquad(hU0, hU1, 0, hH, hCol, rShade);
}

// What stands out from the current house into the street: awning, hanging
// sign, lantern, window boxes.
void houseStickOut() {
  int c;
  int w;
  int y0;
  if (hLod > 1) return;
  if (hShop > 0) {
    if ((hBits & 1) == 1) {
      // an awning over the shop window: stripes, then the valance
      w = ((hW * 58) / 100 - 160) / 3;
      for (int k = 0; k < 3; k++) {
        c = hShop;
        if (k == 1) c = C_TRIM;
        if (hLod == 1) c = hShop;
        gn = 0;
        rpt(hU0 + 160 + k * w, 0, 1580);
        rpt(hU0 + 160 + k * w + w, 0, 1580);
        rpt(hU0 + 160 + k * w + w, 420, 1330);
        rpt(hU0 + 160 + k * w, 420, 1330);
        poly3(4, c, 1);
        if (hLod == 0) {
          rD = 420;
          rquad(hU0 + 160 + k * w, hU0 + 160 + k * w + w, 1250, 1330, c, rShade);
          rD = 0;
        }
      }
    }
  }
  if (hLod > 0) return;
  if ((hBits & 2) == 2) {
    // a sign hanging from an iron bracket
    bxU0 = hU1 - 190;
    bxU1 = hU1 - 150;
    bxD0 = 60;
    bxD1 = 330;
    rbox(1650, 1990, C_GOLD);
    bxD0 = 0;
    bxD1 = 340;
    rbox(1990, 2020, C_IRON);
  }
  if ((hBits & 8) == 8) {
    bxU0 = hU0 + 70;
    bxU1 = hU0 + 170;
    bxD0 = 60;
    bxD1 = 160;
    c = C_TRIM;
    if (night == 1) c = C_LAMP;
    rbox(1560, 1750, c);
    bxD0 = 0;
    rbox(1750, 1790, C_IRON);
  }
  if ((hBits & 4) == 4) {
    // boxes of flowers under the first floor's windows
    y0 = GF + 330;
    for (int j = 0; j < hNb; j++) {
      c = hU0 + (hW * (2 * j + 1)) / (2 * hNb);
      bxU0 = c - 300;
      bxU1 = c + 300;
      bxD0 = 0;
      bxD1 = 80;
      rbox(y0 - 60, y0 + 30, C_FLOWER + (hId + j) % 3);
      rbox(y0 - 160, y0 - 60, 28);
    }
  }
}

// Behind the current house's front: its roof, a chimney, and the wall that
// rises above a lower neighbour.
void houseRoof(int b, int s, int k) {
  int ua;
  int hn;
  int i;
  if (hLod == 3) return;
  if (hGab == 3) {
    // eaves to the street: a dormer, then the slope rising back
    if (hLod < 2) {
      rD = 0 - 260;
      rquad(hMid - 150, hMid + 150, hH + 220, hH + 560, C_GLASS, rShade);
      rquad(hMid - 250, hMid + 250, hH + 60, hH + 660, hCol, rShade);
      rD = 0;
      gn = 0;
      rpt(hMid - 300, 0 - 240, hH + 660);
      rpt(hMid + 300, 0 - 240, hH + 660);
      rpt(hMid + 300, 0 - 800, hH + 700);
      rpt(hMid - 300, 0 - 800, hH + 700);
      poly3(4, C_SLATE, 0);
    }
    gn = 0;
    rpt(hU0, 0, hH);
    rpt(hU1, 0, hH);
    rpt(hU1, 0 - 1400, hH + hRise);
    rpt(hU0, 0 - 1400, hH + hRise);
    poly3(4, C_SLATE, 1);
  } else {
    if (hLod < 2) {
      if ((hBits & 16) == 16) {
        bxU0 = hMid + 200;
        bxU1 = hMid + 520;
        bxD0 = 0 - 1700;
        bxD1 = 0 - 1380;
        rbox(hH + hRise / 2, hH + hRise + 380, C_CHIMNEY);
      }
    }
    // ridge away from the street: the slope turned toward the camera
    ua = hU1;
    i = rShHi;
    if (rCamU < hMid) {
      ua = hU0;
      i = rShLo;
    }
    gn = 0;
    rpt(ua, 0, hH);
    rpt(ua, 0 - HDEPTH, hH);
    rpt(hMid, 0 - HDEPTH, hH + hRise);
    rpt(hMid, 0, hH + hRise);
    poly3(4, C_SLATE, i - 1);
  }
  if (hLod > 1) return;
  // the side wall above a lower neighbour, on the camera's side
  if (rCamU < hU0) {
    if (k > 0) {
      i = b * 16 + s * 4 + k - 1;
      hn = GF + hsFl[i] * FH;
      if (hn < hH) {
        gn = 0;
        rpt(hU0, 0, hn);
        rpt(hU0, 0 - HDEPTH, hn);
        rpt(hU0, 0 - HDEPTH, hH);
        rpt(hU0, 0, hH);
        poly3(4, hCol, rShLo);
      }
    }
  }
  if (rCamU > hU1) {
    if (k < 3) {
      i = b * 16 + s * 4 + k + 1;
      hn = GF + hsFl[i] * FH;
      if (hn < hH) {
        gn = 0;
        rpt(hU1, 0, hn);
        rpt(hU1, 0 - HDEPTH, hn);
        rpt(hU1, 0 - HDEPTH, hH);
        rpt(hU1, 0, hH);
        poly3(4, hCol, rShHi);
      }
    }
  }
}

// The block of houses b, whose cell starts at (wx, wz): the rows whose
// fronts the camera is outside of, in three passes, each nearest first:
// what stands out into the street, the fronts, then the roofs behind them.
int rowSeen[4];

void drawHouses(int b, int wx, int wz) {
  int k;
  int n;
  n = 0;
  for (int s = 0; s < 4; s++) {
    setRow(wx, wz, s);
    rowSeen[s] = 0;
    if (rCamD > 0) {
      rowSeen[s] = 1;
      n++;
    }
  }
  if (n == 0) return;
  for (int pass = 0; pass < 3; pass++) {
    for (int s = 0; s < 4; s++) {
      if (rowSeen[s] == 1) {
        setRow(wx, wz, s);
        for (int j = 0; j < 4; j++) {
          k = j;
          if (rCamU > HSPAN / 2) k = 3 - j;
          if (setHouse(b, s, k) == 1) {
            if (pass == 0) houseStickOut();
            if (pass == 1) houseFront();
            if (pass == 2) houseRoof(b, s, k);
          }
        }
      }
    }
  }
}

// ===== 7. PLAYER, CAR AND COLLISIONS =====
// The player walks, or drives the car. Positions are 24.8, headings 0..1023
// (forward is (sin, cos), right is (cos, -sin)), speeds 24.8 per 30 Hz step.
// the car's collision radius
#define CAR_R 640
// the person's
#define PED_R 160
#define CAR_ACC 11
#define CAR_BRAKE 48
#define CAR_DRAG 6
// top speed: 2.2 units a step
#define CAR_MAX 560
#define CAR_REV 200
// heading change per step at full speed
#define CAR_TURN 18
#define WALK_STEP 96
#define WALK_TURN 14
// squared units: how close to the car to get in
#define ENTER_D2 64

int driving = 1;
int carX = 117632;
int carZ = 64368;
int carA = 0;
int carSpd = 0;
int carVA = 0;          // where the car is going, which lags where it points when it slides
int braking = 0;        // brake lights on
int bodyPitch = 0;      // the body's squat, dive and lean (smoothed, x8)
int bodyRoll = 0;
int pedX = 0;
int pedZ = 0;
int pedA = 0;
int view = 0;              // 0 chase, 1 far chase, 2 hood
int lastEnter = 0;
int lastView = 0;
int lastWanted = 0;
int lastTime = 0;
int bustedNow = 0;      // set by a bust, read by the missions
int cash = 0;
int killT = 0;          // how long the "+$" popup still shows
int popAmt = 50;        // its amount
int popRed = 0;         // 1: it was a red light
int lastCross = 0;      // 1 while the car is inside a crossing

// --- traffic: cars on the street grid, driving on the right ---
// A street runs along x = k * PITCH and z = k * PITCH, k 1..15. A car goes
// from crossing (nodeX, nodeZ) in direction 0 +x, 1 +z, 2 -x, 3 -z, npcT
// along the way, in the lane to the right of the middle.
#define NCARS 20
#define NPC_SPD 150
#define LANE 896
// how far ahead a car keeps clear, and how wide its lane is
#define NPC_GAP 2800
#define NPC_LAT 900
// steps waited before driving on anyway (two cars meeting at a crossing)
#define NPC_PATIENCE 60
int npcNX[20];
int npcNZ[20];
int npcDir[20];
int npcT[20];
int npcX[20];
int npcZ[20];
int npcA[20];
int npcWait[20];
int npcPaint[20];
int npcType[20];        // 0 a city car, 1 a van, 2 a scooter

// --- people on the pavements: each walks round one block ---
#define NPEDS 60
#define PED_INSET 500
#define PED_STEP 26
int walkB[60];
int walkS[60];
int walkDir[60];
int walkX[60];
int walkZ[60];
int walkA[60];
int walkPhase[60];
int walkShirt[60];
int walkWoman[60];
int walkSkin[60];
int walkHair[60];
int walkLow[60];
int pedPhase = 0;

// --- the police: up to 4 cars, one per wanted star ---
#define NCOPS 4
#define COP_GAP 1200
#define BUST_D 1800
int copOn[4];
int copNX[4];
int copNZ[4];
int copDir[4];
int copT[4];
int copX[4];
int copZ[4];
int copA[4];
int copWait[4];
int wanted = 0;
int calmT = 0;        // steps without a police car near: a star goes at 300
int crimeT = 0;       // steps before another crash counts
int bustT = 0;        // steps a police car has been at you
int bannerT = 0;      // steps of the BUSTED banner left

int hitWhat = 0;      // what blocked() met: 1 a car of the traffic or a tram, 2 the police
int flash = 0;        // the light bars, every few frames

// The block under (x, z).
int blockAt(int x, int z) {
  return (z / PITCH) * 16 + x / PITCH;
}

// --- the trams: two cars coupled, round the ring of tramway streets ---
// The ring runs along the streets 4 and 8 in both directions; way 0 takes it
// one way round, way 1 the other, each on the right of its street.
#define NTRAMS 4
#define TRAM_SPD 110
#define TRAM_LEN 4480
#define TRAM_LO 4
#define TRAM_HI 8
#define TRAM_GAP 4700
int trNX[4];
int trNZ[4];
int trDir[4];
int trPrev[4];
int trT[4];
int trWay[4];
int trWait[4];
int trStop[4];
int trX[8];             // the two cars of each tram
int trZ[8];
int trA[8];

// 1 when a circle of radius r at (x, z) is in the river, outside the town,
// inside a block of houses or the cloth hall, on a fountain or a stall, or
// on a car, a tram or the police.
int blocked(int x, int z, int r) {
  int bx;
  int bz;
  int b;
  int t;
  int u;
  int v;
  int s;
  int c;
  if (x - r < CITY_MIN) return 1;
  if (x + r > CITY_MAX) return 1;
  if (z - r < CITY_MIN) return 1;
  if (z + r > CITY_MAX) return 1;
  if (x - r < PITCH - ROAD_HALF) return 1;   // the river
  hitWhat = 0;
  for (int k = 0; k < NCARS; k++) {
    bx = (x - npcX[k]) / 64;
    bz = (z - npcZ[k]) / 64;
    b = (r + CAR_R) / 64;
    if (bx * bx + bz * bz < b * b) {
      hitWhat = 1;
      return 1;
    }
  }
  // a tram car: three circles along it
  for (int k = 0; k < NTRAMS * 2; k++) {
    s = sinT[trA[k]];
    c = sinT[(trA[k] + 256) & 1023];
    for (int j = 0 - 1; j <= 1; j++) {
      bx = (x - trX[k] - (s * j * 1400) / 4096) / 64;
      bz = (z - trZ[k] - (c * j * 1400) / 4096) / 64;
      b = (r + 640) / 64;
      if (bx * bx + bz * bz < b * b) {
        hitWhat = 1;
        return 1;
      }
    }
  }
  for (int k = 0; k < NCOPS; k++) {
    if (copOn[k] == 1) {
      bx = (x - copX[k]) / 64;
      bz = (z - copZ[k]) / 64;
      b = (r + CAR_R) / 64;
      if (bx * bx + bz * bz < b * b) {
        hitWhat = 2;
        return 1;
      }
    }
  }
  for (int k = 0; k < 4; k++) {
    bx = x - r;
    if ((k & 1) == 1) bx = x + r;
    bz = z - r;
    if (k > 1) bz = z + r;
    u = bx % PITCH;
    v = bz % PITCH;
    b = (bz / PITCH) * 16 + bx / PITCH;
    if (blkType[b] == 0) {
      if (u > H0) {
        if (u < H1) {
          if (v > H0) {
            if (v < H1) return 1;
          }
        }
      }
    }
  }
  b = blockAt(x, z);
  t = blkType[b];
  u = x - (b % 16) * PITCH - HALF_PITCH;
  v = z - (b / 16) * PITCH - HALF_PITCH;
  if (t == 1) {
    if (sqKind[b] == 1) {
      // the fountain
      bx = u / 64;
      bz = v / 64;
      b = (r + 900) / 64;
      if (bx * bx + bz * bz < b * b) return 1;
    } else {
      // the four stalls of the market, in a row
      for (int k = 0; k < 4; k++) {
        bx = (u - (k * 2 - 3) * 1400) / 64;
        bz = v / 64;
        b = (r + 560) / 64;
        if (bx * bx + bz * bz < b * b) return 1;
      }
    }
  }
  if (t == 3) {
    // the cloth hall
    if (u < 0) u = 0 - u;
    if (v < 0) v = 0 - v;
    if (u < 6144 + r) {
      if (v < 3584 + r) return 1;
    }
  }
  return 0;
}

// Heading wrapped to 0..1023.
int wrapA(int a) {
  return a & 1023;
}

// One 30 Hz step of the car from the held keys.
void driveStep() {
  int s;
  int c;
  int nx;
  int nz;
  int turn;
  int grip;
  int diff;
  int last;
  int steer;
  last = carSpd;
  braking = 0;
  if (keyDown(KEY_BRAKE) != 0) braking = 1;
  if (keyDown(KEY_DOWN) != 0) {
    if (carSpd > 0) braking = 1;
  }
  if (keyDown(KEY_UP) != 0) {
    carSpd = carSpd + CAR_ACC;
  } else {
    if (keyDown(KEY_DOWN) != 0) {
      if (carSpd > 0) {
        carSpd = carSpd - CAR_BRAKE;
        if (carSpd < 0) carSpd = 0;
      } else {
        carSpd = carSpd - CAR_ACC;
      }
    } else {
      if (carSpd > 0) {
        carSpd = carSpd - CAR_DRAG;
        if (carSpd < 0) carSpd = 0;
      }
      if (carSpd < 0) {
        carSpd = carSpd + CAR_DRAG;
        if (carSpd > 0) carSpd = 0;
      }
    }
  }
  if (keyDown(KEY_BRAKE) != 0) {
    if (carSpd > 0) {
      carSpd = carSpd - CAR_BRAKE * 2;
      if (carSpd < 0) carSpd = 0;
    }
    if (carSpd < 0) {
      carSpd = carSpd + CAR_BRAKE * 2;
      if (carSpd > 0) carSpd = 0;
    }
  }
  if (carSpd > CAR_MAX) carSpd = CAR_MAX;
  if (carSpd < 0 - CAR_REV) carSpd = 0 - CAR_REV;
  // steering turns faster with speed, and the other way when reversing
  turn = (CAR_TURN * carSpd) / CAR_MAX;
  if (carSpd > 0) {
    if (turn < 3) turn = 3;
  }
  if (carSpd == 0) turn = 0;
  // the handbrake at speed swings the tail round
  if (keyDown(KEY_BRAKE) != 0) {
    if (carSpd > 250) turn = (turn * 5) / 3;
  }
  steer = 0;
  if (keyDown(KEY_LEFT) != 0) steer = 0 - 1;
  if (keyDown(KEY_RIGHT) != 0) steer = steer + 1;
  carA = wrapA(carA + steer * turn);
  // grip: the direction of travel follows the heading, slower at speed,
  // much slower on the handbrake; a slide scrubs speed off
  grip = 230 - (carSpd * 100) / CAR_MAX;
  if (keyDown(KEY_BRAKE) != 0) {
    if (carSpd > 250) grip = 40;
  }
  if (carSpd <= 0) grip = 256;
  diff = ((carA - carVA + 1536) & 1023) - 512;
  carVA = wrapA(carVA + (diff * grip) / 256);
  if (diff > 0) {
    if (diff > 4) carSpd = carSpd - diff / 10;
  } else {
    if (diff < 0 - 4) carSpd = carSpd + diff / 10;
  }
  if (diff > 160) carVA = carA;
  if (diff < 0 - 160) carVA = carA;
  // the body: squats when accelerating, dives when braking, leans out of a turn
  diff = (carSpd - last) * 6;
  if (diff > 80) diff = 80;
  if (diff < 0 - 80) diff = 0 - 80;
  bodyPitch = bodyPitch + (diff - bodyPitch) / 4;
  bodyRoll = bodyRoll + (steer * ((carSpd * 24) / CAR_MAX) * 8 - bodyRoll) / 4;
  s = sinT[carVA];
  c = sinT[(carVA + 256) & 1023];
  nx = carX + (s * carSpd) / 4096;
  nz = carZ + (c * carSpd) / 4096;
  if (blocked(nx, nz, CAR_R) == 0) {
    carX = nx;
    carZ = nz;
  } else {
    // into a car at speed: a crime (one every two seconds at most)
    if (hitWhat != 0) {
      if (crimeT == 0) {
        if (carSpd > 200) crimeT = 60;
        if (carSpd < 0 - 200) crimeT = 60;
        if (crimeT == 60) {
          if (wanted < 5) wanted++;
        }
      }
    }
    // slide along the wall when one axis is free, else bounce back
    if (blocked(nx, carZ, CAR_R) == 0) {
      carX = nx;
      carSpd = (carSpd * 3) / 4;
    } else {
      if (blocked(carX, nz, CAR_R) == 0) {
        carZ = nz;
        carSpd = (carSpd * 3) / 4;
      } else {
        carSpd = 0 - carSpd / 4;
      }
    }
    carVA = carA;
  }
}

// One 30 Hz step on foot.
void walkStep() {
  int s;
  int c;
  int nx;
  int nz;
  int step;
  if (keyDown(KEY_LEFT) != 0) pedA = wrapA(pedA - WALK_TURN);
  if (keyDown(KEY_RIGHT) != 0) pedA = wrapA(pedA + WALK_TURN);
  step = 0;
  if (keyDown(KEY_UP) != 0) step = WALK_STEP;
  if (keyDown(KEY_DOWN) != 0) step = 0 - WALK_STEP / 2;
  if (step != 0) {
    pedPhase++;
    s = sinT[pedA];
    c = sinT[(pedA + 256) & 1023];
    nx = pedX + (s * step) / 4096;
    nz = pedZ + (c * step) / 4096;
    if (blocked(nx, pedZ, PED_R) == 0) pedX = nx;
    if (blocked(pedX, nz, PED_R) == 0) pedZ = nz;
  }
}

// Getting out puts the person beside the driver's door; getting in needs
// the car within a few steps and stopped.
void enterOrExit() {
  int s;
  int c;
  int dx;
  int dz;
  if (driving == 1) {
    if (carSpd > 40) return;
    if (carSpd < 0 - 40) return;
    s = sinT[carA];
    c = sinT[(carA + 256) & 1023];
    // the left side: minus the right vector (cos, -sin)
    pedX = carX - (c * 896) / 4096;
    pedZ = carZ + (s * 896) / 4096;
    pedA = carA;
    if (blocked(pedX, pedZ, PED_R) == 1) {
      pedX = carX + (c * 896) / 4096;
      pedZ = carZ - (s * 896) / 4096;
    }
    carSpd = 0;
    driving = 0;
  } else {
    dx = (pedX - carX) / 256;
    dz = (pedZ - carZ) / 256;
    if (dx * dx + dz * dz <= ENTER_D2) driving = 1;
  }
}

// The camera from the view: behind the car (near or far, higher) or at its
// bonnet; behind the person on foot. The heading follows with a little lag.
void placeCamera() {
  int tx;
  int tz;
  int ta;
  int d;
  int diff;
  int s;
  int c;
  if (driving == 1) {
    tx = carX;
    tz = carZ;
    ta = carA;
  } else {
    tx = pedX;
    tz = pedZ;
    ta = pedA;
  }
  diff = ((ta - camA + 1536) & 1023) - 512;
  camA = wrapA(camA + diff / 3);
  if (diff > 0) {
    if (diff < 3) camA = ta;
  }
  if (diff < 0) {
    if (diff > 0 - 3) camA = ta;
  }
  d = 3584;
  camH = 1792;
  if (view == 1) {
    d = 6400;
    camH = 3072;
  }
  if (view == 2) {
    d = 0 - 1280;
    camH = 800;
  }
  if (driving == 0) {
    // on foot: over the shoulder, farther back, or at eye height
    d = 1792;
    camH = 1280;
    if (view == 1) {
      d = 3584;
      camH = 2304;
    }
    if (view == 2) {
      d = 0 - 128;
      camH = 860;
    }
  } else {
    // the chase cameras drop back as the car speeds up
    if (view < 2) {
      if (carSpd > 0) d = d + carSpd * 2;
    }
  }
  s = sinT[camA];
  c = sinT[(camA + 256) & 1023];
  camX = tx - (s * d) / 4096;
  camZ = tz - (c * d) / 4096;
}

// Heading of a street direction.
int dirA(int d) {
  if (d == 0) return 256;
  if (d == 1) return 0;
  if (d == 2) return 768;
  return 512;
}

int dirX(int d) {
  if (d == 0) return 1;
  if (d == 2) return 0 - 1;
  return 0;
}

int dirZ(int d) {
  if (d == 1) return 1;
  if (d == 3) return 0 - 1;
  return 0;
}

// 1 when there is a street crossing at (kx, kz).
int nodeOk(int kx, int kz) {
  if (kx < 1) return 0;
  if (kx > 11) return 0;
  if (kz < 1) return 0;
  if (kz > 11) return 0;
  return 1;
}

// Car k on its way: the lane to the right of the street's middle.
// --- traffic lights ---
// Every crossing runs a 20-second cycle, staggered from crossing to crossing:
// green 8 s, amber 2 s, then red 10 s while the other street has its turn.
// axis 0: travelling along x, 1: along z. Returns 0 green, 1 amber, 2 red.
#define LIGHT_CYCLE 600
#define STOP_LINE 2300
int lightT = 0;

int lightOf(int nx, int nz, int axis) {
  int p;
  p = (lightT + ((nx * 7 + nz * 13) % 20) * 30) % LIGHT_CYCLE;
  if (axis == 1) p = (p + 300) % LIGHT_CYCLE;
  if (p < 240) return 0;
  if (p < 300) return 1;
  return 2;
}

void placeNpc(int k) {
  int fx;
  int fz;
  fx = dirX(npcDir[k]);
  fz = dirZ(npcDir[k]);
  npcX[k] = npcNX[k] * PITCH + fx * npcT[k] + fz * LANE;
  npcZ[k] = npcNZ[k] * PITCH + fz * npcT[k] - fx * LANE;
}

// At a crossing: straight on half the time, else left or right; never
// back the way it came unless it is the only street.
void chooseDir(int k) {
  int d;
  int r;
  int t;
  int c;
  d = npcDir[k];
  r = rnd(4);
  for (int i = 0; i < 4; i++) {
    t = d;
    c = (r + i) & 3;
    if (c == 2) t = (d + 1) & 3;
    if (c == 3) t = (d + 3) & 3;
    if (nodeOk(npcNX[k] + dirX(t), npcNZ[k] + dirZ(t)) == 1) {
      npcDir[k] = t;
      return;
    }
  }
  npcDir[k] = (d + 2) & 3;
}

// 1 when (ox, oz) is in car k's lane, closer ahead than NPC_GAP.
int inFront(int k, int ox, int oz) {
  int vx;
  int vz;
  int fx;
  int fz;
  int ahead;
  int side;
  fx = dirX(npcDir[k]);
  fz = dirZ(npcDir[k]);
  vx = ox - npcX[k];
  vz = oz - npcZ[k];
  ahead = vx * fx + vz * fz;
  side = vx * fz - vz * fx;
  if (side < 0) side = 0 - side;
  if (ahead <= 0) return 0;
  if (ahead >= NPC_GAP) return 0;
  if (side >= NPC_LAT) return 0;
  return 1;
}

// 1 when (ox, oz) is in the lane of something at (x, z) going in direction d, closer ahead than gap.
int aheadOf(int x, int z, int d, int ox, int oz, int gap) {
  int vx;
  int vz;
  int ahead;
  int side;
  vx = ox - x;
  vz = oz - z;
  ahead = vx * dirX(d) + vz * dirZ(d);
  side = vx * dirZ(d) - vz * dirX(d);
  if (side < 0) side = 0 - side;
  if (ahead <= 0) return 0;
  if (ahead >= gap) return 0;
  if (side >= NPC_LAT) return 0;
  return 1;
}

// 1 when one of the trams' cars is in front of car k of the traffic.
int tramAhead(int k) {
  for (int j = 0; j < NTRAMS * 2; j++) {
    if (aheadOf(npcX[k], npcZ[k], npcDir[k], trX[j], trZ[j], TRAM_GAP) == 1) return 1;
  }
  return 0;
}

// One step of the traffic: a car waits while something is in front of it
// (another car, the player's car, the player on foot), turning toward its
// street's heading as it goes.
void trafficStep() {
  int stop;
  int diff;
  int ax;
  int red;
  lightT++;
  for (int k = 0; k < NCARS; k++) {
    // at the stop line on amber or red: wait (without losing patience)
    red = 0;
    if (npcT[k] <= PITCH - STOP_LINE) {
      if (npcT[k] + NPC_SPD > PITCH - STOP_LINE) {
        ax = 1;
        if (dirX(npcDir[k]) != 0) ax = 0;
        if (lightOf(npcNX[k] + dirX(npcDir[k]), npcNZ[k] + dirZ(npcDir[k]), ax) != 0) red = 1;
      }
    }
    stop = inFront(k, carX, carZ);
    if (driving == 0) {
      if (inFront(k, pedX, pedZ) == 1) stop = 1;
    }
    for (int j = 0; j < NCARS; j++) {
      if (j != k) {
        if (inFront(k, npcX[j], npcZ[j]) == 1) stop = 1;
      }
    }
    if (tramAhead(k) == 1) stop = 1;
    if (stop == 1) {
      npcWait[k] = npcWait[k] + 1;
      if (npcWait[k] > NPC_PATIENCE) stop = 0;
    }
    if (red == 1) {
      stop = 1;
      if (npcWait[k] == 0) npcWait[k] = 1;
    }
    if (stop == 0) {
      npcWait[k] = 0;
      npcT[k] = npcT[k] + NPC_SPD;
      if (npcT[k] >= PITCH) {
        npcT[k] = npcT[k] - PITCH;
        npcNX[k] = npcNX[k] + dirX(npcDir[k]);
        npcNZ[k] = npcNZ[k] + dirZ(npcDir[k]);
        chooseDir(k);
      }
      placeNpc(k);
    }
    diff = ((dirA(npcDir[k]) - npcA[k] + 1536) & 1023) - 512;
    if (diff > 48) diff = 48;
    if (diff < 0 - 48) diff = 0 - 48;
    npcA[k] = wrapA(npcA[k] + diff);
  }
}

// The way a tram takes at the crossing it has reached: on round the ring.
int tramTurn(int k) {
  int d;
  d = trDir[k];
  if (trWay[k] == 0) {
    if (d == 0) {
      if (trNX[k] == TRAM_HI) return 1;
    }
    if (d == 1) {
      if (trNZ[k] == TRAM_HI) return 2;
    }
    if (d == 2) {
      if (trNX[k] == TRAM_LO) return 3;
    }
    if (d == 3) {
      if (trNZ[k] == TRAM_LO) return 0;
    }
  } else {
    if (d == 1) {
      if (trNZ[k] == TRAM_HI) return 0;
    }
    if (d == 0) {
      if (trNX[k] == TRAM_HI) return 3;
    }
    if (d == 3) {
      if (trNZ[k] == TRAM_LO) return 2;
    }
    if (d == 2) {
      if (trNX[k] == TRAM_LO) return 1;
    }
  }
  return d;
}

// Tram k's two cars: the first on its way, the second TRAM_LEN behind it,
// still on the street the tram came by when the first has just turned.
void placeTram(int k) {
  int fx;
  int fz;
  int t;
  int d;
  int diff;
  fx = dirX(trDir[k]);
  fz = dirZ(trDir[k]);
  trX[k * 2] = trNX[k] * PITCH + fx * trT[k] + fz * LANE;
  trZ[k * 2] = trNZ[k] * PITCH + fz * trT[k] - fx * LANE;
  t = trT[k] - TRAM_LEN;
  d = trDir[k];
  if (t < 0) d = trPrev[k];
  fx = dirX(d);
  fz = dirZ(d);
  trX[k * 2 + 1] = trNX[k] * PITCH + fx * t + fz * LANE;
  trZ[k * 2 + 1] = trNZ[k] * PITCH + fz * t - fx * LANE;
  diff = ((dirA(trDir[k]) - trA[k * 2] + 1536) & 1023) - 512;
  if (diff > 20) diff = 20;
  if (diff < 0 - 20) diff = 0 - 20;
  trA[k * 2] = (trA[k * 2] + diff) & 1023;
  diff = ((dirA(d) - trA[k * 2 + 1] + 1536) & 1023) - 512;
  if (diff > 20) diff = 20;
  if (diff < 0 - 20) diff = 0 - 20;
  trA[k * 2 + 1] = (trA[k * 2 + 1] + diff) & 1023;
}

void initTrams() {
  for (int k = 0; k < NTRAMS; k++) {
    trWay[k] = k & 1;
    trNX[k] = TRAM_LO;
    trNZ[k] = TRAM_LO;
    trDir[k] = trWay[k];
    if (k >= 2) {
      trNX[k] = TRAM_HI;
      trNZ[k] = TRAM_HI;
      trDir[k] = 2 + trWay[k];
    }
    trPrev[k] = trDir[k];
    trT[k] = 9000 + k * 2500;
    trWait[k] = 0;
    trStop[k] = 0;
    trA[k * 2] = dirA(trDir[k]);
    trA[k * 2 + 1] = dirA(trDir[k]);
    placeTram(k);
  }
}

// One step of the trams: each waits for what is on its rails (a car, the
// player, another tram), halts a while at the stop in the middle of every
// other street, and goes on round the ring.
void tramStep() {
  int stop;
  int x;
  int z;
  int d;
  for (int k = 0; k < NTRAMS; k++) {
    x = trX[k * 2];
    z = trZ[k * 2];
    d = trDir[k];
    stop = aheadOf(x, z, d, carX, carZ, TRAM_GAP);
    if (driving == 0) {
      if (aheadOf(x, z, d, pedX, pedZ, 2400) == 1) stop = 1;
    }
    for (int j = 0; j < NCARS; j++) {
      if (aheadOf(x, z, d, npcX[j], npcZ[j], TRAM_GAP) == 1) stop = 1;
    }
    for (int j = 0; j < NTRAMS; j++) {
      if (j != k) {
        if (aheadOf(x, z, d, trX[j * 2 + 1], trZ[j * 2 + 1], 7000) == 1) stop = 1;
      }
    }
    if (stop == 1) {
      trWait[k] = trWait[k] + 1;
      if (trWait[k] > 150) stop = 0;
    }
    if (trStop[k] > 0) {
      trStop[k] = trStop[k] - 1;
      stop = 1;
    }
    if (stop == 0) {
      trWait[k] = 0;
      if (trT[k] < HALF_PITCH) {
        if (trT[k] + TRAM_SPD >= HALF_PITCH) {
          if (((trNX[k] + trNZ[k]) & 1) == 0) trStop[k] = 90;
        }
      }
      trT[k] = trT[k] + TRAM_SPD;
      if (trT[k] >= PITCH) {
        trT[k] = trT[k] - PITCH;
        trNX[k] = trNX[k] + dirX(trDir[k]);
        trNZ[k] = trNZ[k] + dirZ(trDir[k]);
        trPrev[k] = trDir[k];
        trDir[k] = tramTurn(k);
      }
    }
    placeTram(k);
  }
}

// Into a crossing on red, at speed: $25 (once a crossing).
void redLightStep() {
  int nx;
  int nz;
  int in;
  int ax;
  int s;
  int c;
  nx = (carX + PITCH / 2) / PITCH;
  nz = (carZ + PITCH / 2) / PITCH;
  in = 0;
  if (carX > nx * PITCH - ROAD_HALF) {
    if (carX < nx * PITCH + ROAD_HALF) {
      if (carZ > nz * PITCH - ROAD_HALF) {
        if (carZ < nz * PITCH + ROAD_HALF) in = 1;
      }
    }
  }
  if (in == 1) {
    if (lastCross == 0) {
      s = sinT[carVA];
      if (s < 0) s = 0 - s;
      c = sinT[(carVA + 256) & 1023];
      if (c < 0) c = 0 - c;
      ax = 1;
      if (s > c) ax = 0;
      if (carSpd > 100) {
        if (lightOf(nx, nz, ax) == 2) {
          cash = cash + 25;
          killT = 45;
          popAmt = 25;
          popRed = 1;
        }
      }
    }
  }
  lastCross = in;
}

// Person k: its place on the loop round its block's pavement.
void placeWalker(int k) {
  int x0;
  int z0;
  int w;
  int s;
  int a;
  w = PAD - 2 * PED_INSET;
  x0 = (walkB[k] % 16) * PITCH + ROAD_HALF + PED_INSET;
  z0 = (walkB[k] / 16) * PITCH + ROAD_HALF + PED_INSET;
  s = walkS[k];
  if (s < w) {
    walkX[k] = x0 + s;
    walkZ[k] = z0;
    a = 256;
  } else {
    if (s < 2 * w) {
      walkX[k] = x0 + w;
      walkZ[k] = z0 + s - w;
      a = 0;
    } else {
      if (s < 3 * w) {
        walkX[k] = x0 + w - (s - 2 * w);
        walkZ[k] = z0 + w;
        a = 768;
      } else {
        walkX[k] = x0;
        walkZ[k] = z0 + w - (s - 3 * w);
        a = 512;
      }
    }
  }
  if (walkDir[k] < 0) a = a + 512;
  walkA[k] = wrapA(a);
}

// One step of the people: on round their loop, now and then turning back.
void walkersStep() {
  int w4;
  w4 = 4 * (PAD - 2 * PED_INSET);
  for (int k = 0; k < NPEDS; k++) {
    walkS[k] = walkS[k] + walkDir[k] * PED_STEP;
    if (walkS[k] < 0) walkS[k] = walkS[k] + w4;
    if (walkS[k] >= w4) walkS[k] = walkS[k] - w4;
    if (rnd(500) == 0) walkDir[k] = 0 - walkDir[k];
    walkPhase[k] = walkPhase[k] + 1;
    placeWalker(k);
  }
}

// --- what people wear ---
int walkHat[60];
int walkScarf[60];
int walkBag[60];
int walkHem[60];
int carPaints[10];

// A walker's looks: man or woman, skin, hair, a coat or a jacket and its
// colour, trousers or tights, and for some a hat, a scarf, a bag.
void dressWalker(int k) {
  int h;
  walkWoman[k] = lookRnd(2);
  walkSkin[k] = C_SKIN + lookRnd(5);
  walkHair[k] = C_HAIR + lookRnd(5);
  walkShirt[k] = C_CLOTH0 + lookRnd(12);
  walkLow[k] = 80 + lookRnd(4);
  if (walkWoman[k] == 1) {
    h = lookRnd(3);
    if (h == 0) walkLow[k] = walkSkin[k];
    if (h == 1) walkLow[k] = 88;
  }
  walkHem[k] = HIDE;
  if (lookRnd(3) > 0) walkHem[k] = walkShirt[k];
  walkHat[k] = HIDE;
  if (lookRnd(3) == 0) walkHat[k] = C_CLOTH0 + lookRnd(12);
  walkScarf[k] = HIDE;
  if (lookRnd(2) == 0) walkScarf[k] = C_CLOTH0 + lookRnd(12);
  walkBag[k] = HIDE;
  h = lookRnd(4);
  if (h == 0) walkBag[k] = C_PAPER;
  if (h == 1) walkBag[k] = 83;
}

// A block for a walker: any but the river.
int walkerBlock() {
  return rnd(CITY_N) * 16 + 1 + rnd(CITY_N - 1);
}

// The cars and people at the start, from the town's seed.
void initActors() {
  int b;
  carPaints[0] = 78;
  carPaints[1] = 79;
  carPaints[2] = 81;
  carPaints[3] = 82;
  carPaints[4] = 84;
  carPaints[5] = 86;
  carPaints[6] = 87;
  carPaints[7] = 14;
  carPaints[8] = 58;
  carPaints[9] = 89;
  // half of them within three blocks of the start, the others anywhere
  for (int k = 0; k < NCARS; k++) {
    npcNX[k] = 1 + rnd(CITY_N - 1);
    npcNZ[k] = 1 + rnd(CITY_N - 1);
    if (k < NCARS / 2) {
      npcNX[k] = carX / PITCH - 3 + rnd(7);
      npcNZ[k] = carZ / PITCH - 3 + rnd(7);
      if (npcNX[k] < 1) npcNX[k] = 1;
      if (npcNZ[k] < 1) npcNZ[k] = 1;
      if (npcNX[k] > CITY_N - 1) npcNX[k] = CITY_N - 1;
      if (npcNZ[k] > CITY_N - 1) npcNZ[k] = CITY_N - 1;
    }
    npcDir[k] = rnd(4);
    if (nodeOk(npcNX[k] + dirX(npcDir[k]), npcNZ[k] + dirZ(npcDir[k])) == 0) npcDir[k] = (npcDir[k] + 2) & 3;
    npcT[k] = rnd(PITCH);
    npcWait[k] = 0;
    npcPaint[k] = carPaints[rnd(10)];
    // two city cars in four, a van, a scooter
    npcType[k] = 0;
    if (k % 4 == 1) npcType[k] = 1;
    if (k % 4 == 3) npcType[k] = 2;
    placeNpc(k);
    npcA[k] = dirA(npcDir[k]);
  }
  for (int k = 0; k < NPEDS; k++) {
    b = walkerBlock();
    if (k < NPEDS / 2) {
      b = blockAt(carX, carZ) + (rnd(5) - 2) * 16 + rnd(5) - 2;
      if (b % 16 < 1) b = b + 1;
      if (b % 16 >= CITY_N) b = b - 4;
      if (b < 1) b = walkerBlock();
      if (b / 16 >= CITY_N) b = walkerBlock();
    }
    walkB[k] = b;
    walkS[k] = rnd(4 * (PAD - 2 * PED_INSET));
    walkDir[k] = 1;
    if (rnd(2) == 0) walkDir[k] = 0 - 1;
    walkPhase[k] = rnd(20);
    dressWalker(k);
    placeWalker(k);
  }
}

// --- the police ---
// Where the player is: in the car or on foot.
int plX() {
  if (driving == 1) return carX;
  return pedX;
}

int plZ() {
  if (driving == 1) return carZ;
  return pedZ;
}

void placeCop(int i) {
  int fx;
  int fz;
  fx = dirX(copDir[i]);
  fz = dirZ(copDir[i]);
  copX[i] = copNX[i] * PITCH + fx * copT[i] + fz * LANE;
  copZ[i] = copNZ[i] * PITCH + fz * copT[i] - fx * LANE;
}

// At a crossing a police car takes the street that brings it nearest the
// player, back included.
void copChooseDir(int i) {
  int best;
  int bestD;
  int nx;
  int nz;
  int dx;
  int dz;
  int d;
  best = copDir[i];
  bestD = 2000000000;
  for (int t = 0; t < 4; t++) {
    nx = copNX[i] + dirX(t);
    nz = copNZ[i] + dirZ(t);
    if (nodeOk(nx, nz) == 1) {
      dx = (nx * PITCH - plX()) / 256;
      dz = (nz * PITCH - plZ()) / 256;
      d = dx * dx + dz * dz;
      // going back counts a little farther, so it is not done for nothing
      if (t == ((copDir[i] + 2) & 3)) d = d + 400;
      if (d < bestD) {
        bestD = d;
        best = t;
      }
    }
  }
  copDir[i] = best;
}

// A police car appears at a crossing four or five blocks from the player.
void spawnCop(int i) {
  int px;
  int pz;
  int r;
  px = plX() / PITCH;
  pz = plZ() / PITCH;
  r = rnd(4);
  copNX[i] = px + 4 + rnd(2);
  copNZ[i] = pz - 2 + rnd(5);
  if (r == 1) {
    copNX[i] = px - 4 - rnd(2);
  }
  if (r == 2) {
    copNX[i] = px - 2 + rnd(5);
    copNZ[i] = pz + 4 + rnd(2);
  }
  if (r == 3) {
    copNX[i] = px - 2 + rnd(5);
    copNZ[i] = pz - 4 - rnd(2);
  }
  if (copNX[i] < 1) copNX[i] = 1;
  if (copNX[i] > 11) copNX[i] = 11;
  if (copNZ[i] < 1) copNZ[i] = 1;
  if (copNZ[i] > 11) copNZ[i] = 11;
  copDir[i] = 0;
  copT[i] = 0;
  copWait[i] = 0;
  copChooseDir(i);
  placeCop(i);
  copA[i] = dirA(copDir[i]);
  copOn[i] = 1;
}

// 1 when (ox, oz) is in police car i's lane, close ahead.
int copInFront(int i, int ox, int oz) {
  int vx;
  int vz;
  int fx;
  int fz;
  int ahead;
  int side;
  fx = dirX(copDir[i]);
  fz = dirZ(copDir[i]);
  vx = ox - copX[i];
  vz = oz - copZ[i];
  ahead = vx * fx + vz * fz;
  side = vx * fz - vz * fx;
  if (side < 0) side = 0 - side;
  if (ahead <= 0) return 0;
  if (ahead >= COP_GAP) return 0;
  if (side >= NPC_LAT) return 0;
  return 1;
}

// The police: as many cars as stars (4 at most), faster with each star;
// they keep behind the traffic for a moment, stop at the player, and bust
// a player who stays slow next to one for two seconds. A star goes after
// ten seconds with no police car near.
void policeStep() {
  int want;
  int spd;
  int stop;
  int near;
  int diff;
  int dx;
  int dz;
  int pspd;
  want = wanted;
  if (want > NCOPS) want = NCOPS;
  for (int i = 0; i < NCOPS; i++) {
    if (i < want) {
      if (copOn[i] == 0) spawnCop(i);
    } else {
      copOn[i] = 0;
    }
  }
  spd = 220 + wanted * 40;
  near = 0;
  pspd = 0;
  if (driving == 1) {
    pspd = carSpd;
    if (pspd < 0) pspd = 0 - pspd;
  }
  for (int i = 0; i < NCOPS; i++) {
    if (copOn[i] == 1) {
      dx = (copX[i] - plX()) / 256;
      dz = (copZ[i] - plZ()) / 256;
      if (dx * dx + dz * dz < 900) near = 1;
      if (dx * dx + dz * dz < (BUST_D / 256) * (BUST_D / 256)) {
        if (pspd < 60) near = 2;
      }
      stop = copInFront(i, plX(), plZ());
      for (int k = 0; k < NCARS; k++) {
        if (copInFront(i, npcX[k], npcZ[k]) == 1) stop = 1;
      }
      if (stop == 1) {
        copWait[i] = copWait[i] + 1;
        if (copWait[i] > 30) stop = 0;
      }
      if (copInFront(i, plX(), plZ()) == 1) stop = 1;
      if (stop == 0) {
        copWait[i] = 0;
        copT[i] = copT[i] + spd;
        if (copT[i] >= PITCH) {
          copT[i] = copT[i] - PITCH;
          copNX[i] = copNX[i] + dirX(copDir[i]);
          copNZ[i] = copNZ[i] + dirZ(copDir[i]);
          copChooseDir(i);
        }
        placeCop(i);
      }
      diff = ((dirA(copDir[i]) - copA[i] + 1536) & 1023) - 512;
      if (diff > 64) diff = 64;
      if (diff < 0 - 64) diff = 0 - 64;
      copA[i] = wrapA(copA[i] + diff);
    }
  }
  if (wanted > 0) {
    if (near == 0) {
      calmT++;
      if (calmT >= 300) {
        wanted--;
        calmT = 0;
      }
    } else {
      calmT = 0;
    }
  }
  if (near == 2) {
    bustT++;
  } else {
    bustT = 0;
  }
  if (bustT > 60) {
    // busted: back to the start, no stars, no police
    bannerT = 90;
    bustT = 0;
    bustedNow = 1;
    wanted = 0;
    calmT = 0;
    for (int i = 0; i < NCOPS; i++) copOn[i] = 0;
    driving = 1;
    carX = 117632;
    carZ = 64368;
    carA = 0;
    carVA = 0;
    carSpd = 0;
  }
}

// A person the car runs into at speed is knocked down: a star, and the
// person walks on later round another block, far away.
void runOverStep() {
  int dx;
  int dz;
  int r;
  int s;
  if (driving == 0) return;
  s = carSpd;
  if (s < 0) s = 0 - s;
  if (s < 60) return;
  r = (CAR_R + PED_R) / 64;
  for (int k = 0; k < NPEDS; k++) {
    dx = (walkX[k] - carX) / 64;
    dz = (walkZ[k] - carZ) / 64;
    if (dx * dx + dz * dz < r * r) {
      if (wanted < 5) wanted++;
      cash = cash + 50;
      killT = 45;
      popAmt = 50;
      popRed = 0;
      walkB[k] = walkerBlock();
      placeWalker(k);
    }
  }
}

// --- keeping the streets alive round the player ---
// Each step one walker and one car are looked at: one that is far behind is
// put down again two or three streets from the player, out of sight.
int flockI = 0;

void flockStep() {
  int px;
  int pz;
  int x;
  int z;
  int k;
  int dx;
  int dz;
  flockI++;
  px = plX() / PITCH;
  pz = plZ() / PITCH;
  k = flockI % NPEDS;
  dx = walkB[k] % 16 - px;
  if (dx < 0) dx = 0 - dx;
  dz = walkB[k] / 16 - pz;
  if (dz < 0) dz = 0 - dz;
  if (dz > dx) dx = dz;
  if (dx > 3) {
    x = px - 2 + rnd(5);
    z = pz - 2 + rnd(5);
    if (rnd(2) == 0) {
      x = px - 2 + rnd(2) * 4;
    } else {
      z = pz - 2 + rnd(2) * 4;
    }
    if (x >= 1) {
      if (x < CITY_N) {
        if (z >= 0) {
          if (z < CITY_N) {
            walkB[k] = z * 16 + x;
            walkS[k] = rnd(4 * (PAD - 2 * PED_INSET));
            placeWalker(k);
          }
        }
      }
    }
  }
  px = (plX() + HALF_PITCH) / PITCH;
  pz = (plZ() + HALF_PITCH) / PITCH;
  k = flockI % NCARS;
  dx = npcNX[k] - px;
  if (dx < 0) dx = 0 - dx;
  dz = npcNZ[k] - pz;
  if (dz < 0) dz = 0 - dz;
  if (dz > dx) dx = dz;
  if (dx > 4) {
    x = px - 3 + rnd(7);
    z = pz - 3 + rnd(7);
    if (rnd(2) == 0) {
      x = px - 3 + rnd(2) * 6;
    } else {
      z = pz - 3 + rnd(2) * 6;
    }
    if (nodeOk(x, z) == 1) {
      npcNX[k] = x;
      npcNZ[k] = z;
      npcDir[k] = rnd(4);
      if (nodeOk(x + dirX(npcDir[k]), z + dirZ(npcDir[k])) == 0) npcDir[k] = (npcDir[k] + 2) & 3;
      npcT[k] = rnd(PITCH);
      npcWait[k] = 0;
      placeNpc(k);
      npcA[k] = dirA(npcDir[k]);
    }
  }
}

// ===== 7b. MISSIONS =====
// A green marker on a street starts a mission: drive or walk into it. Three
// kinds take turns: a taxi ride (pick a passenger up, stop at their
// destination in time), four checkpoints against the clock, and a getaway
// (three stars, lose them). Missions pay; a bust fails the mission and costs.
int mState = 0;        // 0 waiting at the start marker, 1 running
int mKind = 0;         // 0 taxi, 1 checkpoints, 2 getaway
int mNext = 0;
int mStep = 0;         // taxi: 0 pick up, 1 drive; checkpoints: done so far
int mTime = 0;         // steps left, 0 = no limit
int mPay = 0;
int mX = 0;            // the start marker, then the current target
int mZ = 0;
int mBX = 0;           // the block of the current target
int mBZ = 0;
int pasWoman = 0;      // the passenger's looks
int pasSkin = 60;
int pasHair = 65;
int pasShirt = 78;
int pasLow = 80;
int msgT = 0;          // a big message: 0 passed, 1 failed
int msgKind = 0;
int msgCash = 0;
int mSeed = 777;

int mRnd(int n) {
  mSeed = mSeed * 1103515245 + 12345;
  return ((mSeed / 65536) & 32767) % n;
}

// A point on the street along the north side of block (bx, bz): in the
// middle of the road, or on the block's pavement (side 1).
void mPoint(int bx, int bz, int side) {
  mBX = bx;
  mBZ = bz;
  mX = bx * PITCH + PITCH / 2;
  mZ = bz * PITCH;
  if (side == 1) mZ = mZ + ROAD_HALF + 420;
}

// A new target 2 to 4 blocks (in each direction at most) from the last one.
void mHop(int side) {
  int bx;
  int bz;
  bx = mBX + mRnd(5) - 2;
  bz = mBZ + mRnd(5) - 2;
  if (mRnd(2) == 0) {
    if (bx >= mBX) bx = bx + 2;
    if (bx < mBX) bx = bx - 2;
  } else {
    if (bz >= mBZ) bz = bz + 2;
    if (bz < mBZ) bz = bz - 2;
  }
  if (bx < 2) bx = 2 + mRnd(3);
  if (bx > 10) bx = 10 - mRnd(3);
  if (bz < 2) bz = 2 + mRnd(3);
  if (bz > 10) bz = 10 - mRnd(3);
  mPoint(bx, bz, side);
}

int isqrtM(int n) {
  int r;
  r = 0;
  while ((r + 1) * (r + 1) <= n) r++;
  return r;
}

// Distance in whole units from the player to the target.
int mDist() {
  int dx;
  int dz;
  dx = (plX() - mX) / 256;
  dz = (plZ() - mZ) / 256;
  return isqrtM(dx * dx + dz * dz);
}

void mEnd(int ok) {
  msgT = 120;
  msgKind = 1 - ok;
  msgCash = 0;
  if (ok == 1) {
    cash = cash + mPay;
    msgCash = mPay;
  }
  mState = 0;
  mNext = (mNext + 1) % 3;
  mPoint(blockAt(plX(), plZ()) % 16, blockAt(plX(), plZ()) / 16, 0);
  mHop(0);
}

void mBegin() {
  int b;
  mState = 1;
  mKind = mNext;
  mStep = 0;
  mTime = 0;
  if (mKind == 0) {
    pasWoman = mRnd(2);
    b = mRnd(5);
    pasSkin = C_SKIN + b;
    pasHair = C_HAIR + mRnd(5);
    pasShirt = C_CLOTH0 + mRnd(12);
    pasLow = 80 + mRnd(4);
    mHop(1);
    mTime = 30 * 40;
  }
  if (mKind == 1) {
    mHop(0);
    mTime = 30 * 30;
    mPay = 300;
  }
  if (mKind == 2) {
    if (wanted < 3) wanted = 3;
    mPay = 500;
  }
}

void missionStep() {
  int d;
  int s;
  if (msgT > 0) msgT--;
  if (killT > 0) killT--;
  if (bustedNow == 1) {
    bustedNow = 0;
    cash = cash - 100;
    if (cash < 0) cash = 0;
    if (mState == 1) mEnd(0);
    return;
  }
  d = mDist();
  if (mState == 0) {
    if (d < 6) mBegin();
    return;
  }
  if (mTime > 0) {
    mTime--;
    if (mTime == 0) {
      mEnd(0);
      return;
    }
  }
  s = carSpd;
  if (s < 0) s = 0 - s;
  if (mKind == 0) {
    // stopped next to the passenger, then at their destination
    if (driving == 1) {
      if (s < 60) {
        if (d < 12) {
          if (mStep == 0) {
            mStep = 1;
            mHop(1);
            mHop(1);
            d = mDist();
            mPay = 100 + d * 2;
            mTime = 30 * (15 + d / 6);
          } else {
            mEnd(1);
          }
        }
      }
    }
  }
  if (mKind == 1) {
    if (d < 9) {
      mStep++;
      if (mStep == 4) {
        mEnd(1);
      } else {
        mHop(0);
        mTime = mTime + 30 * 12;
      }
    }
  }
  if (mKind == 2) {
    if (wanted == 0) mEnd(1);
  }
}

void update() {
  int k;
  // while BUSTED shows, nothing moves and no key counts
  if (bannerT > 0) {
    bannerT--;
    placeCamera();
    return;
  }
  k = keyDown(KEY_ENTER);
  if (k != 0) {
    if (lastEnter == 0) enterOrExit();
  }
  lastEnter = k;
  k = keyDown(KEY_VIEW);
  if (k != 0) {
    if (lastView == 0) {
      view = view + 1;
      if (view == 3) view = 0;
      initRows();
    }
  }
  lastView = k;
  // W: one more star, to try the police
  k = keyDown(KEY_WANTED);
  if (k != 0) {
    if (lastWanted == 0) {
      if (wanted < 5) wanted++;
    }
  }
  lastWanted = k;
  // T: three hours later
  k = keyDown(KEY_TIME);
  if (k != 0) {
    if (lastTime == 0) {
      clockMin = (clockMin + 180) % 1440;
      relight();
    }
  }
  lastTime = k;
  if (crimeT > 0) crimeT--;
  if (driving == 1) {
    driveStep();
    redLightStep();
  } else {
    walkStep();
  }
  trafficStep();
  tramStep();
  walkersStep();
  flockStep();
  runOverStep();
  policeStep();
  missionStep();
  clockStep();
  placeCamera();
}

// ===== 8. THE FRAME'S OBJECTS =====
// Swing of the legs and arms, 24.8, from a walking phase (a triangle wave).
int swingOf(int phase) {
  int p;
  p = phase % 20;
  if (p >= 10) p = 20 - p;
  return (p - 5) * 15;
}

// A car's shadow on the road: a dark rectangle under it, half sizes hw x hl.
void carShadow(int x, int z, int a, int hw, int hl) {
  int s;
  int c;
  int lx;
  int lz;
  s = sinT[a];
  c = sinT[(a + 256) & 1023];
  for (int i = 0; i < 4; i++) {
    lx = 0 - hw;
    if (i == 1) lx = hw;
    if (i == 2) lx = hw;
    lz = 0 - hl;
    if (i >= 2) lz = hl;
    toCam(x + (lx * c + lz * s) / 4096, z + (lz * c - lx * s) / 4096);
    ax[i] = tX;
    az[i] = tZ;
  }
  flatCam(0, C_SHADOW, 0);
}

// --- visible block list, far to near ---
int visI[128];
int visD[128];
int visN = 0;

// Collects the blocks inside the view frustum and draw distance, sorted far to near.
void collectBlocks() {
  int cbx;
  int cbz;
  int d;
  int k;
  int go;
  int ok;
  cbx = camX / PITCH;
  cbz = camZ / PITCH;
  visN = 0;
  for (int iz = cbz - VIEW_R; iz <= cbz + VIEW_R; iz++) {
    for (int ix = cbx - VIEW_R; ix <= cbx + VIEW_R; ix++) {
      ok = 1;
      if (ix < 0) ok = 0;
      if (ix >= CITY_N) ok = 0;
      if (iz < 0) ok = 0;
      if (iz >= CITY_N) ok = 0;
      if (ok == 1) {
        toCam(ix * PITCH + HALF_PITCH, iz * PITCH + HALF_PITCH);
        if (tZ < 0 - BLOCK_RAD) ok = 0;
        if (tZ > DRAW_DIST + BLOCK_RAD) ok = 0;
        if (tX * 5 - tZ * 4 > CULL_MARGIN) ok = 0;
        if (0 - tX * 5 - tZ * 4 > CULL_MARGIN) ok = 0;
      }
      if (ok == 1) {
        d = dist2(ix * PITCH + HALF_PITCH, iz * PITCH + HALF_PITCH);
        k = visN;
        go = 1;
        while (go == 1) {
          go = 0;
          if (k > 0) {
            if (visD[k - 1] < d) {
              visD[k] = visD[k - 1];
              visI[k] = visI[k - 1];
              k--;
              go = 1;
            }
          }
        }
        visD[k] = d;
        visI[k] = iz * 16 + ix;
        visN++;
      }
    }
  }
}

// --- what a model wears ---
// The hatch is the player's car as it comes; a car of the traffic loses the
// stripes, the rally lamps and the mud flaps; the police keep the light bar.
void hatchPlain() {
  recol[C_STRIPE_W] = HIDE;
  recol[C_STRIPE_Y] = HIDE;
  recol[C_RALLY] = HIDE;
  recol[C_RALLY_K] = HIDE;
  recol[C_FLAP] = HIDE;
}

void carLights(int brake) {
  recol[C_HEAD] = C_HEAD;
  recol[C_TAIL] = C_TAIL;
  if (night == 1) {
    recol[C_HEAD] = C_HEAD_LIT;
    recol[C_TAIL] = C_TAIL_LIT;
  }
  if (brake == 1) recol[C_TAIL] = C_RED;
}

void carReset() {
  recol[C_PAINT] = C_PAINT;
  recol[C_STRIPE_W] = C_STRIPE_W;
  recol[C_STRIPE_Y] = C_STRIPE_Y;
  recol[C_RALLY] = C_RALLY;
  recol[C_RALLY_K] = C_RALLY_K;
  recol[C_FLAP] = C_FLAP;
  recol[C_BAR] = HIDE;
  recol[C_BAR_L] = HIDE;
  recol[C_BAR_R] = HIDE;
  recol[C_HEAD] = C_HEAD;
  recol[C_TAIL] = C_TAIL;
  recol[C_VAN_SIGN] = C_VAN_SIGN;
  recol[C_TRAM_W] = C_TRAM_W;
}

void lookSet(int skin, int hair, int top, int low) {
  recol[C_SKIN] = skin;
  recol[C_HAIR] = hair;
  recol[C_TOP] = top;
  recol[C_LOW] = low;
}

void lookExtras(int hem, int hat, int scarf, int bag) {
  recol[C_HEM] = hem;
  recol[C_HAT] = hat;
  recol[C_SCARF] = scarf;
  recol[C_BAG] = bag;
}

void lookReset() {
  lookSet(C_SKIN, C_HAIR, C_TOP, C_LOW);
  lookExtras(C_HEM, C_HAT, C_SCARF, C_BAG);
}

// The level of detail for a squared distance: 0, 1, 2, or 3 when too far.
int lodOf(int d, int d0, int d1, int d2) {
  if (d < d0) return 0;
  if (d < d1) return 1;
  if (d < d2) return 2;
  return 3;
}

// --- the list: everything that stands in the streets and squares ---
// 1 a tree (a: its leaves), 2 a lamp, 3 a traffic light (a: heading), 4 a
// car of the traffic, 5 a person walking, 6 the player's car, 7 the player
// on foot, 8 a police car, 9 a market stall, 10 a café table, 11 a mission
// marker (a: its colour), 12 the passenger waiting, 13 a bench (a: heading),
// 14 a fountain, 15 a tram stop (a: heading), 16 bunting (a: heading),
// 17 the tramway's poles (a: heading), 18 a tram's car
#define MAX_ITEMS 320
int itT[320];
int itA[320];
int itX[320];
int itZ[320];
int itD[320];
int itOrd[320];         // the list's order, nearest first
int itN = 0;

// Adds an object when it is in sight and nearer than dmax (squared units).
void addItem(int t, int a, int x, int z, int dmax) {
  int d;
  int k;
  int go;
  if (itN >= MAX_ITEMS) return;
  d = dist2(x, z);
  if (d >= dmax) return;
  toCam(x, z);
  if (tZ < 0 - 2560) return;
  if (tX * 5 - tZ * 4 > 16000) return;
  if (0 - tX * 5 - tZ * 4 > 16000) return;
  itT[itN] = t;
  itA[itN] = a;
  itX[itN] = x;
  itZ[itN] = z;
  itD[itN] = d;
  k = itN;
  go = 1;
  while (go == 1) {
    go = 0;
    if (k > 0) {
      if (itD[itOrd[k - 1]] > d) {
        itOrd[k] = itOrd[k - 1];
        k--;
        go = 1;
      }
    }
  }
  itOrd[k] = itN;
  itN++;
}

// 1 when the street along the west side (axis 0) or the south side (axis 1)
// of block (ix, iz) carries the tramway.
int tramStreet(int ix, int iz, int axis) {
  if (axis == 0) {
    if (iz < TRAM_LO) return 0;
    if (iz >= TRAM_HI) return 0;
    if (ix == TRAM_LO) return 1;
    if (ix == TRAM_HI) return 1;
    return 0;
  }
  if (ix < TRAM_LO) return 0;
  if (ix >= TRAM_HI) return 0;
  if (iz == TRAM_LO) return 1;
  if (iz == TRAM_HI) return 1;
  return 0;
}

// The street furniture of block b into the list: trees and lamps along the
// kerbs of a block of houses, traffic lights on two of its corners, bunting
// over its streets, the tramway's poles and stops; a square's trees, benches
// and its market or its fountain and café tables.
void addProps(int b) {
  int ix;
  int iz;
  int wx;
  int wz;
  int t;
  int h;
  int u;
  int x;
  int z;
  int cx;
  int cz;
  ix = b % 16;
  iz = b / 16;
  wx = ix * PITCH;
  wz = iz * PITCH;
  cx = wx + HALF_PITCH;
  cz = wz + HALF_PITCH;
  t = blkType[b];
  if (t == 2) return;
  // along the west and south streets of the block: the tramway's poles and stops, or bunting
  for (int axis = 0; axis < 2; axis++) {
    if (tramStreet(ix, iz, axis) == 1) {
      for (int j = 0; j < 2; j++) {
        u = PITCH / 4 + j * HALF_PITCH;
        if (axis == 0) addItem(17, 0, wx, wz + u, D2_PROP2);
        if (axis == 1) addItem(17, 256, wx + u, wz, D2_PROP2);
      }
      if (((ix + iz) & 1) == 0) {
        // a shelter either side, each facing its rails
        if (axis == 0) {
          addItem(15, 0, wx - ROAD_HALF - 420, wz + HALF_PITCH, D2_PROP2);
          addItem(15, 512, wx + ROAD_HALF + 420, wz + HALF_PITCH, D2_PROP2);
        } else {
          addItem(15, 256, wx + HALF_PITCH, wz + ROAD_HALF + 420, D2_PROP2);
          addItem(15, 768, wx + HALF_PITCH, wz - ROAD_HALF - 420, D2_PROP2);
        }
      }
    } else {
      h = hash2(b, 40 + axis);
      if (h % 10 < 4) {
        u = H0 + 2000 + (h / 16) % 9000;
        if (axis == 0) {
          if (ix > 1) addItem(16, 0, wx, wz + u, D2_PROP1);
        } else {
          if (iz > 0) addItem(16, 256, wx + u, wz, D2_PROP1);
        }
      }
    }
  }
  if (t == 0) {
    for (int s = 0; s < 4; s++) {
      for (int j = 0; j < 3; j++) {
        h = hash2(b * 16 + s * 4 + j, 31);
        u = H0 + (HSPAN * (1 + 2 * j)) / 6 + h % 900;
        x = wx + u;
        z = wz + ROAD_HALF + 260;
        if (s == 2) z = wz + PITCH - ROAD_HALF - 260;
        if ((s & 1) == 1) {
          z = wz + u;
          x = wx + PITCH - ROAD_HALF - 260;
          if (s == 3) x = wx + ROAD_HALF + 260;
        }
        if (j == 1) {
          if (h % 10 < 6) addItem(2, 0, x, z, D2_PROP2);
        } else {
          // no trees where the trams pass
          u = 1;
          if (s == 0) u = 1 - tramStreet(ix, iz, 1);
          if (s == 3) u = 1 - tramStreet(ix, iz, 0);
          if (s == 2) u = 1 - tramStreet(ix, iz + 1, 1);
          if (s == 1) u = 1 - tramStreet(ix + 1, iz, 0);
          if (u == 1) {
            if (h % 10 < 5) addItem(1, (h / 64) % 4, x, z, D2_PROP2);
          }
        }
      }
    }
    // traffic lights on the corners toward the crossings south-west and north-east
    if (ix > 0) {
      addItem(3, 0, wx + ROAD_HALF + 180, wz + ROAD_HALF + 180, D2_PROP1);
      addItem(3, 512, wx + PITCH - ROAD_HALF - 180, wz + PITCH - ROAD_HALF - 180, D2_PROP1);
    }
    return;
  }
  // a square: trees round it, lamps at its corners, benches
  for (int j = 0; j < 8; j++) {
    x = cx - 6400 + (j / 2) * 4267;
    z = wz + ROAD_HALF + 1100;
    if ((j & 1) == 1) z = wz + PITCH - ROAD_HALF - 1100;
    addItem(1, (hash2(b, j) / 8) % 4, x, z, D2_PROP2);
  }
  for (int j = 0; j < 4; j++) {
    x = wx + ROAD_HALF + 500;
    if ((j & 1) == 1) x = wx + PITCH - ROAD_HALF - 500;
    z = cz - 3000;
    if (j > 1) z = cz + 3000;
    addItem(2, 0, x, z, D2_PROP2);
    addItem(13, 256, x + 600 - (j & 1) * 1200, cz - 800 + (j / 2) * 1600, D2_PROP1);
  }
  if (t == 1) {
    if (sqKind[b] == 1) {
      addItem(14, 0, cx, cz, D2_PROP2);
      for (int j = 0; j < 4; j++) {
        x = cx - 2900;
        if ((j & 1) == 1) x = cx + 2900;
        z = cz - 2900;
        if (j > 1) z = cz + 2900;
        addItem(10, 0, x, z, D2_PROP1);
      }
    } else {
      for (int j = 0; j < 4; j++) addItem(9, 256, cx + (j * 2 - 3) * 1400, cz, D2_PROP2);
    }
  }
  if (t == 3) {
    for (int j = 0; j < 3; j++) addItem(9, 256, cx - 2800 + j * 2800, cz - 6800, D2_PROP2);
    addItem(14, 0, cx - 7000, cz + 7200, D2_PROP2);
  }
}

// Everything that moves, into the list.
void addActors() {
  int d;
  for (int k = 0; k < NCARS; k++) addItem(4, k, npcX[k], npcZ[k], D2_CAR2);
  for (int k = 0; k < NTRAMS * 2; k++) addItem(18, k, trX[k], trZ[k], D2_CAR2);
  for (int k = 0; k < NPEDS; k++) addItem(5, k, walkX[k], walkZ[k], D2_PED2);
  for (int k = 0; k < NCOPS; k++) {
    if (copOn[k] == 1) addItem(8, k, copX[k], copZ[k], D2_CAR2);
  }
  // from the bonnet, the player's own car is not drawn
  d = 1;
  if (view == 2) {
    if (driving == 1) d = 0;
  }
  if (d == 1) addItem(6, 0, carX, carZ, D2_CAR2);
  if (driving == 0) addItem(7, 0, pedX, pedZ, D2_CAR2);
  if (mState == 0) addItem(11, C_GREEN, mX, mZ, D2_CAR2);
  if (mState == 1) {
    if (mKind == 0) {
      if (mStep == 0) addItem(12, 0, mX, mZ, D2_CAR2);
      if (mStep == 1) addItem(11, C_YELLOW, mX, mZ, D2_CAR2);
    }
    if (mKind == 1) addItem(11, C_YELLOW, mX, mZ, D2_CAR2);
  }
}

int leafCol[4] = {7, 33, 34, 35};
int vanSign[3] = {58, 86, 80};

// One object of the list.
void drawItem(int i) {
  int t;
  int a;
  int x;
  int z;
  int d;
  int l;
  int k;
  t = itT[i];
  a = itA[i];
  x = itX[i];
  z = itZ[i];
  d = itD[i];
  if (t == 4) {
    // a car of the traffic: a city car, a van or a scooter
    l = lodOf(d, D2_CAR0, D2_CAR1, D2_CAR2);
    recol[C_PAINT] = npcPaint[a];
    k = 0;
    if (npcWait[a] > 0) k = 1;
    carLights(k);
    if (npcType[a] == 0) {
      hatchPlain();
      drawMesh(M_HATCH + l, x, z, npcA[a]);
    }
    if (npcType[a] == 1) {
      recol[C_VAN_SIGN] = vanSign[a % 3];
      drawMesh(M_VAN + l, x, z, npcA[a]);
    }
    if (npcType[a] == 2) {
      lookSet(C_SKIN + a % 5, C_HAIR, C_CLOTH0 + (a * 5) % 12, 80 + a % 4);
      drawMesh(M_SCOOTER + l, x, z, npcA[a]);
      lookReset();
    } else {
      if (l < 2) carShadow(x, z, npcA[a], 500 + npcType[a] * 60, 1000 + npcType[a] * 220);
    }
    carReset();
    return;
  }
  if (t == 18) {
    l = lodOf(d, D2_CAR0, D2_CAR1, D2_CAR2);
    carLights(0);
    if (night == 1) recol[C_TRAM_W] = C_LIT;
    drawMesh(M_TRAM + l, x, z, trA[a]);
    carReset();
    if (l < 2) carShadow(x, z, trA[a], 640, 2140);
    return;
  }
  if (t == 5) {
    l = lodOf(d, D2_PED0, D2_PED1, D2_PED2);
    lookSet(walkSkin[a], walkHair[a], walkShirt[a], walkLow[a]);
    lookExtras(walkHem[a], walkHat[a], walkScarf[a], walkBag[a]);
    mSwing = 0;
    if (l < 2) mSwing = swingOf(walkPhase[a]);
    drawMesh(M_MAN + walkWoman[a] * 3 + l, x, z, walkA[a]);
    mSwing = 0;
    lookReset();
    return;
  }
  if (t == 6) {
    carLights(braking);
    if (night == 1) recol[C_RALLY] = C_HEAD_LIT;
    mPitch = bodyPitch / 8;
    mRoll = bodyRoll / 8;
    drawMesh(M_HATCH, x, z, carA);
    mPitch = 0;
    mRoll = 0;
    carReset();
    carShadow(x, z, carA, 500, 1000);
    return;
  }
  if (t == 7) {
    lookSet(C_SKIN, C_HAIR, 80, 82);
    lookExtras(HIDE, HIDE, C_CLOTH0, HIDE);
    mSwing = swingOf(pedPhase);
    drawMesh(M_MAN, x, z, pedA);
    mSwing = 0;
    lookReset();
    return;
  }
  if (t == 8) {
    // a police car: white with a blue band, its bar flashing
    l = lodOf(d, D2_CAR0, D2_CAR1, D2_CAR2);
    hatchPlain();
    recol[C_PAINT] = C_TRIM;
    recol[C_STRIPE_W] = 85;
    recol[C_BAR] = C_BAR;
    recol[C_BAR_L] = C_BLUE;
    recol[C_BAR_R] = C_OFF;
    if (((flash / 4) & 1) == 1) {
      recol[C_BAR_L] = C_OFF;
      recol[C_BAR_R] = C_BLUE;
    }
    carLights(0);
    drawMesh(M_HATCH + l, x, z, copA[a]);
    carReset();
    if (l < 2) carShadow(x, z, copA[a], 500, 1000);
    return;
  }
  if (t == 11) {
    recol[C_MARK] = a;
    recol[C_MCAP] = a;
    if (((flash / 6) & 1) == 1) recol[C_MCAP] = C_WHITE;
    drawMesh(M_MARKER, x, z, 0);
    recol[C_MARK] = C_MARK;
    recol[C_MCAP] = C_MCAP;
    return;
  }
  if (t == 12) {
    // the passenger, and a yellow light beside them
    lookSet(pasSkin, pasHair, pasShirt, pasLow);
    lookExtras(pasShirt, HIDE, HIDE, 83);
    drawMesh(M_MAN + pasWoman * 3, x, z, 512);
    lookReset();
    recol[C_MARK] = C_YELLOW;
    recol[C_MCAP] = C_YELLOW;
    if (((flash / 6) & 1) == 1) recol[C_MCAP] = C_WHITE;
    drawMesh(M_MARKER, x + 420, z, 0);
    recol[C_MARK] = C_MARK;
    recol[C_MCAP] = C_MCAP;
    return;
  }
  // street furniture: plainer with distance, left out of a busy frame
  if (polyCount > PROP_BUDGET) return;
  l = lodOf(d, D2_PROP0, D2_PROP1, D2_PROP2);
  if (polyCount > WIN_BUDGET) {
    if (l < 2) l = 2;
  }
  if (t == 1) {
    recol[C_LEAF] = leafCol[a];
    drawMesh(M_TREE + l, x, z, 0);
    recol[C_LEAF] = C_LEAF;
    return;
  }
  if (t == 2) {
    if (night == 0) recol[C_LAMP] = C_TRIM;
    drawMesh(M_LAMP + l, x, z, 0);
    recol[C_LAMP] = C_LAMP;
    return;
  }
  if (t == 3) {
    // the lamp of each face: red at the top, amber, green
    k = (x + HALF_PITCH) / PITCH;
    l = (z + HALF_PITCH) / PITCH;
    for (int ax0 = 0; ax0 < 2; ax0++) {
      d = lightOf(k, l, ax0);
      recol[C_TL + ax0 * 3] = C_OFF;
      recol[C_TL + ax0 * 3 + 1] = C_OFF;
      recol[C_TL + ax0 * 3 + 2] = C_OFF;
      if (d == 2) recol[C_TL + ax0 * 3] = C_RED;
      if (d == 1) recol[C_TL + ax0 * 3 + 1] = C_AMBER;
      if (d == 0) recol[C_TL + ax0 * 3 + 2] = C_GREEN_L;
    }
    drawMesh(M_TLIGHT, x, z, a);
    return;
  }
  if (t == 9) drawMesh(M_STALL + l, x, z, a);
  if (t == 10) drawMesh(M_TABLE + l, x, z, a);
  if (t == 13) {
    if (l > 1) l = 1;
    drawMesh(M_BENCH + l, x, z, a);
  }
  if (t == 14) {
    if (l > 1) l = 1;
    drawMesh(M_FOUNTAIN + l, x, z, a);
  }
  if (t == 15) drawMesh(M_STOP + l, x, z, a);
  if (t == 16) {
    if (l > 1) l = 1;
    drawMesh(M_BUNTING + l, x, z, a);
  }
  if (t == 17) drawMesh(M_POLES, x, z, a);
}

// --- the blocks, and the order of everything ---
// Blocks of houses and the cloth hall hide what stands behind them. An
// object is in front of a block when it is on the camera's side of one of
// the fronts the camera sees: a ray from the camera then meets the object
// before it can meet the block. Otherwise it is behind, and the block must
// be drawn first. So, with the blocks taken nearest first, each object is
// drawn just after the last block it is behind, and before all the blocks
// after that one; objects among themselves go nearest first.
#define MAX_OCC 64
int obX0[64];
int obZ0[64];
int obX1[64];
int obZ1[64];
int obB[64];
int obD[64];
int obN = 0;
int itAfter[320];       // the last block the object is behind, -1 when none

void drawObjects() {
  int b;
  int t;
  int wx;
  int wz;
  int i;
  int f;
  int x;
  int z;
  itN = 0;
  addActors();
  for (int k = visN - 1; k >= 0; k--) {
    if (visD[k] < 36100) addProps(visI[k]);
  }
  // the blocks that hide things, nearest first
  obN = 0;
  for (int k = visN - 1; k >= 0; k--) {
    b = visI[k];
    t = blkType[b];
    wx = (b % 16) * PITCH;
    wz = (b / 16) * PITCH;
    if (obN < MAX_OCC) {
      if (t == 0) {
        obX0[obN] = wx + H0;
        obZ0[obN] = wz + H0;
        obX1[obN] = wx + H1;
        obZ1[obN] = wz + H1;
        obB[obN] = b;
        obD[obN] = visD[k];
        obN++;
      }
      if (t == 3) {
        obX0[obN] = wx + HALF_PITCH - 6144;
        obX1[obN] = wx + HALF_PITCH + 6144;
        obZ0[obN] = wz + HALF_PITCH - 3584;
        obZ1[obN] = wz + HALF_PITCH + 3584;
        obB[obN] = b;
        obD[obN] = visD[k];
        obN++;
      }
    }
  }
  for (int q = 0; q < itN; q++) {
    x = itX[q];
    z = itZ[q];
    itAfter[q] = 0 - 1;
    for (int k = 0; k < obN; k++) {
      f = 0;
      if (camX < obX0[k]) {
        if (x < obX0[k]) f = 1;
      }
      if (camX > obX1[k]) {
        if (x > obX1[k]) f = 1;
      }
      if (camZ < obZ0[k]) {
        if (z < obZ0[k]) f = 1;
      }
      if (camZ > obZ1[k]) {
        if (z > obZ1[k]) f = 1;
      }
      if (f == 0) itAfter[q] = k;
    }
  }
  for (int k = 0; k <= obN; k++) {
    for (int q = 0; q < itN; q++) {
      i = itOrd[q];
      if (itAfter[i] == k - 1) drawItem(i);
    }
    if (k < obN) {
      b = obB[k];
      wx = (b % 16) * PITCH;
      wz = (b / 16) * PITCH;
      if (blkType[b] == 0) {
        if (polyCount < MAX_POLY) drawHouses(b, wx, wz);
      } else {
        drawMesh(M_BELFRY + lodOf(obD[k], 6400, 22500, 1000000), wx + HALF_PITCH, wz + HALF_PITCH, 0);
      }
    }
  }
}

// The belfry shows over the roofs from all over the town: when its block is
// past the draw distance, it is drawn after everything else, in the haze.
void drawFarBelfry() {
  int x;
  int z;
  x = (BELFRY_B % 16) * PITCH + HALF_PITCH;
  z = (BELFRY_B / 16) * PITCH + HALF_PITCH;
  for (int k = 0; k < visN; k++) {
    if (visI[k] == BELFRY_B) return;
  }
  toCam(x, z);
  if (tZ < 4096) return;
  if (tX * 5 - tZ * 4 > 30000) return;
  if (0 - tX * 5 - tZ * 4 > 30000) return;
  drawMesh(M_BELFRY + 2, x, z, 0);
}

// ===== 9. THE GROUND =====
// Under one block, nearest first: crossings and rails near the camera, the
// light of the lamps at night, then the pavement round the houses or the
// flagstones of a square; the river and its quay.
void drawGround(int b, int d) {
  int ix;
  int iz;
  int wx;
  int wz;
  int t;
  int o;
  ix = b % 16;
  iz = b / 16;
  wx = ix * PITCH;
  wz = iz * PITCH;
  t = blkType[b];
  if (t == 2) {
    setQuad(wx + PITCH - ROAD_HALF - 400, wz, wx + PITCH - ROAD_HALF, wz + PITCH);
    flatCam(0, C_PAVE, 1);
    setQuad(wx - 80000, wz, wx + PITCH - ROAD_HALF - 400, wz + PITCH);
    flatCam(0, C_WATER, 0);
    return;
  }
  if (d < D2_MARKS) {
    if (d < D2_PROP1) {
      for (int j = 0; j < 5; j++) {
        o = j * 666 - 1536;
        if (ix > 1) {
          setQuad(wx + o, wz + ROAD_HALF + 128, wx + o + 384, wz + ROAD_HALF + 768);
          flatCam(0, C_WHITE, 1);
        }
        if (iz > 0) {
          setQuad(wx + ROAD_HALF + 128, wz + o, wx + ROAD_HALF + 768, wz + o + 384);
          flatCam(0, C_WHITE, 1);
        }
      }
    }
    // the rails: two to a track, a track each side of the street's middle
    for (int j = 0; j < 4; j++) {
      o = LANE - 369;
      if ((j & 1) == 1) o = LANE + 369;
      if (j > 1) o = 0 - o;
      if (tramStreet(ix, iz, 0) == 1) {
        setQuad(wx + o - 28, wz, wx + o + 28, wz + PITCH);
        flatCam(0, C_RAIL, 0);
      }
      if (tramStreet(ix, iz, 1) == 1) {
        setQuad(wx, wz + o - 28, wx + PITCH, wz + o + 28);
        flatCam(0, C_RAIL, 0);
      }
    }
  }
  if (t == 0) {
    if (night == 1) {
      if (d < D2_PROP1) {
        // the light of the lamps, half way along each side
        for (int s = 0; s < 4; s++) {
          if (hash2(b * 16 + s * 4 + 1, 31) % 10 < 6) {
            o = H0 + HSPAN / 2 + hash2(b * 16 + s * 4 + 1, 31) % 900;
            if (s == 0) setQuad(wx + o - 900, wz + ROAD_HALF - 900, wx + o + 900, wz + ROAD_HALF + 1000);
            if (s == 2) setQuad(wx + o - 900, wz + PITCH - ROAD_HALF - 1000, wx + o + 900, wz + PITCH - ROAD_HALF + 900);
            if (s == 1) setQuad(wx + PITCH - ROAD_HALF - 1000, wz + o - 900, wx + PITCH - ROAD_HALF + 900, wz + o + 900);
            if (s == 3) setQuad(wx + ROAD_HALF - 900, wz + o - 900, wx + ROAD_HALF + 1000, wz + o + 900);
            flatCam(0, C_POOL, 0);
          }
        }
      }
    }
    if (d < D2_PROP1) {
      // the kerbs
      setQuad(wx + ROAD_HALF, wz + ROAD_HALF, wx + PITCH - ROAD_HALF, wz + ROAD_HALF + 70);
      flatCam(0, C_COBBLE_D, 1);
      setQuad(wx + ROAD_HALF, wz + PITCH - ROAD_HALF - 70, wx + PITCH - ROAD_HALF, wz + PITCH - ROAD_HALF);
      flatCam(0, C_COBBLE_D, 1);
      setQuad(wx + ROAD_HALF, wz + ROAD_HALF, wx + ROAD_HALF + 70, wz + PITCH - ROAD_HALF);
      flatCam(0, C_COBBLE_D, 1);
      setQuad(wx + PITCH - ROAD_HALF - 70, wz + ROAD_HALF, wx + PITCH - ROAD_HALF, wz + PITCH - ROAD_HALF);
      flatCam(0, C_COBBLE_D, 1);
    }
    setQuad(wx + ROAD_HALF, wz + ROAD_HALF, wx + PITCH - ROAD_HALF, wz + PITCH - ROAD_HALF);
    flatCam(0, C_PAVE, 0);
  } else {
    setQuad(wx + ROAD_HALF + 900, wz + ROAD_HALF + 900, wx + PITCH - ROAD_HALF - 900, wz + PITCH - ROAD_HALF - 900);
    flatCam(0, C_PLAZA, 0);
  }
}

// --- the sky, the far town, the cobbles ---
int cobC[4];

// Row y of the road, cobbled: the pattern is cast on the ground, one step
// in the world for each pixel along the row; only the pixels still free
// are written.
void cobbleRow(int y) {
  int z;
  int f;
  int tx;
  int u;
  int v;
  int du;
  int dv;
  int b;
  int d;
  int x;
  int w;
  int lo;
  int n;
  int m;
  int fine;
  z = (camH * FOCAL) / (y - HORIZON);
  f = fogOf(z);
  cobC[0] = pal[C_MORTAR * 40 + f];
  cobC[1] = pal[C_COBBLE * 40 + f];
  cobC[2] = pal[C_COBBLE_L * 40 + f];
  cobC[3] = pal[C_COBBLE_D * 40 + f];
  fine = 0;
  if (z < COBBLE_FINE) fine = 1;
  // the world under the row's first pixel, within a tile of 16 units, as 24.16
  tx = (0 - HALF_W * z) / FOCAL;
  u = camX + (tx * cosA + z * sinA) / 4096;
  v = camZ + (z * cosA - tx * sinA) / 4096;
  u = (u & 4095) * 256 + 8388608;
  v = (v & 4095) * 256 + 8388608;
  du = (z * cosA) / (FOCAL * 16);
  dv = 0 - (z * sinA) / (FOCAL * 16);
  b = y * SCR_W;
  d = fbo + y * FB_W;
  x = 0;
  while (x < SCR_W) {
    w = (b + x) >> 5;
    lo = (b + x) & 31;
    n = 32 - lo;
    if (SCR_W - x < n) n = SCR_W - x;
    m = cov[w];
    if (m == 0 - 1) {
      u = u + du * n;
      v = v + dv * n;
    } else {
      if (fine == 1) {
        for (int i = 0; i < n; i++) {
          if (((m >> (lo + i)) & 1) == 0) fb[d + x + i] = cobC[cobT[((u >> 13) & 15) + ((v >> 9) & 240)]];
          u = u + du;
          v = v + dv;
        }
      } else {
        for (int i = 0; i < n; i++) {
          if (((m >> (lo + i)) & 1) == 0) fb[d + x + i] = cobC[cobT[256 + ((u >> 15) & 7) + ((v >> 12) & 56)]];
          u = u + du;
          v = v + dv;
        }
      }
    }
    x = x + n;
  }
}

// What nothing else covered: the stars, the far town against the sky, the
// sky's bands, the road (cobbled near the camera, plain in the distance).
void drawBackground() {
  int c;
  int o;
  int a;
  int x0;
  int h;
  int zrow;
  if (light[0] < 120) {
    for (int i = 0; i < 60; i++) {
      c = (starA[i] - camA + 1536) % 1024 - 512;
      if (c > 0 - 120) {
        if (c < 120) {
          o = starY[i] * SCR_W + HALF_W + (c * 1534) / 1000;
          spanCov(o, o + 1, 65535);
        }
      }
    }
  }
  // roofs and spires round the horizon, a column every 4 of the 1024 angles
  c = pal[C_SKYLINE * 40 + 6];
  for (int y = HORIZON - 15; y < HORIZON; y++) {
    h = HORIZON - y;
    a = camA * 256 - HALF_W * 167 + 1048576;
    x0 = 0 - 1;
    for (int x = 0; x < SCR_W; x++) {
      if (skyH[(a >> 10) & 255] >= h) {
        if (x0 < 0) x0 = x;
      } else {
        if (x0 >= 0) {
          spanCov(y * SCR_W + x0, y * SCR_W + x, c);
          x0 = 0 - 1;
        }
      }
      a = a + 167;
    }
    if (x0 >= 0) spanCov(y * SCR_W + x0, y * SCR_W + SCR_W, c);
  }
  for (int y = 0; y < SCR_H; y++) {
    o = y * SCR_W;
    if (y < HORIZON) {
      spanCov(o, o + SCR_W, skyC[(y * 6) / HORIZON]);
    } else {
      zrow = COBBLE_Z + 1;
      if (y > HORIZON) zrow = (camH * FOCAL) / (y - HORIZON);
      if (zrow < COBBLE_Z) {
        cobbleRow(y);
      } else {
        spanCov(o, o + SCR_W, rowCol[y]);
      }
    }
  }
}

// ===== 10. THE HUD =====
// --- the HUD: the wanted stars, the BUSTED banner ---
// B U S T E D, 5 x 7, a row a byte (bit 4 the left column)
uint8_t letters[42];

void initLetters() {
  letters[0] = 30; letters[1] = 17; letters[2] = 17; letters[3] = 30; letters[4] = 17; letters[5] = 17; letters[6] = 30;
  letters[7] = 17; letters[8] = 17; letters[9] = 17; letters[10] = 17; letters[11] = 17; letters[12] = 17; letters[13] = 14;
  letters[14] = 15; letters[15] = 16; letters[16] = 16; letters[17] = 14; letters[18] = 1; letters[19] = 1; letters[20] = 30;
  letters[21] = 31; letters[22] = 4; letters[23] = 4; letters[24] = 4; letters[25] = 4; letters[26] = 4; letters[27] = 4;
  letters[28] = 31; letters[29] = 16; letters[30] = 16; letters[31] = 30; letters[32] = 16; letters[33] = 16; letters[34] = 31;
  letters[35] = 30; letters[36] = 17; letters[37] = 17; letters[38] = 17; letters[39] = 17; letters[40] = 17; letters[41] = 30;
}

// A solid rectangle straight into the frame.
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

// A star as a diamond with a cross, 13 x 13, filled or dark.
void hudStar(int cx, int cy, int on) {
  int c;
  int w;
  int o;
  c = 16648;
  if (on == 1) c = 57599;
  for (int dy = 0 - 6; dy <= 6; dy++) {
    w = 6 - dy;
    if (dy < 0) w = 6 + dy;
    w = w / 2;
    if (dy == 0 - 1) w = 6;
    if (dy == 0) w = 6;
    if (dy == 1) w = 6;
    o = fbo + (cy + dy) * FB_W + cx;
    for (int dx = 0 - w; dx <= w; dx++) fb[o + dx] = c;
  }
}

void drawHud() {
  int x;
  int bits;
  for (int i = 0; i < 5; i++) {
    x = SCR_W - 12 - (4 - i) * 16;
    hudStar(x, 12, (i < wanted) * 1);
  }
  if (bannerT > 0) {
    hudRect(0, 92, SCR_W, 56, 120);
    for (int l = 0; l < 6; l++) {
      for (int row = 0; row < 7; row++) {
        bits = letters[l * 7 + row];
        for (int col = 0; col < 5; col++) {
          if (((bits >> (4 - col)) & 1) == 1) hudRect(110 + l * 32 + col * 5, 102 + row * 5, 5, 5, 65535);
        }
      }
    }
  }
}

// ===== 10b. MINIMAP =====
// A round map at the top left, turned with the camera: up is where you look.
// One pixel is 1024 (4 units); the player is the arrow in the middle, the
// police are dots, pinned to the rim when they are farther than the map shows.
// The tramway's ring is a yellow line along its streets, each tram a pale
// square on it; the cloth hall is dark, its belfry a bright dot.
#define MAP_CX 40
#define MAP_CY 40
#define MAP_R 34
int mapW[80];           // half width of each row of the disc, rim included
uint16_t mapCol[12];    // water, road, pavement, yard, square, houses, rim, arrow, tramway, cloth hall, belfry, tram

int rgb(int r, int g, int b) {
  int v;
  v = (r / 8) * 2048 + (g / 4) * 32 + b / 8;
  return (v & 255) * 256 + v / 256;
}

int isqrt(int n) {
  int r;
  r = 0;
  while ((r + 1) * (r + 1) <= n) r++;
  return r;
}

void initMap() {
  for (int k = 0; k <= 2 * MAP_R + 4; k++) mapW[k] = isqrt((MAP_R + 2) * (MAP_R + 2) - (k - MAP_R - 2) * (k - MAP_R - 2));
  mapCol[0] = rgb(40, 80, 150);
  mapCol[1] = rgb(54, 56, 64);
  mapCol[2] = rgb(150, 150, 146);
  mapCol[3] = rgb(104, 104, 102);
  mapCol[4] = rgb(176, 168, 150);
  mapCol[5] = rgb(196, 150, 110);
  mapCol[6] = rgb(20, 20, 26);
  mapCol[7] = rgb(255, 255, 255);
  mapCol[8] = rgb(236, 188, 40);
  mapCol[9] = rgb(112, 70, 62);
  mapCol[10] = rgb(255, 232, 150);
  mapCol[11] = rgb(244, 240, 224);
}

// 1 when (x, z) is on the middle line of a street of the tramway's ring.
int tramLine(int x, int z) {
  int k;
  int d;
  k = (x + HALF_PITCH) / PITCH;
  d = x - k * PITCH;
  if (d < 0) d = 0 - d;
  if (d < 600) {
    if (z >= TRAM_LO * PITCH - 600) {
      if (z <= TRAM_HI * PITCH + 600) {
        if (k == TRAM_LO) return 1;
        if (k == TRAM_HI) return 1;
      }
    }
  }
  k = (z + HALF_PITCH) / PITCH;
  d = z - k * PITCH;
  if (d < 0) d = 0 - d;
  if (d < 600) {
    if (x >= TRAM_LO * PITCH - 600) {
      if (x <= TRAM_HI * PITCH + 600) {
        if (k == TRAM_LO) return 1;
        if (k == TRAM_HI) return 1;
      }
    }
  }
  return 0;
}

// What the map shows at (x, z): an index into mapCol.
int mapAt(int x, int z) {
  int bx;
  int bz;
  int b;
  int t;
  int u;
  int v;
  if (x < 0) return 0;
  if (z < 0) return 0;
  bx = x / PITCH;
  bz = z / PITCH;
  if (bx >= CITY_N) return 0;
  if (bz >= CITY_N) return 0;
  if (tramLine(x, z) == 1) return 8;
  b = bz * 16 + bx;
  t = blkType[b];
  u = x - bx * PITCH;
  v = z - bz * PITCH;
  if (t == 2) {
    if (u < PITCH - ROAD_HALF) return 0;
    return 1;
  }
  if (u < ROAD_HALF) return 1;
  if (v < ROAD_HALF) return 1;
  if (u >= PITCH - ROAD_HALF) return 1;
  if (v >= PITCH - ROAD_HALF) return 1;
  if (t == 0) {
    if (u < H0) return 2;
    if (v < H0) return 2;
    if (u >= H1) return 2;
    if (v >= H1) return 2;
    if (u > H0 + HDEPTH) {
      if (u < H1 - HDEPTH) {
        if (v > H0 + HDEPTH) {
          if (v < H1 - HDEPTH) return 3;
        }
      }
    }
    return 5;
  }
  if (t == 3) {
    u = u - HALF_PITCH;
    v = v - HALF_PITCH;
    if (u < 0) u = 0 - u;
    if (v < 0) v = 0 - v;
    // the cloth hall, and its belfry in the middle
    if (u < 6144) {
      if (v < 3584) {
        if (u < 1700) {
          if (v < 1700) return 10;
        }
        return 9;
      }
    }
  }
  return 4;
}

// A tram on the map, when it is near enough to be on it: a pale square in a dark one.
void mapTram(int wx, int wz, int px, int pz) {
  int rx;
  int rz;
  int dx;
  int dy;
  int s;
  int co;
  s = sinT[camA];
  co = sinT[(camA + 256) & 1023];
  rx = (wx - px) / 64;
  rz = (wz - pz) / 64;
  dx = (rx * co - rz * s) / 65536;
  dy = 0 - (rx * s + rz * co) / 65536;
  if (dx * dx + dy * dy > (MAP_R - 4) * (MAP_R - 4)) return;
  hudRect(MAP_CX + dx - 3, MAP_CY + dy - 3, 6, 6, mapCol[6]);
  hudRect(MAP_CX + dx - 2, MAP_CY + dy - 2, 4, 4, mapCol[11]);
}

// A marker on the map for a point of the world, pinned to the rim when outside.
void mapDot(int wx, int wz, int px, int pz, int c) {
  int rx;
  int rz;
  int dx;
  int dy;
  int d;
  int s;
  int co;
  s = sinT[camA];
  co = sinT[(camA + 256) & 1023];
  rx = (wx - px) / 64;
  rz = (wz - pz) / 64;
  dx = (rx * co - rz * s) / 65536;
  dy = 0 - (rx * s + rz * co) / 65536;
  d = isqrt(dx * dx + dy * dy);
  if (d > MAP_R - 3) {
    dx = dx * (MAP_R - 3) / d;
    dy = dy * (MAP_R - 3) / d;
  }
  hudRect(MAP_CX + dx - 2, MAP_CY + dy - 2, 4, 4, c);
}

void drawMap() {
  int px;
  int pz;
  int s;
  int c;
  int w;
  int o;
  int dy;
  int x4;
  int z4;
  px = plX();
  pz = plZ();
  s = sinT[camA];
  c = sinT[(camA + 256) & 1023];
  // the rim, two pixels wider than the map
  for (int k = 0; k <= 2 * MAP_R + 4; k++) {
    w = mapW[k];
    o = fbo + (MAP_CY - MAP_R - 2 + k) * FB_W + MAP_CX;
    for (int x = 0 - w; x <= w; x++) fb[o + x] = mapCol[6];
  }
  for (int k = 2; k <= 2 * MAP_R + 2; k++) {
    w = mapW[k] - 2;
    dy = k - MAP_R - 2;
    o = fbo + (MAP_CY + dy) * FB_W + MAP_CX;
    // world point of the row's first pixel, in quarters of 24.8
    x4 = px * 4 - w * c - dy * s;
    z4 = pz * 4 + w * s - dy * c;
    for (int x = 0 - w; x <= w; x++) {
      if (x4 < 0) {
        fb[o + x] = mapCol[0];
      } else {
        if (z4 < 0) {
          fb[o + x] = mapCol[0];
        } else {
          fb[o + x] = mapCol[mapAt(x4 / 4, z4 / 4)];
        }
      }
      x4 = x4 + c;
      z4 = z4 - s;
    }
  }
  if (driving == 0) mapDot(carX, carZ, px, pz, 65287);
  for (int k = 0; k < NCOPS; k++) {
    if (copOn[k] == 1) {
      c = 248;
      if (((flash / 4) & 1) == 1) c = 7936;
      mapDot(copX[k], copZ[k], px, pz, c);
    }
  }
  for (int k = 0; k < NTRAMS; k++) mapTram(trX[k * 2], trZ[k * 2], px, pz);
  // the player, an arrow pointing up
  for (int r = 0; r < 8; r++) {
    w = r / 2;
    o = fbo + (MAP_CY - 4 + r) * FB_W + MAP_CX;
    for (int x = 0 - w; x <= w; x++) fb[o + x] = mapCol[7];
  }
  fb[fbo + (MAP_CY - 4) * FB_W + MAP_CX] = 248;
}

// ===== 10c. TITLE SCREEN =====
// The town at dusk: roofs and gables against the sky, the belfry, a tram
// passing with its windows lit. Up/down choose full screen (pixel size 2)
// or a 400x240 window, Enter starts.
uint8_t txFull[11] = {70, 85, 76, 76, 32, 83, 67, 82, 69, 69, 78};
uint8_t txWin[6] = {87, 73, 78, 68, 79, 87};
uint8_t txHelp[31] = {85, 80, 47, 68, 79, 87, 78, 58, 32, 83, 67, 82, 69, 69, 78, 32, 32, 32, 32, 69, 78, 84, 69, 82, 58, 32, 83, 84, 65, 82, 84};
uint8_t txTitle[7] = {84, 82, 65, 77, 87, 65, 89};
uint8_t txSub[8] = {79, 76, 68, 32, 84, 79, 87, 78};
uint8_t txTag0[28] = {68, 82, 73, 86, 69, 46, 32, 87, 65, 76, 75, 46, 32, 77, 73, 78, 68, 32, 84, 72, 69, 32, 84, 82, 65, 77, 83, 46};
int windowed = 0;

// 5x7 text, sc pixels a dot.
void drawText(int x, int y, uint8_t *t, int n, int sc, int col) {
  int g;
  int bits;
  for (int i = 0; i < n; i++) {
    g = (t[i] - 32) * 7;
    for (int r = 0; r < 7; r++) {
      bits = font[g + r];
      for (int cc = 0; cc < 5; cc++) {
        if (((bits >> (4 - cc)) & 1) == 1) hudRect(x + i * 6 * sc + cc * sc, y + r * sc, sc, sc, col);
      }
    }
  }
}

// Centred text with a shadow one dot down and right.
void textMid(int y, uint8_t *t, int n, int sc, int col, int sh) {
  int x;
  x = (SCR_W - n * 6 * sc + sc) / 2;
  drawText(x + sc, y + sc, t, n, sc, sh);
  drawText(x, y, t, n, sc, col);
}

// Linear mix of two colours given as r g b, t out of 256.
int mixC(int r0, int g0, int b0, int r1, int g1, int b1, int t) {
  return rgb(r0 + ((r1 - r0) * t) / 256, g0 + ((g1 - g0) * t) / 256, b0 + ((b1 - b0) * t) / 256);
}

void fillRows(int y0, int y1, int c) {
  hudRect(0, y0, SCR_W, y1 - y0, c);
}

// A row of houses standing on row y, up to hmax high, every other one with a
// gable; lit windows in colour w when w != 0.
void drawRoofs(int y, int hmax, int c, int w, int seedK) {
  int x;
  int p;
  int h;
  int bw;
  int bh;
  x = 0;
  p = seedK;
  while (x < SCR_W) {
    p++;
    h = p * 1103515245 + 12345;
    h = (h / 65536) & 32767;
    bw = 14 + h % 14;
    bh = 14 + (h / 32) % hmax;
    hudRect(x, y - bh, bw, bh, c);
    if ((h & 3) != 0) {
      for (int g = 1; g <= bw / 2; g++) hudRect(x + g, y - bh - g, bw - 2 * g, 1, c);
    } else {
      // a stepped gable
      for (int g = 1; g <= 3; g++) hudRect(x + g * 2, y - bh - g * 3, bw - g * 4, 3, c);
    }
    if (w != 0) {
      for (int wy = y - bh + 4; wy < y - 4; wy = wy + 7) {
        for (int wx = x + 3; wx < x + bw - 4; wx = wx + 5) {
          h = (h * 75 + 74) % 65537;
          if (h % 3 == 0) hudRect(wx, wy, 2, 3, w);
        }
      }
    }
    x = x + bw + 1;
  }
}

// The town at dusk, the title, the screen menu, a tram going by.
void titleTown(int t) {
  int c;
  int x;
  int w;
  int dark;
  for (int yy = 0; yy < 214; yy++) {
    if (yy < 110) {
      c = mixC(22, 28, 66, 120, 96, 136, (yy * 256) / 110);
    } else {
      c = mixC(120, 96, 136, 244, 164, 110, ((yy - 110) * 256) / 104);
    }
    fillRows(yy, yy + 1, c);
  }
  // the far town, the belfry over it, then the near roofs
  drawRoofs(196, 14, rgb(104, 84, 122), 0, 3);
  dark = rgb(76, 62, 100);
  hudRect(344, 96, 22, 100, dark);
  hudRect(341, 92, 28, 5, dark);
  hudRect(347, 78, 16, 14, dark);
  for (int g = 0; g < 22; g++) hudRect(355 - (22 - g) / 3, 56 + g, ((22 - g) * 2) / 3 + 1, 1, dark);
  for (int g = 0 - 5; g <= 5; g++) {
    w = isqrt(25 - g * g);
    hudRect(355 - w, 116 + g, w * 2 + 1, 1, rgb(255, 232, 170));
  }
  hudRect(355, 112, 1, 5, rgb(40, 30, 50));
  hudRect(355, 116, 4, 1, rgb(40, 30, 50));
  drawRoofs(214, 20, rgb(44, 36, 66), rgb(255, 214, 130), 11);
  // the street, its rails, the tram
  for (int yy = 214; yy < 240; yy++) fillRows(yy, yy + 1, mixC(52, 44, 70, 24, 20, 36, ((yy - 214) * 256) / 26));
  hudRect(0, 233, SCR_W, 1, rgb(150, 140, 160));
  hudRect(0, 237, SCR_W, 1, rgb(110, 100, 130));
  x = (t * 3) % 640 - 180;
  for (int k = 0; k < 2; k++) {
    hudRect(x + k * 82, 203, 78, 14, rgb(244, 236, 214));
    hudRect(x + k * 82, 217, 78, 12, rgb(232, 184, 32));
    hudRect(x + k * 82 + 3, 199, 72, 4, rgb(120, 122, 130));
    hudRect(x + k * 82 + 6, 229, 66, 4, rgb(30, 26, 40));
    for (int j = 0; j < 6; j++) hudRect(x + k * 82 + 5 + j * 12, 206, 9, 9, rgb(255, 226, 150));
    hudRect(x + k * 82, 216, 78, 1, rgb(122, 28, 28));
  }
  hudRect(x + 76, 209, 8, 16, rgb(40, 36, 50));
  hudRect(x + 118, 191, 1, 8, rgb(30, 26, 40));
  hudRect(x + 110, 190, 17, 1, rgb(30, 26, 40));
  hudRect(0, 189, SCR_W, 1, rgb(30, 26, 40));
  // the title: gilt letters with their shadow
  textMid(12, txTitle, 7, 6, rgb(255, 206, 84), rgb(40, 20, 50));
  textMid(62, txSub, 8, 3, rgb(244, 240, 226), rgb(40, 20, 50));
  textMid(92, txTag0, 28, 1, rgb(255, 232, 190), rgb(40, 20, 50));
  // the screen menu and the help line
  for (int k = 0; k < 2; k++) {
    c = rgb(255, 226, 200);
    if (k == windowed) {
      hudRect(120, 108 + k * 22, 160, 20, rgb(190, 60, 50));
      c = 65535;
    } else {
      hudRect(120, 108 + k * 22, 160, 20, rgb(40, 28, 60));
    }
    if (k == 0) textMid(111, txFull, 11, 2, c, rgb(24, 16, 40));
    if (k == 1) textMid(133, txWin, 6, 2, c, rgb(24, 16, 40));
  }
  if ((t / 8) % 2 == 0) textMid(158, txHelp, 31, 1, 65535, rgb(24, 16, 40));
}

// Shows the title until Enter is pressed and let go; up/down switch the screen at once.
void titleScreen() {
  int t;
  int k;
  int lastK;
  int seenE;
  t = 0;
  lastK = 0;
  seenE = 0;
  setWindow(windowed);
  while (1) {
    fbo = frameOffset();
    titleTown(t);
    present();
    t++;
    k = keyDown(KEY_UP) + keyDown(KEY_DOWN) * 2;
    if (k != 0) {
      if (lastK == 0) {
        if (k == 1) windowed = 0;
        if (k == 2) windowed = 1;
        setWindow(windowed);
      }
    }
    lastK = k;
    if (keyDown(KEY_ENTER) != 0) {
      seenE = 1;
    } else {
      if (seenE == 1) return;
    }
  }
}

// The car's headlights on the road: a trapezoid ahead of it.
int beamX[4] = {-410, 410, 920, -920};
int beamZ[4] = {1180, 1180, 4100, 4100};

void drawBeam() {
  int s;
  int c;
  int wxp;
  int wzp;
  s = sinT[carA];
  c = sinT[(carA + 256) & 1023];
  for (int i = 0; i < 4; i++) {
    wxp = carX + (beamX[i] * c + beamZ[i] * s) / 4096;
    wzp = carZ + (beamZ[i] * c - beamX[i] * s) / 4096;
    toCam(wxp, wzp);
    ax[i] = tX;
    az[i] = tZ;
  }
  flatCam(0, C_BEAM, 0);
}

// --- the mission HUD: what to do, the time left, money, speed, the clock ---
uint8_t txGo[33] = {68, 82, 73, 86, 69, 32, 79, 82, 32, 87, 65, 76, 75, 32, 84, 79, 32, 84, 72, 69, 32, 71, 82, 69, 69, 78, 32, 77, 65, 82, 75, 69, 82};
uint8_t txPick[21] = {80, 73, 67, 75, 32, 85, 80, 32, 84, 72, 69, 32, 80, 65, 83, 83, 69, 78, 71, 69, 82};
uint8_t txTake[25] = {83, 84, 79, 80, 32, 65, 84, 32, 84, 72, 69, 32, 89, 69, 76, 76, 79, 87, 32, 77, 65, 82, 75, 69, 82};
uint8_t txCheck[10] = {67, 72, 69, 67, 75, 80, 79, 73, 78, 84};
uint8_t txLose[15] = {76, 79, 83, 69, 32, 84, 72, 69, 32, 80, 79, 76, 73, 67, 69};
uint8_t txPassed[14] = {77, 73, 83, 83, 73, 79, 78, 32, 80, 65, 83, 83, 69, 68};
uint8_t txFailed[14] = {77, 73, 83, 83, 73, 79, 78, 32, 70, 65, 73, 76, 69, 68};
uint8_t txKmh[5] = {32, 75, 77, 47, 72};
uint8_t txRed[10] = {82, 69, 68, 32, 76, 73, 71, 72, 84, 32};
uint8_t tb[40];
int tbN = 0;

void tbText(uint8_t *t, int n) {
  for (int i = 0; i < n; i++) {
    tb[tbN] = t[i];
    tbN++;
  }
}

void tbNum(int v, int w) {
  int d;
  int k;
  d = 1;
  k = 1;
  while (d * 10 <= v) {
    d = d * 10;
    k++;
  }
  while (k < w) {
    tb[tbN] = 48;
    tbN++;
    k++;
  }
  while (d > 0) {
    tb[tbN] = 48 + (v / d) % 10;
    tbN++;
    d = d / 10;
  }
}

// tb drawn with its right edge at x.
void tbRight(int x, int y, int sc, int col) {
  drawText(x - tbN * 6 * sc + sc + sc, y + sc, tb, tbN, sc, 0);
  drawText(x - tbN * 6 * sc + sc, y, tb, tbN, sc, col);
}

void drawMissionHud() {
  int s;
  // the mission's target on the map
  if (mState == 0) mapDot(mX, mZ, plX(), plZ(), rgb(60, 230, 90));
  if (mState == 1) {
    if (mKind != 2) mapDot(mX, mZ, plX(), plZ(), rgb(255, 214, 40));
  }
  tbN = 0;
  if (mState == 0) tbText(txGo, 33);
  if (mState == 1) {
    if (mKind == 0) {
      if (mStep == 0) tbText(txPick, 21);
      if (mStep == 1) tbText(txTake, 25);
    }
    if (mKind == 1) {
      tbText(txCheck, 10);
      tb[tbN] = 32;
      tbN++;
      tbNum(mStep + 1, 1);
      tb[tbN] = 47;
      tbN++;
      tb[tbN] = 52;
      tbN++;
    }
    if (mKind == 2) tbText(txLose, 15);
  }
  textMid(6, tb, tbN, 1, 65535, 0);
  if (mState == 1) {
    if (mTime > 0) {
      s = mTime / 30;
      tbN = 0;
      tbNum(s / 60, 1);
      tb[tbN] = 58;
      tbN++;
      tbNum(s % 60, 2);
      s = 65535;
      if (mTime < 300) s = rgb(255, 70, 60);
      textMid(18, tb, tbN, 2, s, 0);
    }
  }
  // money under the stars, the clock under the map, the speed at the bottom
  tbN = 0;
  tb[0] = 36;
  tbN = 1;
  tbNum(cash, 1);
  tbRight(SCR_W - 4, 24, 2, rgb(120, 230, 110));
  tbN = 0;
  tbNum(clockMin / 60, 2);
  tb[tbN] = 58;
  tbN++;
  tbNum(clockMin % 60, 2);
  drawText(MAP_CX - 14, MAP_CY + MAP_R + 6, tb, tbN, 1, 65535);
  if (driving == 1) {
    s = carSpd;
    if (s < 0) s = 0 - s;
    tbN = 0;
    tbNum((s * 27) / 128, 1);
    tbText(txKmh, 5);
    tbRight(SCR_W - 6, SCR_H - 20, 2, 65535);
  }
  if (killT > 0) {
    tbN = 0;
    if (popRed == 1) tbText(txRed, 10);
    tb[tbN] = 43;
    tb[tbN + 1] = 36;
    tbN = tbN + 2;
    tbNum(popAmt, 1);
    textMid(40, tb, tbN, 2, rgb(120, 230, 110), 0);
  }
  if (msgT > 0) {
    if (bannerT == 0) {
      if (msgKind == 0) {
        textMid(80, txPassed, 14, 3, rgb(255, 214, 40), 0);
        tbN = 0;
        tb[0] = 43;
        tb[1] = 36;
        tbN = 2;
        tbNum(msgCash, 1);
        textMid(110, tb, tbN, 3, rgb(120, 230, 110), 0);
      } else {
        textMid(80, txFailed, 14, 3, rgb(255, 70, 60), 0);
      }
    }
  }
}

// One full frame, nearest first: the objects and the blocks of houses, then
// the ground, then the sky and the road where nothing else is.
void render() {
  fbo = frameOffset();
  polyCount = 0;
  sinA = sinT[camA];
  cosA = sinT[(camA + 256) & 1023];
  clearCov();
  collectBlocks();
  drawObjects();
  drawFarBelfry();
  if (night == 1) {
    if (driving == 1) drawBeam();
  }
  for (int k = visN - 1; k >= 0; k--) drawGround(visI[k], visD[k]);
  drawBackground();
  drawMap();
  drawHud();
  drawMissionHud();
  flash++;
}

// ===== 11. MAIN LOOP =====
// Fixed 30 Hz update decoupled from rendering, at most 3 steps per frame.
int main() {
  int last;
  int now;
  int acc;
  int run;
  if (loadAssets() == 0) return 1;
  genCity();
  carReset();
  initTrams();
  initActors();
  initLetters();
  initMap();
  initStars();
  relight();
  // the first mission starts at the second crossing ahead of the car
  mPoint(6, 5, 0);
  mX = 6 * PITCH + LANE;
  titleScreen();
  placeCamera();
  initRows();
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
    // Escape: back to the title screen (to change the screen), then on
    if (keyDown(KEY_QUIT) != 0) {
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
  static ScriptExecutable exec = parseScript(tramway);
  if (!exec.isExeExists()) {
    showCompileError();
    return;
  }
  printf("tramway: %u bytes of code, compiled in %u ms\n", (unsigned)exec.exe.binary_size, (unsigned)(millis() - t0));

  hid_keyboard_print_char = print_char;
  hid_keyboard_release_char = release_char;
  app_main_keyboard();
  touchKeysBegin(lcd, HID_KEY_SPACE, HID_KEY_ENTER, HID_KEY_ESC, HID_KEY_V, HID_KEY_T, HID_KEY_W); // the panel as keys (Touch5.h)

  statStart = micros();
  exec.execute("main");
  printf("tramway: the script has ended\n");
}

void loop() {
  delay(1000);
}
