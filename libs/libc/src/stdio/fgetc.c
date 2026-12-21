#include <stdio.h>
#include <stdint.h>

int64_t syscall_read(uint64_t stream, uint8_t *data, size_t size);

int fgetc(FILE *f)
{
    uint8_t res;
    if (!f || syscall_read((uint64_t)f - 1, &res, 1) != 1)
    {
        return -1;
    }

    return res;
}
