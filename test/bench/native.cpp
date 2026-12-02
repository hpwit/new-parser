// A kernel compiled as C++ (see run.py): the script's own source, in a
// namespace. NAME is the namespace, KERNEL the path of the .sc.
#include <stdint.h>
typedef int16_t s_int;
#define external
#define main kernelMain
namespace NAME
{
#include KERNEL
}
#undef main
