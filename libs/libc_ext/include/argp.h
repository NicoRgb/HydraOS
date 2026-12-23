#pragma once

#include "array.h"
#include <stdbool.h>

typedef enum
{
    ARGTYPE_STRING,
    ARGTYPE_INT64,
    ARGTYPE_FLAG
} argument_type_t;

typedef struct
{
    argument_type_t type;
    char _short;
    const char *_long;
    const char *description;

    union
    {
        void (*str_callback)(const char *);
        int64_t *_int;
        bool *_bool;
    } value;
} argument_t;

typedef struct
{
    array_t(argument_t) args;
} argument_record_t;

int create_argument_record(argument_record_t *record);
void free_argument_record(argument_record_t *record, array_t(const char *) *remaining);

#define add_argument(_short, _long, description, value, record) \
    _Generic((value), \
        void (*callback)(const char *): add_argument_str(_short, _long, description, value, record), \
        int64_t *: add_argument_int64(_short, _long, description, value, record), \
        bool *: add_argument_flag(_short, _long, description, value, record),)


void add_argument_str(char _short, const char *_long, const char *description, void (*callback)(const char *), argument_record_t *record);
void add_argument_int64(char _short, const char *_long, const char *description, int64_t *value, argument_record_t *record);
void add_argument_flag(char _short, const char *_long, const char *description, bool *value, argument_record_t *record);

int parse_arguments(int argc, const char **argv, argument_record_t *record, array_t(const char *) *remaining);
