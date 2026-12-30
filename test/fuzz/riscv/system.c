// what newlib asks of a machine, on QEMU's "virt": its serial port, its end
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
int _write(int fd, const char *text, int length)
{
    for (int i = 0; i < length; i++)
        *(volatile uint8_t *)0x10000000 = (uint8_t)text[i];
    return length;
}
void _exit(int code)
{
    *(volatile uint32_t *)0x100000 = code == 0 ? 0x5555 : (uint32_t)code << 16 | 0x3333;
    for (;;)
    {
    }
}
extern char _end[];
void *_sbrk(int more)
{
    static char *at = _end;
    char *was = at;
    at += more;
    return was;
}
int _close(int fd) { return -1; }
int _fstat(int fd, struct stat *s) { s->st_mode = S_IFCHR; return 0; }
int _isatty(int fd) { return 1; }
int _lseek(int fd, int to, int how) { return 0; }
int _read(int fd, char *to, int n) { return 0; }
int _kill(int pid, int signal) { return -1; }
int _getpid(void) { return 1; }
void trapped(uint32_t cause, uint32_t pc, uint32_t value)
{
    printf("TRAP cause %u at %08x, value %08x\n", (unsigned)cause, (unsigned)pc, (unsigned)value);
    fflush(stdout);
    _exit(1);
}
// (the C library's state: Espressif's asks for the running task's)
#include <reent.h>
struct _reent *__getreent(void)
{
    static struct _reent own = _REENT_INIT(own);
    return &own;
}
