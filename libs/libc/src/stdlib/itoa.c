#include <stdint.h>
#include <stdlib.h>

char *itoa64(int64_t value, char *buffer, int base)
{
    if (!buffer || base < 2 || base > 36) return NULL;

    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char reversed[65];
    size_t length = 0;
    int negative = value < 0 && base == 10;
    uint64_t magnitude = value < 0 ? (uint64_t)(-(value + 1)) + 1U : (uint64_t)value;

    do
    {
        reversed[length++] = digits[magnitude % (uint32_t)base];
        magnitude /= (uint32_t)base;
    } while (magnitude);

    size_t output = 0;
    if (negative) buffer[output++] = '-';
    while (length) buffer[output++] = reversed[--length];
    buffer[output] = '\0';
    return buffer;
}

char *itoa(int value, char *buffer, int base)
{
    return itoa64((int64_t)value, buffer, base);
}
