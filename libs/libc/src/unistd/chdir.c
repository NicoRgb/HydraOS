#include <unistd.h>
#include <stdint.h>

int64_t syscall_chdir(const char *path);

int chdir(const char *path)
{
    if (!path) return -1;
    return syscall_chdir(path) < 0 ? -1 : 0;
}
