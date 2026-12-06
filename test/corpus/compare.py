#!/usr/bin/env python3
"""Compiles every script of the repository with two versions of the
compiler and compares the machine code, with and without vector code.

  ./compare.py                    # the work tree against HEAD
  ./compare.py main               # the work tree against a branch or commit
  ./compare.py v2.2.2 main        # two commits
  ./compare.py --time main        # also the time each took, in all

A script is a .sc file, or an R"EOF( ... )EOF" string in a sketch, under
examples/ and test/. A change meant to keep the code as it is (a faster
compiler, a cleanup) must print "0 differ" twice and nothing under it;
a change to the code it makes lists every script whose code moved, with
the difference in bytes.

Each compiler is test/fuzz/compile_script.cpp built with -O2 from that
version's src/ (in test/corpus/build/, kept between runs for a commit).
Exit status 1 when a script differs or no longer compiles.
"""
import argparse
import concurrent.futures
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
BUILD = os.path.join(HERE, "build")
TOOL = os.path.join(REPO, "test", "fuzz", "compile_script.cpp")


def git(*args):
    return subprocess.run(["git", "-C", REPO] + list(args), capture_output=True, text=True, check=True).stdout.strip()


def compiler(ref):
    """The compile_script binary for a git ref, or for the work tree (None)."""
    os.makedirs(BUILD, exist_ok=True)
    if ref is None:
        src = os.path.join(REPO, "src")
        out = os.path.join(BUILD, "compile_script_worktree")
    else:
        sha = git("rev-parse", "--short", ref + "^{commit}")
        out = os.path.join(BUILD, "compile_script_" + sha)
        if os.path.exists(out):
            return out
        tree = os.path.join(BUILD, "src_" + sha)
        shutil.rmtree(tree, ignore_errors=True)
        os.makedirs(tree)
        archive = subprocess.run(["git", "-C", REPO, "archive", sha, "src"], capture_output=True, check=True).stdout
        subprocess.run(["tar", "x", "-C", tree], input=archive, check=True)
        src = os.path.join(tree, "src")
    sources = sorted(os.path.join(src, f) for f in os.listdir(src) if f.endswith(".cpp"))
    cxx = os.environ.get("CXX", "c++")
    subprocess.run([cxx, "-std=c++17", "-O2", "-w", "-I" + src, "-o", out, TOOL] + sources, check=True)
    return out


def scripts():
    found = {}
    for base in ("examples", "test"):
        for d, _, files in os.walk(os.path.join(REPO, base)):
            if "/build" in d or "/failures" in d:
                continue
            for f in files:
                if " 2." in f:  # Finder's copies
                    continue
                p = os.path.join(d, f)
                rel = os.path.relpath(p, REPO)
                if f.endswith(".sc"):
                    found[rel] = open(p, errors="replace").read()
                elif f.endswith((".ino", ".h", ".cpp")):
                    t = open(p, errors="replace").read()
                    for i, m in enumerate(re.finditer(r'R"EOF\((.*?)\)EOF"', t, re.S)):
                        found["%s#%d" % (rel, i)] = m.group(1)
    return found


def build(comp, text, vec, work):
    fd, path = tempfile.mkstemp(suffix=".sc", dir=work)
    with os.fdopen(fd, "w") as f:
        f.write(text)
    env = dict(os.environ)
    env.pop("ASM_VECTORIZE", None)
    if vec:
        env["ASM_VECTORIZE"] = "1"
    t0 = time.perf_counter()
    try:
        r = subprocess.run([comp, path], capture_output=True, text=True, cwd=work, env=env, timeout=120)
    except subprocess.TimeoutExpired:
        return None, 0.0
    finally:
        os.unlink(path)
    spent = time.perf_counter() - t0
    if r.returncode:
        return None, spent
    code = "".join(l for l in r.stdout.splitlines() if l.startswith("0x"))
    m = re.search(r"SCRIPT_CODE_SIZE (\d+)", r.stdout)
    return (int(m.group(1)), hashlib.sha1(code.encode()).hexdigest(), hashlib.sha1(r.stdout.encode()).hexdigest()), spent


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("old", nargs="?", default="HEAD")
    ap.add_argument("new", nargs="?", help="default: the work tree")
    ap.add_argument("--time", action="store_true", help="print the time each compiler took")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    old, new = compiler(a.old), compiler(a.new)
    work = tempfile.mkdtemp()
    found = sorted(scripts().items())
    bad = False
    for vec in (False, True):
        jobs = []
        with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
            for name, text in found:
                jobs.append((name, pool.submit(build, old, text, vec, work), pool.submit(build, new, text, vec, work)))
            same = diff = neither = newly_ok = newly_bad = delta = 0
            told = tnew = 0.0
            changed = []
            for name, fa, fb in jobs:
                (ra, ta), (rb, tb) = fa.result(), fb.result()
                told += ta
                tnew += tb
                if ra is None and rb is None:
                    neither += 1
                elif ra is None:
                    newly_ok += 1
                    changed.append("%s: now compiles (%d bytes)" % (name, rb[0]))
                elif rb is None:
                    newly_bad += 1
                    changed.append("%s: NO LONGER COMPILES" % name)
                elif ra[:2] == rb[:2]:
                    same += 1
                    if ra[2] != rb[2]:
                        changed.append("%s: the same code, other relocation records or data" % name)
                else:
                    diff += 1
                    delta += rb[0] - ra[0]
                    changed.append("%s: %+d bytes (was %d)" % (name, rb[0] - ra[0], ra[0]))
        print("vector code %s: %d scripts, %d compile to the same code, %d differ (%+d bytes in all), "
              "%d compile only now, %d no longer, %d with neither"
              % ("on" if vec else "off", len(found), same, diff, delta, newly_ok, newly_bad, neither))
        for c in changed:
            print("   ", c)
        if a.time:
            print("    time: %.1f s, then %.1f s (%+.0f%%)" % (told, tnew, 100.0 * (tnew - told) / told if told else 0))
        bad = bad or diff > 0 or newly_bad > 0 or any("relocation" in c for c in changed)
    shutil.rmtree(work, ignore_errors=True)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
