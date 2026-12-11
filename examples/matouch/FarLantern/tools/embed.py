#!/usr/bin/env python3
"""Puts tools/farlantern.sc back into FarLantern.ino, between R"EOF( and )EOF":
run it after changing the script."""
import os
HERE = os.path.dirname(os.path.abspath(__file__))
ino = os.path.join(HERE, "..", "FarLantern.ino")
src = open(ino).read()
a = src.index('R"EOF(') + 6
b = src.index(')EOF";')
script = open(os.path.join(HERE, "farlantern.sc")).read()
assert ')EOF"' not in script
open(ino, "w").write(src[:a] + script + src[b:])
print("FarLantern.ino: %d lines of script" % script.count("\n"))
