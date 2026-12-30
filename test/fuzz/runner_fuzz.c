// Bare-metal QEMU runner for one fuzz program (see fuzz.py). Applies the
// relocations listed in script_bytes.h (from compile_script.cpp), binds
// the host functions the generated programs may call, runs main(), and
// prints everything the program emitted, one "EMIT <value>" line each,
// then "DONE". A crash or a hang shows up as a missing DONE.
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "script_bytes.h"

static void callVoid(void *entry)
{
#ifdef __riscv
    // (src/asm_riscv.h: s11 is the code's start + 2048)
    register void *target __asm__("t1") = entry;
    register uint8_t *table __asm__("s11") = (uint8_t *)script_code + 2048;
    __asm__ volatile("jalr ra, t1, 0" : "+r"(target) : "r"(table)
                     : "memory", "ra", "t0", "t2", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7", "t3", "t4", "t5", "t6",
                       "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7", "fa0", "fa1", "fa2", "fa3", "fa4", "fa5",
                       "fa6", "fa7", "ft8", "ft9", "ft10", "ft11");
#else
    register void *r8 __asm__("a8") = entry;
    __asm__ volatile("callx8 a8\n\t" : : "r"(r8) : "memory", "a10");
#endif
}

static uint8_t dataRegion[DATA_SIZE] __attribute__((aligned(16))); // as the loader gives it (asm_execute.cpp)

// Must match the definitions fuzz.py writes into the C reference.
static void host_emit(int v)
{
    printf("EMIT %d\n", v);
}
static int host_ext1(int v)
{
    return v * 3 + 1;
}
static int host_ext2(int a, int b)
{
    return a - 2 * b;
}

// Floats among the parameters and as the result, more than six of them: C
// has places of its own for floats on RISC-V.
static float host_fmix(float a, int b, float c)
{
    return a * b - c;
}
static int host_fmany(int a, float b, int c, int d, float e, int f, int g, int h, float i, int j, int k, int l)
{
    return a + (int)(b * 10) + c * 100 + d * 3 + (int)(e * 1000) + f * 5 + g * 7 + h * 11 + (int)(i * 100) + j * 13 + k * 17 + l * 19;
}
static float host_fnine(float a, float b, float c, float d, float e, float f, float g, float h, float i, int j, float k)
{
    return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 + i * 9 + j * 10 + k * 11;
}

// The built-in printfln(), whose values all come as 32-bit words (a float as
// its bits): one EMIT line a value, a %f in thousandths.
static void host_printfln(const char *format, ...)
{
    va_list words;
    va_start(words, format);
    for (const char *p = format; *p; p++)
    {
        if (*p != '%')
            continue;
        uint32_t word = va_arg(words, uint32_t);
        if (*++p == 'f')
        {
            float f;
            memcpy(&f, &word, 4);
            printf("EMIT %d\n", (int)(f * 1000 + (f < 0 ? -0.5f : 0.5f)));
        }
        else
            printf("EMIT %d\n", (int)word);
    }
    va_end(words);
}

int main()
{
    for (int i = 0; i < NUM_RELOC_SLOTS; i++)
        *(uint32_t *)(script_code + reloc_slot_offset[i]) = (uint32_t)dataRegion + reloc_slot_bincode[i];
    for (int i = 0; i < NUM_DATA3_RECORDS; i++)
        memcpy(dataRegion + data3_dest_addr[i], data3_blob + data3_blob_offset[i], data3_size[i]);
    if (NUM_VAR_SLOTS > 0)
    {
        printf("UNSUPPORTED external variable %s\n", var_name[0]);
        return 1;
    }
    for (int i = 0; i < NUM_EXT_SLOTS; i++)
    {
        uint32_t c = 0;
        // emitf(ffloat): the raw Q16.16 bits, compared exactly with a C model.
        if (!strcmp(ext_name[i], "emit") || !strcmp(ext_name[i], "emitf"))
            c = (uint32_t)(uintptr_t)host_emit;
        else if (!strcmp(ext_name[i], "ext1"))
            c = (uint32_t)(uintptr_t)host_ext1;
        else if (!strcmp(ext_name[i], "ext2"))
            c = (uint32_t)(uintptr_t)host_ext2;
        else if (!strcmp(ext_name[i], "fmix"))
            c = (uint32_t)(uintptr_t)host_fmix;
        else if (!strcmp(ext_name[i], "fmany"))
            c = (uint32_t)(uintptr_t)host_fmany;
        else if (!strcmp(ext_name[i], "fnine"))
            c = (uint32_t)(uintptr_t)host_fnine;
        else if (!strncmp(ext_name[i], "printfln", 8))
            c = (uint32_t)(uintptr_t)host_printfln;
        else
        {
            printf("UNSUPPORTED external function %s\n", ext_name[i]);
            return 1;
        }
        *(uint32_t *)(script_code + ext_slot_offset[i]) = c;
    }
#if HAS_FOOTER
    callVoid(script_code + FOOTER_ENTRY_OFFSET);
#endif
    callVoid(script_code + MAIN_ENTRY_OFFSET);
    printf("DONE\n");
    fflush(stdout);
    return 0;
}
