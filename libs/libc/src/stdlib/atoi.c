#include <stdint.h>
#include <stdlib.h>

static int is_space(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

int64_t atoi64(const char *text)
{
    if (!text) return 0;

    while (is_space(*text)) text++;

    int negative = 0;
    if (*text == '+' || *text == '-')
    {
        negative = (*text == '-');
        text++;
    }

    uint64_t limit = negative ? (uint64_t)INT64_MAX + 1U : (uint64_t)INT64_MAX;
    uint64_t value = 0;
    int any = 0;
    while (*text >= '0' && *text <= '9')
    {
        uint32_t digit = (uint32_t)(*text++ - '0');
        any = 1;
        if (value > (limit - digit) / 10U)
            value = limit;
        else if (value != limit)
            value = value * 10U + digit;
    }

    if (!any) return 0;
    if (negative)
    {
        if (value == (uint64_t)INT64_MAX + 1U) return INT64_MIN;
        return -(int64_t)value;
    }
    return (int64_t)value;
}

int atoi(const char *text)
{
    int64_t value = atoi64(text);
    if (value > INT32_MAX) return INT32_MAX;
    if (value < INT32_MIN) return INT32_MIN;
    return (int)value;
}
