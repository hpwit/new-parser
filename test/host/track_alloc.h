#pragma once
// Force-included (-include) into every compiler source of `make run-large`:
// the compiler's own malloc/calloc/realloc/free/strdup/strndup go to
// alloc_tracker.cpp, which counts them. The system headers come first,
// unrenamed: with -Dmalloc=trk_malloc on the command line instead,
// libstdc++'s <cstdlib> (`using ::malloc;`) no longer compiled on Linux.
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>
extern "C" {
#endif
void *trk_malloc(size_t n);
void *trk_calloc(size_t c, size_t n);
void *trk_realloc(void *q, size_t n);
void trk_free(void *p);
char *trk_strdup(const char *s);
char *trk_strndup(const char *s, size_t n);
#ifdef __cplusplus
}
#endif
#define malloc trk_malloc
#define calloc trk_calloc
#define realloc trk_realloc
#define free trk_free
#define strdup trk_strdup
#define strndup trk_strndup
