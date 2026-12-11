#!/usr/bin/env python3
"""Compiles tools/farlantern.sc as C on this computer with the sketch's scripted
tour (300 frames: 40 of title, a simulated clock of 50 ms a frame) and prints
the checksum of every 10th frame: FarLantern.ino prints the same on the board
when built with RUN_TOUR=1.

  ./check_ref.py            # checksums
  ./check_ref.py --png      # also lantern_9.png ... from twelve frames (needs Pillow)
  ./check_ref.py --stats    # polygons drawn in each 10th frame
  ./check_ref.py --gif      # also lantern.gif, the tour from its 40th frame (needs Pillow)
"""
import os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
script = open(os.path.join(HERE, "farlantern.sc")).read()
script = re.sub(r"^external .*\n", "", script, flags=re.M).replace("int main() {", "int script_main() {")
FRAMES = (9, 45, 70, 100, 125, 150, 190, 215, 240, 260, 280, 299)
harness = r'''#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
uint16_t fb[384000];  /* one panel buffer: 800 x 480, colours byte-swapped */
static int frameNo = 0;
static unsigned char wadBytes[196608];
static int wadSize;
extern int polyCount;
int millis() { return frameNo * 50; }
#define TOUR 300
/* the same tour as FarLantern.ino's tourKey(): 40 frames of title, then the flight in to the dock, the chart, the market */
static int tourKey(int f, int key) {
  if (f < 40) return (key == 4 && f == 10) || (key == 3 && f == 20) || (key == 6 && (f == 38 || f == 39));
  f -= 40;
  switch (key) {
  TOURKEYS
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
    if (stats) { extern int mode, sub; printf("FRAME %d checksum %08x, %d polygons, mode %d.%d\n", frameNo, h, polyCount, mode, sub); }
    else printf("FRAME %d checksum %08x\n", frameNo, h);
  }
  for (unsigned k = 0; dumpFrames && k < sizeof(shots) / sizeof(shots[0]); k++) if (shots[k] == frameNo) {
    /* as plain RGB565, 400 x 240 */
    static uint16_t pic[96000];
    for (int i = 0; i < 96000; i++) { uint16_t v = fb[base + (i / 400) * 800 + i % 400]; pic[i] = (uint16_t)((v << 8) | (v >> 8)); }
    char n[32]; sprintf(n, "lantern_%d.raw", frameNo); FILE *o = fopen(n, "wb"); fwrite(pic, 2, 96000, o); fclose(o);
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
# the tour's keys, the same lines as in FarLantern.ino
ino = open(os.path.join(HERE, "..", "FarLantern.ino")).read()
a = ino.index("  switch (key) {", ino.index("static int tourKey")) + len("  switch (key) {\n")
harness = harness.replace("  TOURKEYS\n", ino[a:ino.index("  }\n  return 0;", a)])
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
src = os.path.join(work, "lantern_ref.c")
open(src, "w").write(harness + script + main)
exe = os.path.join(work, "lantern_ref")
wad = os.path.join(HERE, "..", "data", "lantern.wad")
subprocess.run(["cc", "-O1", "-fwrapv", "-w", '-DWADPATH="%s"' % wad, "-o", exe, src], check=True)
png = "--png" in sys.argv
args = (["dump"] if png else []) + (["stats"] if "--stats" in sys.argv else []) + (["gif"] if "--gif" in sys.argv else [])
out = subprocess.run([exe] + args, capture_output=True, text=True, cwd=work).stdout
print(out, end="")


def picture(path):
    from PIL import Image
    import struct
    px = struct.unpack("<96000H", open(path, "rb").read())
    im = Image.new("RGB", (400, 240))
    im.putdata([(((p >> 11) & 31) * 255 // 31, ((p >> 5) & 63) * 255 // 63, (p & 31) * 255 // 31) for p in px])
    return im


if png:
    from PIL import Image
    for n in FRAMES:
        picture(os.path.join(work, "lantern_%d.raw" % n)).resize((800, 480), Image.NEAREST).save("lantern_%d.png" % n)
if "--gif" in sys.argv:
    ims = [picture(os.path.join(work, "gif_%d.raw" % n)).quantize(128) for n in range(40, 300, 2)]
    ims[0].save("lantern.gif", save_all=True, append_images=ims[1:], duration=100, loop=0)
