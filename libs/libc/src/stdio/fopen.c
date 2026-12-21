#include <stdio.h>
#include <stdint.h>

int64_t syscall_open(const uint8_t *path, uint8_t open_actions);

#define OPEN_ACTION_READ 0
#define OPEN_ACTION_WRITE 1
#define OPEN_ACTION_CLEAR 2
#define OPEN_ACTION_CREATE 3

FILE *fopen(const char *s, const char *a)
{
    if (s == NULL || a == NULL || *a == '\0')
    {
        return NULL;
    }

    uint8_t open_actions = OPEN_ACTION_READ;
    switch (*a)
    {
    case 'r':
        open_actions = OPEN_ACTION_READ;
        break;
    case 'w':
        open_actions = OPEN_ACTION_WRITE;
        break;
    case 'e':
        open_actions = OPEN_ACTION_CLEAR;
        break;
    case 'c':
        open_actions = OPEN_ACTION_CREATE;
        break;
    default:
        return NULL;
    }

    int64_t fd = syscall_open((const uint8_t *)s, open_actions);
    if (fd < 0) return NULL;
    /* FILE * is an opaque encoded descriptor; zero must remain NULL. */
    return (FILE *)(uintptr_t)(fd + 1);
}
