#include <stdlib.h>
#include <string.h>
#include <stdint.h>

size_t ptr_get_size(void *ptr);

void *realloc(void *p, size_t s)
{
    if (!p)
    {
        return malloc(s);
    }

    size_t old = ptr_get_size(p);
    if (old == 0)
    {
        return NULL;
    }
    if (s == 0)
    {
        free(p);
        return NULL;
    }
    if (s <= old)
    {
        return p;
    }

    void *res = malloc(s);
    if (!res)
    {
        return NULL;
    }
    size_t min = old < s ? old : s;
    memcpy(res, p, min);
    free(p);
    return res;
}
