#!/usr/bin/env python3
"""Puts tools/tramway.sc back into Tramway.ino, between R"EOF( and )EOF":
run it after changing the script."""
import os
HERE = os.path.dirname(os.path.abspath(__file__))
ino = os.path.join(HERE, "..", "Tramway.ino")
src = open(ino).read()
a = src.index('R"EOF(') + 6
b = src.index(')EOF";')
script = open(os.path.join(HERE, "tramway.sc")).read()
assert ')EOF"' not in script
open(ino, "w").write(src[:a] + script + src[b:])
print("Tramway.ino: %d lines of script" % script.count("\n"))
