#pragma once
struct kernel { const char *name; void (*native)(); const char *script; bool known; };
extern const kernel kernels[];
extern const int kernelCount;
// the host functions of the kernels
void emit(int v);
float root(float x);
