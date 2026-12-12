#!/usr/bin/env python3
"""Compiles tools/tramway.sc as C on this computer with the sketch's scripted
tour (240 frames: 40 of title, a simulated clock of 50 ms a frame) and prints
the checksum of every 10th frame: Tramway.ino prints the same on the board
when built with RUN_TOUR=1.

  ./check_ref.py            # checksums
  ./check_ref.py --png      # also tram_9.png ... from ten frames (needs Pillow)
  ./check_ref.py --stats    # polygons drawn in each 10th frame
  ./check_ref.py --gif      # also tram.gif, the tour from its 40th frame (needs Pillow)
"""
import os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
script = open(os.path.join(HERE, "tramway.sc")).read()
script = re.sub(r"^external .*\n", "", script, flags=re.M).replace("int main() {", "int script_main() {")
FRAMES = (9, 19, 45, 80, 99, 130, 145, 160, 200, 239)
harness = r'''#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
uint16_t fb[384000];  /* one panel buffer: 800 x 480, colours byte-swapped */
static int frameNo = 0;
static unsigned char wadBytes[327680];
static int wadSize;
extern int polyCount;
int millis() { return frameNo * 50; }
#define TOUR 240
/* the same tour as Tramway.ino's tourKey(): 40 frames of title, then the town */
static int tourKey(int f, int key) {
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
int keyDown(int key) { return frameNo < TOUR ? tourKey(frameNo, key) : 0; }
void setWindow(int on) { }
/* where the 400x240 picture starts: the top left corner, or the middle in a window */
int frameOffset() { extern int windowed; return windowed ? 120 * 800 + 200 : 0; }
int wadLoad(uint8_t *dst, int maxlen) { int n = wadSize < maxlen ? wadSize : maxlen; memcpy(dst, wadBytes, n); return n; }
static int dumpFrames = 0, stats = 0, gif = 0;
static const int shots[] = {SHOTS};
void present() {
  /* the checksum of the picture's 240 rows of 400 pixels, as the panel holds them */
  uint32_t h = 2166136261u;
  int base = frameOffset();
  for (int y = 0; y < 240; y++) {
    const uint8_t *b = (const uint8_t *)(fb + base + y * 800);
    for (int i = 0; i < 800; i++) h = (h ^ b[i]) * 16777619u;
  }
  if (frameNo % 10 == 9) {
    if (stats) printf("FRAME %d checksum %08x, %d polygons\n", frameNo, h, polyCount);
    else printf("FRAME %d checksum %08x\n", frameNo, h);
  }
  for (unsigned k = 0; dumpFrames && k < sizeof(shots) / sizeof(shots[0]); k++) if (shots[k] == frameNo) {
    /* as plain RGB565, 400 x 240 */
    static uint16_t pic[96000];
    for (int i = 0; i < 96000; i++) { uint16_t v = fb[base + (i / 400) * 800 + i % 400]; pic[i] = (uint16_t)((v << 8) | (v >> 8)); }
    char n[32]; sprintf(n, "tram_%d.raw", frameNo); FILE *o = fopen(n, "wb"); fwrite(pic, 2, 96000, o); fclose(o);
  }
  if (gif && frameNo >= 40 && frameNo % 2 == 0) {
    static uint16_t pic[96000];
    for (int i = 0; i < 96000; i++) { uint16_t v = fb[base + (i / 400) * 800 + i % 400]; pic[i] = (uint16_t)((v << 8) | (v >> 8)); }
    char n[32]; sprintf(n, "gif_%d.raw", frameNo); FILE *o = fopen(n, "wb"); fwrite(pic, 2, 96000, o); fclose(o);
  }
  frameNo++;
  if (frameNo == TOUR) exit(0);
}
'''.replace("SHOTS", ", ".join(str(f) for f in FRAMES))
main = r'''
int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "dump")) dumpFrames = 1; if (!strcmp(argv[i], "stats")) stats = 1; if (!strcmp(argv[i], "gif")) gif = 1; }
  FILE *f = fopen(WADPATH, "rb");
  if (!f) { printf("no art file: run mkwad.py first\n"); return 1; }
  wadSize = fread(wadBytes, 1, sizeof(wadBytes), f);
  fclose(f);
  return script_main();
}
'''
work = tempfile.mkdtemp()
src = os.path.join(work, "tram_ref.c")
open(src, "w").write(harness + script + main)
exe = os.path.join(work, "tram_ref")
wad = os.path.join(HERE, "..", "data", "tram.wad")
subprocess.run(["cc", "-O1", "-fwrapv", "-w", '-DWADPATH="%s"' % wad, "-o", exe, src], check=True)
png = "--png" in sys.argv
args = (["dump"] if png else []) + (["stats"] if "--stats" in sys.argv else []) + (["gif"] if "--gif" in sys.argv else [])
out = subprocess.run([exe] + args, capture_output=True, text=True, cwd=work).stdout
print(out, end="")
if png:
    from PIL import Image
    import struct
    for n in FRAMES:
        px = struct.unpack("<96000H", open(os.path.join(work, "tram_%d.raw" % n), "rb").read())
        im = Image.new("RGB", (400, 240))
        im.putdata([(((p >> 11) & 31) * 255 // 31, ((p >> 5) & 63) * 255 // 63, (p & 31) * 255 // 31) for p in px])
        im.resize((800, 480), Image.NEAREST).save("tram_%d.png" % n)
if "--gif" in sys.argv:
    from PIL import Image
    import struct
    ims = []
    for n in range(40, 240, 2):
        px = struct.unpack("<96000H", open(os.path.join(work, "gif_%d.raw" % n), "rb").read())
        im = Image.new("RGB", (400, 240))
        im.putdata([(((p >> 11) & 31) * 255 // 31, ((p >> 5) & 63) * 255 // 63, (p & 31) * 255 // 31) for p in px])
        ims.append(im.quantize(128))
    ims[0].save("tram.gif", save_all=True, append_images=ims[1:], duration=100, loop=0)
