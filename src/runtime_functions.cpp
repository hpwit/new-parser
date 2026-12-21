#include "script_tasks.h"
#include "runtime_functions.h"
#include "binding.h"
#include "asm_types.h"
#include "vector_builtins.h"
#include <csetjmp>
#include <cstring>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstdint>

// Upstream ESPLiveScript's execute_asm.h artiPrintf()/artiPrintfln()
// with their own format walk (below) -- genuine C varargs functions, called from compiled
// script code through the same "char*,Args" external-call marshaling
// every other Args-typed external uses (see asm_execute.h's callFunction()
// doc comment and visitnode.cpp's _visitCallFunctionTemplate() for how
// that marshaling places arguments). This only works correctly as of the
// fix to asm_parser.cpp's ".bytes" pseudo-op handling (it used to
// silently discard a string literal's actual byte values, keeping only
// its reserved size -- so the format string pointer these receive used
// to point at zeroed memory, not real text).
//
// A script passes every argument as 32 bits, a float as its bit pattern,
// while C's %f reads a double: so the format is walked here and each
// argument printed with its own snprintf(), %f/%e/%g reading those 32
// bits back as a float. Length modifiers are dropped (all arguments are
// 32 bits).
static void scriptVprintf(const char *format, va_list ap)
{
    char spec[24];
    char out[96];
    for (const char *f = format; *f; f++)
    {
        if (*f != '%')
        {
            putchar(*f);
            continue;
        }
        if (f[1] == '%')
        {
            putchar('%');
            f++;
            continue;
        }
        int n = 0;
        spec[n++] = *f++;
        while (*f && strchr("-+ #0123456789.", *f) && n < (int)sizeof(spec) - 3)
            spec[n++] = *f++;
        while (*f && strchr("hlLqjzt", *f))
            f++;
        if (*f == 0)
            break;
        char conv = *f;
        spec[n++] = conv;
        spec[n] = 0;
        switch (conv)
        {
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A':
        {
            uint32_t bits = va_arg(ap, uint32_t);
            float value;
            memcpy(&value, &bits, 4);
            snprintf(out, sizeof(out), spec, (double)value);
            break;
        }
        case 's':
        {
            const char *str = va_arg(ap, const char *);
            if (str == NULL)
                str = "(null)";
            if (n == 2) // plain %s: any length
            {
                fputs(str, stdout);
                continue;
            }
            snprintf(out, sizeof(out), spec, str);
            break;
        }
        case 'p':
            snprintf(out, sizeof(out), spec, va_arg(ap, void *));
            break;
        default: // d i u x X o c
            snprintf(out, sizeof(out), spec, va_arg(ap, int));
            break;
        }
        fputs(out, stdout);
    }
}

static void artiPrintf(char const *format, ...)
{
    va_list argp;
    va_start(argp, format);
    scriptVprintf(format, argp);
    va_end(argp);
}

static void artiPrintfln(char const *format, ...)
{
    va_list argp;
    va_start(argp, format);
    scriptVprintf(format, argp);
    printf("\r\n");
    va_end(argp);
}

// A script-held uint32_t is just a real heap address, reinterpreted --
// the same trick every other external pointer in this repo already uses
// (an internal global's address, an external array's base). This DSL has
// no pointer-dereference syntax of its own, so writeInt()/readInt() stand
// in for the `*(int*)(buf+offset) = v`/`*(int*)(buf+offset)` a script
// can't write directly. See examples/MemoryAllocator/MemoryAllocator.ino
// for the design this was first prototyped as (bound by hand there via
// bindFunction() before script-author): built in here instead so every
// script gets alloc()/free()/writeInt()/readInt() the same way it
// already gets printf()/printfln(), with no external declaration or
// per-sketch bindFunction() call needed.
static uint32_t artiAlloc(int32_t size)
{
    return (uint32_t)(uintptr_t)malloc((size_t)size);
}
static void artiFree(uint32_t p)
{
    free((void *)(uintptr_t)p);
}
static void artiWriteInt(uint32_t p, int32_t offset, int32_t value)
{
    *(int32_t *)((uint8_t *)(uintptr_t)p + offset) = value;
}
static int32_t artiReadInt(uint32_t p, int32_t offset)
{
    return *(int32_t *)((uint8_t *)(uintptr_t)p + offset);
}

void (*onScriptRuntimeError)(const runtime_error_struct *error) = NULL;

// See runtime_functions.h. `handle` is the script's own _handle_ word:
// the ScriptExecutable that owns the script, or the bare `executable`
// when there is no wrapper (asm_execute.cpp's fillHandleWord()). Either
// way it is the address of an `executable` -- ScriptExecutable's only
// data member is its `exe`, at offset 0 (asserted in its constructor).
// When nothing is unwinding (the script was entered some other way than
// through asm_execute.cpp, e.g. a hand-written runner), the error is
// still recorded and reported, and the script's own `retw.n` after this
// call skips the store and returns from the function it was in, as v1
// does.
static void artiSafeModeError(const char *name, uint32_t size, uint32_t index, uint32_t handle)
{
    runtime_error_struct info;
    info.error = true;
    info.size = size;
    info.index = (int32_t)index;
    if (name != NULL)
    {
        strncpy(info.array, name, sizeof(info.array) - 1);
        info.array[sizeof(info.array) - 1] = 0;
    }

    executable *ex = (executable *)(uintptr_t)handle;
    if (ex != NULL)
        ex->runtimeError = info;

    if (onScriptRuntimeError != NULL)
        onScriptRuntimeError(&info);
    else
        printf("Execution error: index %d is out of bounds for array '%s' (size %u)\r\n",
               (int)info.index, info.array, (unsigned)info.size);

    // the current task's own unwind point: one of the script's tasks
    // (startTask()) or the host's entry
    void *unwind = ex != NULL ? scriptCurrentUnwind(ex) : NULL;
    if (unwind != NULL)
        longjmp(*(jmp_buf *)unwind, 1);
}

static const char *handleFunctions[32];
static int handleFunctionCount = 0;

void addHandleFunction(const char *name)
{
    if (name == NULL || isHandleFunction(name) || handleFunctionCount >= 32)
        return;
    handleFunctions[handleFunctionCount++] = name;
}

bool isHandleFunction(const char *name)
{
    for (int i = 0; i < handleFunctionCount; i++)
        if (strcmp(handleFunctions[i], name) == 0)
            return true;
    return false;
}

static const char *callbackFunctions[8];
static int8_t callbackArguments[8];
static int callbackFunctionCount = 0;

void addCallbackFunction(const char *name, int argument)
{
    if (name == NULL || argument < 0 || callbackArgument(name) >= 0 || callbackFunctionCount >= 8)
        return;
    callbackFunctions[callbackFunctionCount] = name;
    callbackArguments[callbackFunctionCount++] = (int8_t)argument;
}

int callbackArgument(const char *name)
{
    for (int i = 0; i < callbackFunctionCount; i++)
        if (strcmp(callbackFunctions[i], name) == 0)
            return callbackArguments[i];
    return -1;
}

static ScriptProperty properties[24];
static int propertyCount = 0;

void addProperty(const char *name, int id, const char *setter, const char *getter)
{
    if (name == NULL || setter == NULL || scriptProperty(name) != NULL || propertyCount >= 24)
        return;
    properties[propertyCount++] = {name, id, setter, getter};
}

const ScriptProperty *scriptProperty(const char *name)
{
    for (int i = 0; i < propertyCount; i++)
        if (strcmp(properties[i].name, name) == 0)
            return &properties[i];
    return NULL;
}

// plain data, zero before any static initializer runs
static void (*options[4])(void);
static int optionCount = 0;
static bool builtinsRegistered = false;

bool scriptEnableOption(void (*registration)(void))
{
    for (int i = 0; i < optionCount; i++)
        if (options[i] == registration)
            return true;
    if (registration != NULL && optionCount < 4)
        options[optionCount++] = registration;
    // enabled after the built-ins were registered: now
    if (builtinsRegistered && registration != NULL)
        registration();
    return true;
}

static void registerCoreRuntimeFunctions();

void registerBuiltinRuntimeFunctions()
{
    static bool registered = false;
    if (registered)
        return;
    registered = true;
    registerCoreRuntimeFunctions();
    builtinsRegistered = true;
    // the options the sketch asked for (USE_SCRIPT_UI...), after the
    // built-ins, which keep their places
    for (int i = 0; i < optionCount; i++)
        options[i]();
}

static void registerCoreRuntimeFunctions()
{

    // bindFunction() always appends (binding.cpp has no dedup-by-name
    // check), and findLink() -- what the assembler/loader actually use
    // to resolve a call -- returns the *first* match. So skip a name
    // the caller already bound before Parser::parse() ran (whatever it
    // was bound to, including NULL as a deliberate placeholder, as
    // test_sc_examples.cpp's host test harness does) rather than add a
    // second, permanently-shadowed entry.
    if (findLink((char *)"printf", function) < 0)
        bindFunction((char *)"void", (char *)"printf", (char *)"char* format,Args", (void *)artiPrintf);
    if (findLink((char *)"printfln", function) < 0)
        bindFunction((char *)"void", (char *)"printfln", (char *)"char* format,Args", (void *)artiPrintfln);
    if (findLink((char *)"alloc", function) < 0)
        bindFunction((char *)"uint32_t", (char *)"alloc", (char *)"int bytes", (void *)artiAlloc);
    if (findLink((char *)"free", function) < 0)
        bindFunction((char *)"void", (char *)"free", (char *)"uint32_t block", (void *)artiFree);
    if (findLink((char *)"writeInt", function) < 0)
        bindFunction((char *)"void", (char *)"writeInt", (char *)"uint32_t block,int offset,int value", (void *)artiWriteInt);
    if (findLink((char *)"readInt", function) < 0)
        bindFunction((char *)"int", (char *)"readInt", (char *)"uint32_t block,int offset", (void *)artiReadInt);
    if (findLink((char *)"safeModeError", function) < 0)
        bindFunction((char *)"void", (char *)"safeModeError", (char *)"char*,uint32_t,uint32_t,uint32_t",
                     (void *)artiSafeModeError);
    registerVectorBuiltins();
    registerScriptTaskBuiltins();
}
