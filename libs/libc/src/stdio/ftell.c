#include <stdio.h>
#include <stdint.h>

int64_t syscall_lseek(uint64_t stream, size_t offset, int action);

int64_t ftell(FILE *f)
{
    return f ? syscall_lseek((uint64_t)f - 1, 0, SEEK_CUR) : -1;
}
