#!/bin/sh
# Full-system tests: each sketch directory here is built as a real ESP32
# Arduino application (arduino-cli, esp32 core) and booted from its flash
# image under Espressif's QEMU (esp32 machine). Unlike test/qemu/, nothing
# is hand-assembled: scripts are compiled on the emulated chip by the real
# library, so this covers the loader, executable memory and the host-side
# runtime too. Each sketch prints "RESULT PASS" or "RESULT FAIL".
#
# Usage: QEMU=/path/to/qemu-system-xtensa ./run.sh [sketch ...]
# Needs arduino-cli with the esp32:esp32 core installed. Flash mode must be
# DIO: QEMU's flash model does not support QIO, the core's default.
set -e

: "${QEMU:?set QEMU to the Espressif qemu-system-xtensa binary path}"
FQBN="${FQBN:-esp32:esp32:esp32:FlashMode=dio,FlashFreq=40}"
TIMEOUT="${TIMEOUT:-60}"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"
mkdir -p "$BUILD_DIR"

if [ $# -eq 0 ]; then
    set -- $(cd "$SCRIPT_DIR" && ls -d */ | sed 's#/##' | grep -v '^build$')
fi

failed=0
for sketch in "$@"; do
    out="$BUILD_DIR/$sketch"
    rm -rf "$out"
    mkdir -p "$out"
    echo "== $sketch: building"
    arduino-cli compile --fqbn "$FQBN" --output-dir "$out" "$SCRIPT_DIR/$sketch" > "$out/build.log" 2>&1 ||
        { cat "$out/build.log"; echo "$sketch: BUILD FAILED"; failed=1; continue; }

    # A sketch that neither includes script_net.h nor has the line
    # #define USE_SCRIPT_NET must link none of the network: lwIP's
    # sockets, TLS and ping are 300 KB more in the application otherwise
    # (script_net.h's two hooks keep them out). One that has the line
    # must have it.
    if grep -q -E "script_net\.h|^#define USE_SCRIPT_NET" "$SCRIPT_DIR/$sketch/$sketch.ino"; then
        if grep -q "^#define USE_SCRIPT_NET" "$SCRIPT_DIR/$sketch/$sketch.ino" &&
            ! grep -q "mbedtls_ssl_handshake" "$out/$sketch.ino.elf"; then
            echo "$sketch: FAIL, #define USE_SCRIPT_NET did not link the network"
            failed=1
            continue
        fi
    elif grep -q "mbedtls_ssl_handshake" "$out/$sketch.ino.elf"; then
        echo "$sketch: FAIL, the network is linked into a sketch that does not use it"
        failed=1
        continue
    fi

    # QEMU's esp32 on a loaded machine (GitHub's runners) panics now and
    # then with "Cache disabled but cached memory region accessed", while
    # booting or later, in a different sketch each time; never on a
    # desktop. A run that panicked so, or never reached the sketch's
    # START line, is tried again, up to 5 times. Any other failure stands.
    for attempt in 1 2 3 4 5; do
        [ "$attempt" -gt 1 ] && note=" (attempt $attempt)" || note=""
        echo "== $sketch: running under QEMU$note"
        "$QEMU" -machine esp32 -nographic \
            -drive file="$out/$sketch.ino.merged.bin",if=mtd,format=raw > "$out/output.log" 2>&1 &
        pid=$!
        i=0
        while [ $i -lt "$TIMEOUT" ] && ! grep -q "RESULT" "$out/output.log"; do
            sleep 1
            i=$((i + 1))
        done
        kill -9 "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
        if ! grep -q "^START" "$out/output.log"; then
            echo "   no START line: QEMU did not boot the sketch"
        elif grep -q "Cache disabled but cached memory region accessed" "$out/output.log"; then
            echo "   QEMU's cache panic"
        else
            break
        fi
    done

    sed -n '/^START/,/^RESULT/p' "$out/output.log"
    if grep -q "RESULT PASS" "$out/output.log"; then
        echo "$sketch: PASS"
    else
        echo "$sketch: FAIL (see $out/output.log), its last lines:"
        tail -n 40 "$out/output.log"
        failed=1
    fi
done
[ $failed -eq 0 ] && echo "All full-system QEMU checks passed."
exit $failed
