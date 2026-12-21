#ifndef _UNISTD_H
#define _UNISTD_H 1

#include <stddef.h>

int chdir(const char *path);
char *getcwd(char *buffer, size_t size);

#endif
