#include "vector_builtins.h"
#include "binding.h"
#include "asm_types.h"
#include <string.h>

#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO_ARCH_ESP32)
#include "sdkconfig.h"
#endif

#if CONFIG_IDF_TARGET_ESP32S3
#define VEC_PIE 1
#else
#define VEC_PIE 0
#endif

static inline int16_t sat16(int32_t v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
}

static inline int16_t opAdd(int16_t a, int16_t b) { return sat16((int32_t)a + b); }
static inline int16_t opSub(int16_t a, int16_t b) { return sat16((int32_t)a - b); }
static inline int16_t opMax(int16_t a, int16_t b) { return a > b ? a : b; }
static inline int16_t opMin(int16_t a, int16_t b) { return a < b ? a : b; }

#define SCALAR_LOOP(op, d, a, b, n)       \
    for (int32_t i_ = 0; i_ < (n); i_++)  \
        (d)[i_] = op((a)[i_], (b)[i_]);

void vadd16_scalar(int16_t *d, const int16_t *a, const int16_t *b, int32_t n) { SCALAR_LOOP(opAdd, d, a, b, n) }
void vsub16_scalar(int16_t *d, const int16_t *a, const int16_t *b, int32_t n) { SCALAR_LOOP(opSub, d, a, b, n) }
void vmax16_scalar(int16_t *d, const int16_t *a, const int16_t *b, int32_t n) { SCALAR_LOOP(opMax, d, a, b, n) }
void vmin16_scalar(int16_t *d, const int16_t *a, const int16_t *b, int32_t n) { SCALAR_LOOP(opMin, d, a, b, n) }

#if VEC_PIE
// The q registers are not known to GCC, which never uses them, so they
// keep their values from one asm statement to the next in these
// functions (none of them calls anything in between). FreeRTOS saves
// them on a task switch (the coprocessor is enabled on the task's first
// ee.* instruction).
//
// A source that is not 16-byte aligned: ee.ld.128.usar.ip loads the
// aligned block holding the address and sets SAR_BYTE to its offset;
// ee.src.q.qup joins it to the block before (qs0, then qs0 = qs1) shifted
// by SAR_BYTE. The first block is loaded before the loop, so k blocks
// read k+1 aligned blocks, the last one holding the last byte needed:
// nothing is read past it. Each source sets SAR_BYTE right before its own
// ee.src.q, so two sources with different offsets are fine.
static inline bool aligned16(const void *p) { return ((uintptr_t)p & 15) == 0; }

// dst aligned, blocks > 0
#define PIE_BINARY(INSN, d, a, b, blocks)                                                      \
    do                                                                                       \
    {                                                                                        \
        const bool aa_ = aligned16(a), ba_ = aligned16(b);                                   \
        const int16_t *pa_ = (a), *pb_ = (b);                                                \
        int16_t *pd_ = (d);                                                                  \
        if (!aa_)                                                                            \
            __asm__ volatile("ee.ld.128.usar.ip q4, %0, 16" : "+r"(pa_) : : "memory");       \
        if (!ba_)                                                                            \
            __asm__ volatile("ee.ld.128.usar.ip q5, %0, 16" : "+r"(pb_) : : "memory");       \
        for (int32_t k_ = (blocks); k_ > 0; k_--)                                            \
        {                                                                                    \
            if (aa_)                                                                         \
                __asm__ volatile("ee.vld.128.ip q0, %0, 16" : "+r"(pa_) : : "memory");       \
            else                                                                             \
                __asm__ volatile("ee.ld.128.usar.ip q6, %0, 16\n\t"                          \
                                 "ee.src.q.qup q0, q4, q6"                                   \
                                 : "+r"(pa_) : : "memory");                                  \
            if (ba_)                                                                         \
                __asm__ volatile("ee.vld.128.ip q1, %0, 16" : "+r"(pb_) : : "memory");       \
            else                                                                             \
                __asm__ volatile("ee.ld.128.usar.ip q7, %0, 16\n\t"                          \
                                 "ee.src.q.qup q1, q5, q7"                                   \
                                 : "+r"(pb_) : : "memory");                                  \
            __asm__ volatile(INSN " q2, q0, q1\n\t"                                          \
                             "ee.vst.128.ip q2, %0, 16"                                      \
                             : "+r"(pd_) : : "memory");                                      \
        }                                                                                    \
    } while (0)
#endif

// the head one at a time until dst is aligned, the blocks, the tail
#define VEC_BINARY(NAME, op, INSN)                                                  \
    void NAME(int16_t *d, const int16_t *a, const int16_t *b, int32_t n)            \
    {                                                                               \
        if (n <= 0)                                                                 \
            return;                                                                 \
        if (VEC_PIE && n >= 16)                                                     \
        {                                                                           \
            while (((uintptr_t)d & 15) && n > 0)                                    \
            {                                                                       \
                *d++ = op(*a++, *b++);                                              \
                n--;                                                                \
            }                                                                       \
            const int32_t blocks = n >> 3;                                          \
            VEC_PIE_BINARY(INSN, d, a, b, blocks);                                  \
            d += blocks * 8;                                                        \
            a += blocks * 8;                                                        \
            b += blocks * 8;                                                        \
            n -= blocks * 8;                                                        \
        }                                                                           \
        SCALAR_LOOP(op, d, a, b, n)                                                 \
    }

#if VEC_PIE
#define VEC_PIE_BINARY(INSN, d, a, b, blocks) \
    if (blocks > 0)                           \
    PIE_BINARY(INSN, d, a, b, blocks)
#else
#define VEC_PIE_BINARY(INSN, d, a, b, blocks)
#endif

VEC_BINARY(vadd16, opAdd, "ee.vadds.s16")
VEC_BINARY(vsub16, opSub, "ee.vsubs.s16")
VEC_BINARY(vmax16, opMax, "ee.vmax.s16")
VEC_BINARY(vmin16, opMin, "ee.vmin.s16")

void vfill16(uint16_t *d, int32_t value, int32_t n)
{
    if (n <= 0)
        return;
    const uint16_t v = (uint16_t)value;
#if VEC_PIE
    if (n >= 16)
    {
        while (((uintptr_t)d & 15) && n > 0)
        {
            *d++ = v;
            n--;
        }
        int32_t blocks = n >> 3;
        if (blocks > 0)
        {
            uint16_t one = v;
            const uint16_t *p = &one;
            __asm__ volatile("ee.vldbc.16 q0, %0" : : "r"(p) : "memory");
            uint16_t *pd = d;
            for (int32_t k = blocks; k > 0; k--)
                __asm__ volatile("ee.vst.128.ip q0, %0, 16" : "+r"(pd) : : "memory");
            d += blocks * 8;
            n -= blocks * 8;
        }
    }
#else
    // two values a word
    if (n >= 8)
    {
        if ((uintptr_t)d & 2)
        {
            *d++ = v;
            n--;
        }
        uint32_t *w = (uint32_t *)d;
        const uint32_t vv = v | ((uint32_t)v << 16);
        for (int32_t k = n >> 1; k > 0; k--)
            *w++ = vv;
        d = (uint16_t *)w;
        n &= 1;
    }
#endif
    for (int32_t i = 0; i < n; i++)
        d[i] = v;
}

void vcopy16(uint16_t *d, const uint16_t *s, int32_t n)
{
    if (n <= 0)
        return;
#if VEC_PIE
    if (n >= 16)
    {
        while (((uintptr_t)d & 15) && n > 0)
        {
            *d++ = *s++;
            n--;
        }
        const int32_t blocks = n >> 3;
        if (blocks > 0)
        {
            const uint16_t *ps = s;
            uint16_t *pd = d;
            if (aligned16(s))
            {
                for (int32_t k = blocks; k > 0; k--)
                    __asm__ volatile("ee.vld.128.ip q0, %0, 16\n\t"
                                     "ee.vst.128.ip q0, %1, 16"
                                     : "+r"(ps), "+r"(pd) : : "memory");
            }
            else
            {
                __asm__ volatile("ee.ld.128.usar.ip q4, %0, 16" : "+r"(ps) : : "memory");
                for (int32_t k = blocks; k > 0; k--)
                    __asm__ volatile("ee.ld.128.usar.ip q6, %0, 16\n\t"
                                     "ee.src.q.qup q0, q4, q6\n\t"
                                     "ee.vst.128.ip q0, %1, 16"
                                     : "+r"(ps), "+r"(pd) : : "memory");
            }
            d += blocks * 8;
            s += blocks * 8;
            n -= blocks * 8;
        }
    }
    for (int32_t i = 0; i < n; i++)
        d[i] = s[i];
#else
    memcpy(d, s, (size_t)n * 2);
#endif
}

void registerVectorBuiltins()
{
    // see registerBuiltinRuntimeFunctions(): a name the sketch bound
    // itself is kept
    struct
    {
        const char *ret, *name, *params;
        void *f;
    } const builtins[] = {
        {"void", "vfill16", "uint16_t *dst,int value,int n", (void *)vfill16},
        {"void", "vcopy16", "uint16_t *dst,uint16_t *src,int n", (void *)vcopy16},
        {"void", "vadd16", "s_int *dst,s_int *a,s_int *b,int n", (void *)vadd16},
        {"void", "vsub16", "s_int *dst,s_int *a,s_int *b,int n", (void *)vsub16},
        {"void", "vmax16", "s_int *dst,s_int *a,s_int *b,int n", (void *)vmax16},
        {"void", "vmin16", "s_int *dst,s_int *a,s_int *b,int n", (void *)vmin16},
    };
    for (const auto &b : builtins)
        if (findLink((char *)b.name, function) < 0)
            bindFunction((char *)b.ret, (char *)b.name, (char *)b.params, b.f);
}
