#!/usr/bin/env python3
"""Takes pictures of the game: compiles tools/tramway.sc as C, sets the game
up as asked, holds keys, and saves chosen frames as PNG (needs Pillow).

  ./shots.py name "set" "keys" frames...

set:   name=value pairs, comma separated, applied on the first frame of the
       town (carX carZ carA clockMin view driving pedX pedZ pedA wanted cash);
       positions may be written in streets, as 6.5p (6.5 times the pitch)
keys:  key:from-to pairs, comma separated (3 up, 4 down, 1 left, 2 right,
       8 brake, 6 enter, 7 view), frames counted from the first of the town
frames: the frames to save, as name_<frame>.png; "stats" prints polygons
"""
import os, re, subprocess, sys, tempfile, struct

HERE = os.path.dirname(os.path.abspath(__file__))
name, sets, keys = sys.argv[1], sys.argv[2], sys.argv[3]
frames = [int(a) for a in sys.argv[4:] if a.isdigit()]
script = open(os.path.join(HERE, "tramway.sc")).read()
script = re.sub(r"^external .*\n", "", script, flags=re.M).replace("int main() {", "int script_main() {")
NAMES = "carX carZ carA carVA clockMin view driving pedX pedZ pedA wanted cash camA".split()
pokes = ""
for kv in filter(None, sets.split(",")):
    k, v = kv.split("=")
    assert k in NAMES, k
    v = "(int)(%s * 19456)" % v[:-1] if v.endswith("p") else v
    pokes += "    %s = %s;\n" % (k, v)
    if k == "carA":
        pokes += "    carVA = %s; camA = %s;\n" % (v, v)
    if k == "pedA":
        pokes += "    camA = %s;\n" % v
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
static unsigned char wadBytes[327680];
static int wadSize;
extern int polyCount, relit;
''' + "".join("extern int %s;\n" % n for n in NAMES) + r'''
void relight();
void initRows();
int millis() { return frameNo * 50; }
int keyDown(int key) {
  int f = frameNo - 3;
  if (frameNo < 3) return key == 6 && frameNo == 1;
''' + keyc + r'''  return 0;
}
void setWindow(int on) { }
int frameOffset() { return 0; }
int wadLoad(uint8_t *dst, int maxlen) { int n = wadSize < maxlen ? wadSize : maxlen; memcpy(dst, wadBytes, n); return n; }
static const int shots[] = {''' + ", ".join(str(f) for f in frames + [-1]) + r'''};
void present() {
  int f = frameNo - 3;
  if (frameNo == 2) {
''' + pokes + r'''    relight();
  }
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
int main(int argc, char **argv) {
  FILE *f = fopen(WADPATH, "rb");
  wadSize = fread(wadBytes, 1, sizeof(wadBytes), f);
  fclose(f);
  return script_main();
}
'''
work = tempfile.mkdtemp()
src = os.path.join(work, "shots.c")
open(src, "w").write(harness.replace(", relit;", ";") + script + main)
exe = os.path.join(work, "shots")
wad = os.path.join(HERE, "..", "data", "tram.wad")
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
