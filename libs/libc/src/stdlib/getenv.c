#include <stdlib.h>
#include <string.h>
#include <vec.h>
#include <stdbool.h>

extern cvector(char *) environment_args;

static size_t env_name_length(const char *entry)
{
    const char *equals = strchr(entry, '=');
    return equals ? (size_t)(equals - entry) : 0;
}

static int env_find(const char *name, size_t length)
{
    for (size_t i = 0; i < cvector_size(environment_args); i++)
    {
        char *entry = environment_args[i];
        if (env_name_length(entry) == length && strncmp(entry, name, length) == 0) return (int)i;
    }
    return -1;
}

char *getenv(const char *name)
{
    if (!name || !*name || strchr(name, '=')) return NULL;
    int index = env_find(name, strlen(name));
    if (index < 0) return NULL;
    char *equals = strchr(environment_args[index], '=');
    return equals + 1;
}

int setenv(const char *name, const char *value, int overwrite)
{
    if (!name || !*name || strchr(name, '=') || !value) return -1;
    size_t name_len = strlen(name), value_len = strlen(value);
    if (name_len > SIZE_MAX - value_len - 2) return -1;
    int index = env_find(name, name_len);
    if (index >= 0 && !overwrite) return 0;
    char *entry = malloc(name_len + value_len + 2);
    if (!entry) return -1;
    memcpy(entry, name, name_len);
    entry[name_len] = '=';
    memcpy(entry + name_len + 1, value, value_len + 1);
    if (index >= 0)
    {
        char *old = environment_args[index];
        environment_args[index] = entry;
        free(old);
        return 0;
    }
    cvector_push(environment_args, entry);
    return 0;
}

int unsetenv(const char *name)
{
    if (!name || !*name || strchr(name, '=')) return -1;
    int index = env_find(name, strlen(name));
    if (index < 0) return 0;
    free(environment_args[index]);
    size_t count = cvector_size(environment_args);
    for (size_t i = (size_t)index; i + 1 < count; i++) environment_args[i] = environment_args[i + 1];
    if (environment_args) _vec_get_metadata(environment_args)->size--;
    return 0;
}

int putenv(char *string)
{
    if (!string) return -1;
    char *equals = strchr(string, '=');
    if (!equals || equals == string) return -1;
    size_t name_len = (size_t)(equals - string);
    int index = env_find(string, name_len);
    if (index >= 0)
    {
        char *old = environment_args[index];
        environment_args[index] = string;
        free(old);
    }
    else cvector_push(environment_args, string);
    return 0;
}
