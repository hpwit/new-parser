#!/usr/bin/env python3
"""Takes pictures of the game: compiles tools/farlantern.sc as C, starts a game,
runs a few statements of C on its first frame to set a scene up, holds keys,
and saves chosen frames as PNG (needs Pillow).

  ./shots.py name "statements" "keys" frames... [stats]

statements: C, with the script's own variables and functions at hand, such as
       "curSys = 7; arrive(900, 1); view = 1;"  or  "dock(); sub = 1; sel = 4;"
keys:  key:from-to pairs, comma separated (1 left, 2 right, 3 up, 4 down,
       5 escape, 6 enter, 7 view, 8 fire, 9 faster, 10 slower, 11 cruise,
       12 jump, 13 chart), frames counted from the first of the game
frames: the frames to save, as name_<frame>.png; "stats" prints polygons
"""
import os, re, subprocess, sys, tempfile, struct

HERE = os.path.dirname(os.path.abspath(__file__))
name, pokes, keys = sys.argv[1], sys.argv[2], sys.argv[3]
frames = [int(a) for a in sys.argv[4:] if a.isdigit()]
script = open(os.path.join(HERE, "farlantern.sc")).read()
script = re.sub(r"^external .*\n", "", script, flags=re.M).replace("int main() {", "int script_main() {")
keyc = ""
for kr in filter(None, keys.split(",")):
    k, r = kr.split(":")
    a, b = r.split("-")
    keyc += "  if (key == %s && f >= %s && f <= %s) return 1;\n" % (k, a, b)
last = max(frames) if frames else 60
harness = r'''#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
uint16_t fb[384000];
static int frameNo = 0;
static unsigned char wadBytes[196608];
static int wadSize;
extern int polyCount;
static void poke(void);
int millis() { return frameNo * 50; }
int keyDown(int key) {
  int f = frameNo - 2;
  if (frameNo < 3) return key == 6 && frameNo == 2;
''' + keyc + r'''  return 0;
}
void setWindow(int on) { }
int frameOffset() { return 0; }
int wadLoad(uint8_t *dst, int maxlen) { int n = wadSize < maxlen ? wadSize : maxlen; memcpy(dst, wadBytes, n); return n; }
static const int shots[] = {''' + ", ".join(str(f) for f in frames + [-1]) + r'''};
void present() {
  int f = frameNo - 2;
  if (frameNo == 2) poke();
  for (unsigned k = 0; k < sizeof(shots) / sizeof(shots[0]); k++) if (shots[k] == f) {
    static uint16_t pic[96000];
    for (int i = 0; i < 96000; i++) { uint16_t v = fb[(i / 400) * 800 + i % 400]; pic[i] = (uint16_t)((v << 8) | (v >> 8)); }
    char n[64]; sprintf(n, "shot_%d.raw", f); FILE *o = fopen(n, "wb"); fwrite(pic, 2, 96000, o); fclose(o);
    printf("frame %d: %d polygons\n", f, polyCount);
  }
  frameNo++;
  if (f >= ''' + str(last) + r''') exit(0);
}
'''
main = r'''
static void poke(void) {
''' + pokes + r'''
}
int main(int argc, char **argv) {
  FILE *f = fopen(WADPATH, "rb");
  wadSize = fread(wadBytes, 1, sizeof(wadBytes), f);
  fclose(f);
  return script_main();
}
'''
work = tempfile.mkdtemp()
src = os.path.join(work, "shots.c")
open(src, "w").write(harness + script + main)
exe = os.path.join(work, "shots")
wad = os.path.join(HERE, "..", "data", "lantern.wad")
subprocess.run(["cc", "-O1", "-fwrapv", "-w", '-DWADPATH="%s"' % wad, "-o", exe, src], check=True)
out = subprocess.run([exe], capture_output=True, text=True, cwd=work).stdout
if "stats" in sys.argv:
    print(out, end="")
from PIL import Image
for n in frames:
    px = struct.unpack("<96000H", open(os.path.join(work, "shot_%d.raw" % n), "rb").read())
    im = Image.new("RGB", (400, 240))
    im.putdata([(((p >> 11) & 31) * 255 // 31, ((p >> 5) & 63) * 255 // 63, (p & 31) * 255 // 31) for p in px])
    im.resize((800, 480), Image.NEAREST).save("%s_%d.png" % (name, n))
