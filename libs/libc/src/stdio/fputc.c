#include <stdio.h>
#include <stdint.h>

int64_t syscall_write(uint64_t stream, const uint8_t *data, size_t size);

int fputc(char c, FILE *f)
{
    if (!f || syscall_write((uint64_t)f - 1, (const uint8_t *)&c, 1) != 1)
    {
        return -1;
    }

    return c;
}
