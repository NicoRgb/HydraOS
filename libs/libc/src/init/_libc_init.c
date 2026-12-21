#include <stdint.h>
#include <stddef.h>

#include <vec.h>
#include <stdlib.h>
#include <string.h>

extern uint64_t _stdin;
extern uint64_t _stdout;
extern uint64_t _stderr;

extern cvector(char *) environment_args;

int allocator_init(size_t initial_size, size_t _alignment);

void syscall_exit(uint32_t result);

void initialize_standard_library(int argc, char **argv, int envc, char **envp)
{
    (void)argc;
    (void)argv;

    _stdin = 1;
    _stdout = 2;
    _stderr = 3;

    environment_args = CVECTOR;

    if (allocator_init(8, 16) < 0)
    {
        syscall_exit(1);
    }

    for (int i = 0; i < envc; i++)
    {
        if (!envp || !envp[i]) continue;
        size_t length = strlen(envp[i]) + 1;
        char *copy = malloc(length);
        if (!copy) syscall_exit(1);
        memcpy(copy, envp[i], length);
        cvector_push(environment_args, copy);
    }
}
