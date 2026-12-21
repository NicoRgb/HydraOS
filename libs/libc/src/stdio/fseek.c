#include <stdio.h>
#include <stdint.h>

int64_t syscall_lseek(uint64_t stream, size_t offset, int action);

int fseek(FILE *f, size_t n, int a)
{
    if (!f) return -1;
    return syscall_lseek((uint64_t)f - 1, n, a) < 0 ? -1 : 0;
}
