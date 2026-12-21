#include <unistd.h>
#include <stdint.h>

int64_t syscall_getcwd(char *buffer, size_t size);

char *getcwd(char *buffer, size_t size)
{
    if (!buffer || size == 0 || syscall_getcwd(buffer, size) < 0) return NULL;
    return buffer;
}
