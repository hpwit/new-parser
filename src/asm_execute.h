#pragma once
#ifndef __ASM_EXECUTE__
#define __ASM_EXECUTE__
// The loader: takes a Binary from createBinary() (src/asm_parser.h),
// allocates real memory for it, patches every external/internal reference
// through binding.h's binded_assets/findLink, and lets the caller invoke
// the resulting machine code directly. Ported from the upstream
// ESPLiveScript execute_asm.h, scoped down to a single script with no
// arguments and no concurrent-task scheduling (upstream's execute.h is a
// ~900-line FreeRTOS multi-task scheduler this project doesn't need).
//
// Verified under QEMU (Espressif's esp32 machine model) against real
// generated code: both a plain arithmetic/control-flow script and a
// script calling an external function through this exact relocation
// scheme produced the correct results on an emulated Xtensa CPU. Actual
// physical hardware has not been tested.
#include "asm_types.h"
#include "asm_serialize.h"
#include "arguments.h"

//static int32_t callXtensaDirect(void *entry, const int32_t *args, int nargs);
// Allocates memory for `bin`, relocates every external/internal reference
// via binded_assets, and copies the code in. On error, ex.error.error is
// non-zero and no memory has been leaked (nothing else is populated).
executable createExecutableFromBinary(Binary *bin);

// The same for a saved binary (serializeBinary()'s bytes) read through
// read(ctx, buf, len): from a file on flash or an SD card, without holding
// the whole file. The code goes straight from the reader into its
// executable block; only the relocation table and the literals after the
// code are read into the heap, and only while loading.
executable loadExecutableFromStream(ScriptReadFunction read, void *ctx);

// Diagnostic dump: prints every function this executable exposes as a
// callable entry point (i.e. everything callFunction()/
// runExecutableWithArgs() can find by name), one per line, with its
// address as an offset from ex->start_program -- the same "relative
// address" callFunction() itself adds to start_program to get the real
// call target. Call this any time after createExecutableFromBinary()
// has returned a loaded executable (ex->start_program/ex->functions
// populated); does nothing useful before that. Skips wrapper records
// (see isWrapperRecord()'s comment in asm_execute.cpp) -- they share
// their plain counterpart's name and aren't independently callable, so
// listing both would just show duplicate-looking names.
void printExecutableFunctions(executable *ex);

// Diagnostic dump: same idea as binary_hex.h's printBinaryHex(), but for
// a *loaded* executable instead of the pre-load Binary. Dumps the
// relocated instruction bytes actually sitting in ex->start_program
// (ex->binary_size bytes -- on-target this is real MALLOC_CAP_EXEC
// memory, already relocation-patched and cache-synced, unlike Binary's
// binary_data which still has zeroed placeholder slots/literals) and the
// data region at ex->data (ex->data_size bytes), as two clearly labeled
// sections. Does nothing if ex is NULL or ex->start_program is NULL (e.g.
// createExecutableFromBinary() failed).
void printExecutableHex(executable *ex);

// Calls any function declared in the script by name (e.g. "fib" for a
// script that declares `int fib(int n) {...}`), passing up to 6 int32_t
// (or float, reinterpreted as raw bits) arguments directly in registers
// a10..a15 -- the same calling convention compiled call8 callers use
// (e.g. how the script's own main() calls another script function), and
// the same registers a parameterized function's own body reads its
// incoming arguments from (see visitnode.cpp's
// _visitdefInputArgumentsNode). If `result` is non-NULL, writes whatever
// ends up in a10 after the call: the standard Xtensa windowed ABI's
// return-value register, which is also exactly where the compiled code
// for a script's `return expr;` leaves its value (see visitnode.cpp) --
// so this doubles as reading the function's return value, when it has
// one; garbage otherwise. No-op (returns false) if not actually compiled
// for Xtensa, since a10..a15 aren't valid register names on any other
// target.
//
// Every declared function -- with parameters or without, "main" or any
// other name -- gets exactly one header record now (see asm_parser.cpp's
// createBinaryHeader and asm_execute.cpp's isWrapperRecord() comment for
// the argument-marshaling wrapper this project used to also generate,
// and why it doesn't anymore): the function's own real address, callable
// exactly this way.
//
// Returns false if no declared function is named `name`.
bool callFunction(executable *ex, const char *name, const int32_t *args, int nargs, int32_t *result);

// Resolve a function by name and, when provided, its parameter signature
// (e.g. "(num)"). The returned record is owned by the executable.
const globalcall *findScriptFunction(executable *ex, const char *name, const char *signature = NULL);
bool callResolvedScriptFunction(executable *ex, const globalcall *target,
                                const int32_t *args, int nargs, int32_t *result);

// Same as above, but taking a typed Arguments list (arguments.h, ported
// from upstream ESPLiveScript) instead of a raw int32_t array -- nicer
// when the caller wants to mix int and float arguments without having to
// reinterpret float bits by hand. Internally just does that
// reinterpretation and forwards to the array-based overload; still capped
// at 6 arguments (a10..a15), same as it is there.
bool callFunction(executable *ex, const char *name, Arguments *args, int32_t *result);

// Calls the script's main() with no arguments -- matches upstream
// execute_asm.h's own convention for the program's entry point, which
// has no return value to worry about losing.
void runExecutable(executable *ex);

// Calls the script's main() passing `nargs` 4-byte argument values --
// same direct register-passing convention as callFunction() (see its
// doc comment), just restricted to the function named "main". For
// calling any *other* declared function, or reading a return value, use
// callFunction() instead -- it works for any name, not just "main".
bool runExecutableWithArgs(executable *ex, const int32_t *args, int nargs);

// Same as above, but taking a typed Arguments list -- see callFunction()'s
// Arguments overload for why.
bool runExecutableWithArgs(executable *ex, Arguments *args);

// Releases the memory createExecutableFromBinary allocated.
// The number of parameters of the script's function `name`, -1 if it has
// none of that name (script_tasks.cpp checks a task function with it).
int scriptFunctionArgs(executable *ex, const char *name);

void freeExecutable(executable *ex);

// Where scripts' machine code goes. By default it is
// heap_caps_malloc(size, MALLOC_CAP_EXEC) on an esp32 (malloc() on a
// host), freed by freeExecutable(). The code needs one contiguous block of
// executable internal RAM, which a busy firmware may have broken up long
// before a large script loads; such a host can set a block aside at boot
// and hand it out here. alloc returns NULL when it has nothing big enough;
// release gets every pointer alloc returned. NULL, NULL restores the
// default. Set it before loading a script, not while one is loaded.
// Where scripts loaded from now on keep their machine code:
//   SCRIPT_CODE_IRAM   executable internal RAM (MALLOC_CAP_EXEC, or the
//                      block setExecutableAllocator() hands out): the
//                      default, the fastest
//   SCRIPT_CODE_PSRAM  PSRAM, on an ESP32-S3 or -S31 with PSRAM: written through
//                      its data address and run through the instruction
//                      bus's view of the same memory (0x42000000 + what
//                      0x3C000000 + n holds), as ESP-IDF's ELF loader runs
//                      code from PSRAM. Leaves the internal RAM alone; the
//                      code is fetched through the cache, so a large script
//                      may run slower.
//   SCRIPT_CODE_AUTO   internal RAM when a block is free, else PSRAM: a
//                      large script still loads once the internal RAM is
//                      broken up.
// Returns false (and changes nothing) for PSRAM or AUTO when this chip or
// build can't run code from PSRAM. A script keeps the memory it was loaded
// into; executableCodeMemory() says which (SCRIPT_CODE_IRAM or _PSRAM).
enum ScriptCodeMemory
{
    SCRIPT_CODE_IRAM,
    SCRIPT_CODE_PSRAM,
    SCRIPT_CODE_AUTO
};
bool setScriptCodeMemory(ScriptCodeMemory where);
ScriptCodeMemory scriptCodeMemory();
ScriptCodeMemory executableCodeMemory(const executable *ex);

typedef void *(*ExecutableAllocFunction)(size_t size);
typedef void (*ExecutableFreeFunction)(void *code);
void setExecutableAllocator(ExecutableAllocFunction alloc, ExecutableFreeFunction release);

#endif
