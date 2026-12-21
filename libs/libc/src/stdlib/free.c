#include <stdlib.h>

size_t free_memory(void *ptr);

void free(void *p)
{
    free_memory(p);
}
