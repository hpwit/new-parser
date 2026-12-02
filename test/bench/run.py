#!/usr/bin/env python3
"""Benchmark kernels: each kernels/*.sc is both a script and valid C++, so
the script and GCC run the very same source.

Every kernel is run bare-metal on QEMU's esp32s3: the script (plain, then
with the loops vectorized) and the C++ at -O2 and -Os. What they emit must
be what the same source emits on the host. The instructions executed are
counted exactly (QEMU's -icount), so a change of the compiler shows up to
the instruction; they are not cycles (a division or a load counts as one):
for times use the sketch, test/board_s3/BenchKernels.

  ./run.py [kernel ...]      the table
  ./run.py --check           fails if a script executes more instructions
                             or is larger than in baseline.json
  ./run.py --update          rewrites baseline.json
  ./run.py --sketch          rewrites the sketch's kernels.h

Environment: XTENSA_S3_GCC (the g++ next to it is used), QEMU.
"""
import argparse
import concurrent.futures
import glob
import json
import os
import re
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
KERNELS = os.path.join(HERE, "kernels")
BASELINE = os.path.join(HERE, "baseline.json")
SKETCH = os.path.join(HERE, "..", "board_s3", "BenchKernels", "kernels.h")
sys.path.insert(0, os.path.join(HERE, "..", "fuzz"))
os.environ.setdefault("XTENSA_GCC", "unused")
os.environ.setdefault("QEMU", "unused")
import fuzz  # noqa: E402  (build_compiler)

GCC = os.environ.get("XTENSA_S3_GCC", os.path.expanduser(
    "~/.espressif/tools/xtensa-esp-elf/esp-14.2.0_20240906/xtensa-esp-elf/bin/xtensa-esp32s3-elf-gcc"))
GXX = GCC[:-3] + "g++"
QEMU = os.environ.get("QEMU") if os.environ.get("QEMU") != "unused" else os.path.expanduser(
    "~/.espressif/tools/qemu-xtensa/esp_develop_9.0.0_20240606/qemu/bin/qemu-system-xtensa")
# -icount shift=4: 16 ns an instruction; CCOUNT runs at 40 MHz
PER_COUNT = 25 / 16
FLAGS = ["-fwrapv", "-w", "-fsingle-precision-constant", "-fno-exceptions", "-fno-rtti"]
HOST_MAIN = """#include <stdio.h>
#include <math.h>
namespace o2 { void kernelMain(); void emit(int v) { printf("%d ", v); } float root(float x) { return sqrtf(x); } }
int main() { o2::kernelMain(); printf("\\n"); }
"""
# kernels the compiler gets wrong today, {name: why}: run, reported as known,
# not failures; one that passes is reported, to be taken off the list
KNOWN = {
}


class Failed(Exception):
    pass


def sh(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.returncode:
        raise Failed((r.stderr + r.stdout)[-1500:])
    return r.stdout


def boot(elf, log):
    with open(log, "w") as f:
        q = subprocess.Popen([QEMU, "-machine", "esp32s3", "-nographic", "-icount", "shift=4,align=off,sleep=off",
                              "-kernel", elf], stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        deadline = time.time() + 60
        text = ""
        while time.time() < deadline and q.poll() is None:
            time.sleep(0.1)
            text = open(log, errors="replace").read()
            if "\nDONE" in text:
                break
        q.kill()
        q.wait()
    if "\nDONE" not in text:
        raise Failed("crash or hang: " + text[-300:])
    out = {}
    for l in text.splitlines():
        w = l.split()
        if w[:1] == ["RUN"]:
            out[w[1]] = (round(int(w[2]) * PER_COUNT), [int(x) for x in w[3:]])
        elif w[:1] == ["SIZE"]:
            out["size"] = int(w[1])
        elif w[:1] == ["UNSUPPORTED"]:
            raise Failed(l)
    return out


def run(compiler, name):
    sc = os.path.join(KERNELS, name + ".sc")
    work = tempfile.mkdtemp(prefix="bench_")
    kdef = ['-DKERNEL="%s"' % sc]
    native = os.path.join(HERE, "native.cpp")
    main = os.path.join(work, "main.cpp")
    open(main, "w").write(HOST_MAIN)
    ref = os.path.join(work, "ref")
    sh(["c++", "-std=c++17", "-O0", "-ffp-contract=off", "-DNAME=o2", *[f for f in FLAGS if "single" not in f],
        *kdef, "-o", ref, native, main])
    res = {"expected": [int(x) for x in sh([ref], timeout=30).split()]}
    objs = []
    for ns, opt in (("o2", "-O2"), ("os", "-Os")):
        o = os.path.join(work, ns + ".o")
        sh([GXX, "-mlongcalls", opt, *FLAGS, "-DNAME=" + ns, *kdef, "-c", "-o", o, native])
        res[ns + "_size"] = sum(int(x) for l in sh([GCC[:-3] + "size", "-A", o]).splitlines()
                                for x in l.split()[1:2] if l.startswith((".text", ".literal")))
        objs.append(o)
    for mode in ("plain", "vec"):
        t = time.time()
        env = {k: v for k, v in os.environ.items() if k != "ASM_VECTORIZE"}
        if mode == "vec":
            env["ASM_VECTORIZE"] = "1"
        out = sh([compiler, sc], cwd=work, env=env)
        header = "\n".join(l for l in out.splitlines() if l.startswith(("static", "#define", "0x", "};")))
        if mode == "vec" and header == res["header"]:
            res["vec"] = None
            break
        if mode == "plain":
            res["header"] = header
        inc = os.path.join(work, mode)
        os.makedirs(inc)
        open(os.path.join(inc, "script_bytes.h"), "w").write(header + "\n")
        elf = os.path.join(work, mode + ".elf")
        sh([GXX, "-mlongcalls", "-specs=sim.elf.specs", "-O1", "-fwrapv", "-w", "-I" + inc, "-o", elf,
            os.path.join(HERE, "runner.cpp"), *objs, "-lm"])
        r = boot(elf, os.path.join(work, mode + ".log"))
        if mode == "plain":
            res["o2"], res["os"] = r["o2"], r["os"]
        res[mode] = r["script"]
        res[mode + "_size"] = r["size"]
    for k in ("plain", "vec", "o2", "os"):
        if res[k] and res[k][1] != res["expected"]:
            raise Failed("%s emitted %s, expected %s" % (k, res[k][1], res["expected"]))
    return res


def write_sketch(names):
    out = ["// Written by test/bench/run.py --sketch from test/bench/kernels: do not edit.",
           "// Each kernel twice: as C++ in a namespace, and as a script's text.", ""]
    for n in names:
        src = open(os.path.join(KERNELS, n + ".sc")).read()
        cpp = re.sub(r"(\d\.\d+)", r"\1f", re.sub(r"(?m)^external .*\n", "", src.rstrip()))  # floats, as in the script
        out += ["namespace k_%s\n{" % n, cpp, "}", "static const char script_%s[] = R\"EOF(" % n,
                src.rstrip(), ")EOF\";", ""]
    out += ["#define KERNELS(X) \\"] + ["    X(%s, %d) \\" % (n, n in KNOWN) for n in names] + [""]
    os.makedirs(os.path.dirname(SKETCH), exist_ok=True)
    open(SKETCH, "w").write("\n".join(out) + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("kernels", nargs="*")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--update", action="store_true")
    ap.add_argument("--sketch", action="store_true")
    args = ap.parse_args()
    names = args.kernels or sorted(os.path.basename(f)[:-3] for f in glob.glob(KERNELS + "/*.sc"))
    if args.sketch:
        write_sketch(names)
        return 0
    compiler = fuzz.build_compiler()
    base = json.load(open(BASELINE)) if os.path.exists(BASELINE) else {}
    new, failed, product, n = {}, 0, 1.0, 0

    def one(name):
        try:
            return run(compiler, name)
        except (Failed, subprocess.TimeoutExpired) as e:
            return str(e)

    print("instructions  %9s %9s %9s %9s  %7s %7s   bytes %6s %6s" %
          ("C++ -O2", "C++ -Os", "script", "vector", "scr/O2", "scr/Os", "-Os", "script"))
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for name, r in zip(names, pool.map(one, names)):
            if isinstance(r, str) and name in KNOWN:
                print("%-12s known failure: %s" % (name, KNOWN[name]))
                continue
            if name in KNOWN:
                print("%-12s PASSES NOW: take it off KNOWN" % name)
            if isinstance(r, str):
                print("%-12s FAIL %s" % (name, r))
                failed += 1
                continue
            vec = r["vec"][0] if r["vec"] else 0
            p = r["plain"][0]
            print("%-12s  %9d %9d %9d %9s  %7.2f %7.2f         %6d %6d" %
                  (name, r["o2"][0], r["os"][0], p, vec or "-", p / r["o2"][0], p / r["os"][0],
                   r["os_size"], r["plain_size"]))
            product *= p / r["o2"][0]
            n += 1
            new[name] = {"instructions": p, "vector": vec, "bytes": r["plain_size"]}
            if args.check:
                for k, v in new[name].items():
                    b = base.get(name, {}).get(k)
                    # CCOUNT moves by a count or two from run to run
                    if b is not None and v > b * 1.001 + 4:
                        print("   WORSE %s: %d, was %d" % (k, v, b))
                        failed += 1
    if n:
        print("geometric mean of script / C++ -O2: %.2f" % product ** (1 / n))
    if args.update:
        base.update(new)
        json.dump(base, open(BASELINE, "w"), indent=1, sort_keys=True)
        open(BASELINE, "a").write("\n")
    print("all pass" if failed == 0 else "%d failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
