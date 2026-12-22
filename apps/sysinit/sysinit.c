#include <hydra/kernel.h>
#include <stdio.h>

int64_t start_shell(void)
{
    int64_t pid = syscall_fork();
    if (pid < 0)
    {
        fputs("SYSINIT -- ERROR UNRECOVERABLE -- FAILED TO FORK PROCESS\n", stdout);
        syscall_exit(1);
    }

    if (pid == 0)
    {
        const char *envp = "PATH=/bin";

        process_create_info_t create_info = {
            .args = NULL,
            .num_args = 0,
            .envars = &envp,
            .num_envars = 1,
            .stdin_idx = (uint64_t)stdin - 1,
            .stdout_idx = (uint64_t)stdout - 1,
            .stderr_idx = (uint64_t)stderr - 1,
        };
        syscall_exec("/bin/shell", &create_info);

        fputs("SYSINIT -- ERROR UNRECOVERABLE -- FAILED TO EXECUTE PROCESS\n", stdout);
        syscall_exit(1);
    }

    return pid;
}

int main(void)
{
    _stdin = (uint64_t)fopen("/dev/tty0", "r");
    _stdout = (uint64_t)fopen("/dev/tty0", "r");
    _stderr = (uint64_t)fopen("/dev/tty0", "r");
    if (!_stdin || !_stdout || !_stderr)
    {
        /* Fall back to the original device streams if the TTY is unavailable. */
        _stdin = (uint64_t)fopen("/dev/input0", "r");
        _stdout = (uint64_t)fopen("/dev/char1", "r");
        _stderr = (uint64_t)fopen("/dev/char1", "r");
    }

    while (1)
    {
        int64_t pid = start_shell();
        while (syscall_ping(pid) == pid) syscall_suspend();

        fputs("SYSINIT -- INFO -- STARTING NEW SHELL\n", stdout);
    }

    return 1;
}
