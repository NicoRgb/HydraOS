#include <stdio.h>
#include <stdint.h>

int64_t syscall_write(uint64_t stream, const uint8_t *data, size_t size);
size_t strlen(const char *cs);

int fputs(const char *st, FILE *f)
{
    if (!f || !st) return -1;
    int64_t result = syscall_write((uint64_t)f - 1, (const uint8_t *)st, strlen(st));
    return result < 0 ? -1 : (int)result;
}
