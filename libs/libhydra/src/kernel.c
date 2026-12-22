#include <hydra/kernel.h>

int64_t syscall(uint64_t num, uint64_t arg1, uint64_t arg2, uint64_t arg3, uint64_t arg4, uint64_t arg5, uint64_t arg6)
{
    register uint64_t r10 asm("r10") = arg4;
    register uint64_t r8 asm("r8") = arg5;
    register uint64_t r9 asm("r9") = arg6;
    int64_t result;
    asm volatile(
        "syscall"
        :   "=a"(result)
        :   "a"(num),
            "D"(arg1),
            "S"(arg2),
            "d"(arg3),
            "r"(r8),
            "r"(r9),
            "r"(r10)
        : "rcx", "r11", "memory"
    );

    return result;
}

int64_t syscall_read(uint64_t stream, uint8_t *data, size_t size)
{
    return syscall(_SYSCALL_READ, stream, (uint64_t)data, size, 0, 0, 0);
}

int64_t syscall_write(uint64_t stream, const uint8_t *data, size_t size)
{
    return syscall(_SYSCALL_WRITE, stream, (uint64_t)data, size, 0, 0, 0);
}

int64_t syscall_fork(void)
{
    return syscall(_SYSCALL_FORK, 0, 0, 0, 0, 0, 0);
}

void syscall_exit(uint32_t result)
{
    syscall(_SYSCALL_EXIT, result, 0, 0, 0, 0, 0);
}

int64_t syscall_ping(uint64_t pid)
{
    return syscall(_SYSCALL_PING, pid, 0, 0, 0, 0, 0);
}

int64_t syscall_exec(const uint8_t *path, process_create_info_t *create_info)
{
    return syscall(_SYSCALL_EXEC, (uint64_t)path, (uint64_t)create_info, 0, 0, 0, 0);
}
 
void *syscall_alloc(void)
{
    return (void *)syscall(_SYSCALL_ALLOC, 0, 0, 0, 0, 0, 0);
}

int64_t syscall_open(const uint8_t *path, uint8_t open_actions)
{
    return syscall(_SYSCALL_OPEN, (uint64_t)path, (uint64_t)open_actions, 0, 0, 0, 0);
}

int64_t syscall_close(uint64_t stream)
{
    return syscall(_SYSCALL_CLOSE, stream, 0, 0, 0, 0, 0);
}

int64_t syscall_pipe(void)
{
    return syscall(_SYSCALL_PIPE, 0, 0, 0, 0, 0, 0);
}

int64_t syscall_lseek(uint64_t stream, size_t offset, int action)
{
    return syscall(_SYSCALL_LSEEK, (uint64_t)stream, (uint64_t)offset, (uint64_t)action, 0, 0, 0);
}

int64_t syscall_chdir(const char *path)
{
    return syscall(_SYSCALL_CHDIR, (uint64_t)path, 0, 0, 0, 0, 0);
}

int64_t syscall_getcwd(char *buffer, size_t size)
{
    return syscall(_SYSCALL_GETCWD, (uint64_t)buffer, size, 0, 0, 0, 0);
}

int64_t syscall_tty_set_mode(uint64_t stream, uint32_t mode)
{
    return syscall(_SYSCALL_TTY_SET_MODE, stream, mode, 0, 0, 0, 0);
}

int64_t syscall_suspend(void)
{
    return syscall(_SYSCALL_SUSPEND, 0, 0, 0, 0, 0, 0);
}
