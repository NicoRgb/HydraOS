#include <stdio.h>
#include <stdint.h>

int64_t syscall_close(uint64_t stream);

int fclose(FILE *f)
{
    if (!f) return -1;
    return (int)syscall_close((uint64_t)f - 1);
}
