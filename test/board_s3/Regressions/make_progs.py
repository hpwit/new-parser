#!/usr/bin/env python3
"""Writes progs.h: every program of test/fuzz/regressions, its script and the
number and hash of the values its C reference emits (compiled and run on
this computer). Run it after adding a regression program."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FUZZ = os.path.join(HERE, "..", "..", "fuzz")
sys.path.insert(0, FUZZ)
os.environ.setdefault("XTENSA_GCC", "unused")
os.environ.setdefault("QEMU", "unused")
import fuzz  # noqa: E402  (render)
import json  # noqa: E402

D = os.path.join(FUZZ, "regressions")
files = sorted(os.listdir(D))
texts, rows = [], []
for f in files:
    if f.endswith(".json"):
        name = f[:-5]
        prog = json.load(open(os.path.join(D, f)))
        script, c = fuzz.render(prog, False), fuzz.render(prog, True)
    elif f.endswith(".sc") and f[:-3] + ".c" in files and f[:-3] + ".json" not in files:
        name = f[:-3]
        script, c = open(os.path.join(D, f)).read(), open(os.path.join(D, name + ".c")).read()
    else:
        continue
    work = tempfile.mkdtemp()
    open(os.path.join(work, "a.c"), "w").write(c)
    subprocess.run(["cc", "-O0", "-fwrapv", "-w", "-o", os.path.join(work, "a"), os.path.join(work, "a.c")], check=True)
    out = subprocess.run([os.path.join(work, "a")], capture_output=True, text=True).stdout
    values = [int(l.split()[1]) for l in out.splitlines() if l.startswith("EMIT ")]
    h = 0
    for v in values:
        h = (h * 31 + (v & 0xFFFFFFFF) + 1) & 0xFFFFFFFF
    texts.append('static const char s_%s[] = R"EOS(%s)EOS";' % (name, script))
    rows.append('    {"%s", s_%s, %d, %uu},' % (name, name, len(values), h))
open(os.path.join(HERE, "progs.h"), "w").write(
    "// Written by make_progs.py from test/fuzz/regressions: do not edit.\n#pragma once\n#include <stdint.h>\n\n"
    + "\n".join(texts)
    + "\n\nstruct Program\n{\n    const char *name, *script;\n    int count;    // values emitted\n    uint32_t hash; // of them\n};\n"
    + "static const Program programs[] = {\n" + "\n".join(rows) + "\n};\n")
print("%d programs" % len(rows))
