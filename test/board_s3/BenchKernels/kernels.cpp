// the kernels as C++, see BenchKernels.ino
#include <stdint.h>
#include "bench.h"
#pragma GCC optimize("wrapv")
typedef int16_t s_int;
#define main kernelMain
#include "kernels.h"
#undef main
const kernel kernels[] = {
#define X(n, k) { #n, k_##n::kernelMain, script_##n, k },
  KERNELS(X)
};
const int kernelCount = sizeof(kernels) / sizeof(kernels[0]);
