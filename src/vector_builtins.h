#pragma once
#ifndef __VECTOR_BUILTINS__
#define __VECTOR_BUILTINS__
// Built-in functions on arrays of 16-bit values (RGB565 pixels, s_int
// samples), always available to a script like printf:
//
//   vfill16(dst, value, n)    dst[i] = value
//   vcopy16(dst, src, n)      dst[i] = src[i]          (no overlap)
//   vadd16(dst, a, b, n)      dst[i] = a[i] + b[i]     saturated, signed
//   vsub16(dst, a, b, n)      dst[i] = a[i] - b[i]     saturated, signed
//   vmax16(dst, a, b, n)      dst[i] = max(a[i], b[i]) signed
//   vmin16(dst, a, b, n)      dst[i] = min(a[i], b[i]) signed
//
// n is the number of elements. On the ESP32-S3 they use the PIE vector
// unit, 8 values per instruction: the first elements one at a time until
// dst is 16-byte aligned, then blocks of 8 (a source that is not aligned
// the same way is read with ee.ld.128.usar + ee.src.q), then the last
// ones. Elsewhere, plain loops. dst may be a or b (in place).
#include <stdint.h>

void vfill16(uint16_t *dst, int32_t value, int32_t n);
void vcopy16(uint16_t *dst, const uint16_t *src, int32_t n);
void vadd16(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);
void vsub16(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);
void vmax16(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);
void vmin16(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);

// the same done one element at a time, whatever the chip (for tests)
void vadd16_scalar(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);
void vsub16_scalar(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);
void vmax16_scalar(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);
void vmin16_scalar(int16_t *dst, const int16_t *a, const int16_t *b, int32_t n);

// binds them (if not bound already), from registerBuiltinRuntimeFunctions()
void registerVectorBuiltins();

#endif
