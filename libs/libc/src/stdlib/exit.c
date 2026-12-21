#include <stdlib.h>
#include <stdint.h>

void syscall_exit(uint32_t status);

void _Exit(int status)
{
    syscall_exit((uint32_t)status);
    for (;;) { }
}

void exit(int status)
{
    /* No atexit registry or stdio flush layer exists yet. */
    _Exit(status);
}
