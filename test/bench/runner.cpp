// Bare-metal QEMU esp32s3 runner (see run.py): runs a kernel's script and
// the same source compiled by GCC, -O2 and -Os, and prints what each
// emitted, its instructions (CCOUNT under -icount) and its result.
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "script_bytes.h"

static uint8_t dataRegion[DATA_SIZE + 16] __attribute__((aligned(16)));
static int32_t emitted[64];
static int count;

static void hostEmit(int v)
{
    if (count < 64)
        emitted[count] = v;
    count++;
}
extern "C" float hostRoot(float x) { return sqrtf(x); }

#define NATIVE(ns)                         \
    namespace ns                           \
    {                                      \
    void kernelMain();                     \
    void emit(int v) { hostEmit(v); }      \
    float root(float x) { return hostRoot(x); } \
    }
NATIVE(o2)
NATIVE(os)

static void callVoid(void *entry)
{
    register void *r8 __asm__("a8") = entry;
    __asm__ volatile("callx8 a8\n\t" : : "r"(r8) : "memory", "a9", "a10", "a11", "a12", "a13", "a14", "a15",
                     "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", "f12", "f13", "f14", "f15");
}
static void scriptMain() { callVoid(script_code + MAIN_ENTRY_OFFSET); }

static inline uint32_t ccount()
{
    uint32_t v;
    __asm__ volatile("rsr.ccount %0" : "=r"(v));
    return v;
}

static void measure(const char *name, void (*f)())
{
    count = 0;
    uint32_t t = ccount();
    f();
    t = ccount() - t;
    printf("RUN %s %u", name, (unsigned)t);
    for (int i = 0; i < count && i < 64; i++)
        printf(" %d", (int)emitted[i]);
    printf("\n");
}

int main()
{
    {
        uint32_t cp;
        __asm__ volatile("rsr.cpenable %0" : "=r"(cp));
        cp |= 0xff;
        __asm__ volatile("wsr.cpenable %0; rsync" ::"r"(cp));
    }
    for (int i = 0; i < NUM_RELOC_SLOTS; i++)
        *(uint32_t *)(script_code + reloc_slot_offset[i]) = (uint32_t)dataRegion + reloc_slot_bincode[i];
    for (int i = 0; i < NUM_DATA3_RECORDS; i++)
        memcpy(dataRegion + data3_dest_addr[i], data3_blob + data3_blob_offset[i], data3_size[i]);
    for (int i = 0; i < NUM_EXT_SLOTS; i++)
    {
        uint32_t c = 0;
        if (!strcmp(ext_name[i], "emit"))
            c = (uint32_t)hostEmit;
        else if (!strcmp(ext_name[i], "root"))
            c = (uint32_t)hostRoot;
        else
        {
            printf("UNSUPPORTED %s\nDONE\n", ext_name[i]);
            return 1;
        }
        *(uint32_t *)(script_code + ext_slot_offset[i]) = c;
    }
#if HAS_FOOTER
    callVoid(script_code + FOOTER_ENTRY_OFFSET);
#endif
    printf("SIZE %d\n", SCRIPT_CODE_SIZE);
    measure("o2", o2::kernelMain);
    measure("os", os::kernelMain);
    measure("script", scriptMain);
    printf("DONE\n");
    fflush(stdout);
    return 0;
}
