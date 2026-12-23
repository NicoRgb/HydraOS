#ifndef _STDLIB_H
#define _STDLIB_H 1

#include <stddef.h>
#include <stdint.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

void *malloc(size_t s);
void free(void *p);
void *realloc(void *p, size_t s);

char *getenv(const char *name);
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
int putenv(char *string);
void exit(int status);
void _Exit(int status);
void abort(void);

int atoi(const char *text);
int64_t atoi64(const char *text);
char *itoa(int value, char *buffer, int base);
char *itoa64(int64_t value, char *buffer, int base);

#endif
