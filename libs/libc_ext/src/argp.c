#include "argp.h"
#include "hashtable.h"

#include <string.h>
#include <ctype.h>

int create_argument_record(argument_record_t *record)
{
    ASSERT(record);

    array_create(argument_t, record->args);
    return 0;
}

void free_argument_record(argument_record_t *record, array_t(const char *) *remaining)
{
    ASSERT(record);

    array_free(record->args);
    if (remaining)
        array_free(*remaining);
}

void add_argument_str(char _short, const char *_long, const char *description, void (*callback)(const char *), argument_record_t *record)
{
    ASSERT(record);
    ASSERT(record->args);
    ASSERT(callback);

    argument_t arg;
    arg.type = ARGTYPE_STRING;
    arg._short = _short;
    arg._long = _long;
    arg.description = description;
    arg.value.str_callback = callback;

    array_push(record->args, arg);
}

void add_argument_int64(char _short, const char *_long, const char *description, int64_t *value, argument_record_t *record)
{
    ASSERT(record);
    ASSERT(record->args);
    ASSERT(value);

    argument_t arg;
    arg.type = ARGTYPE_INT64;
    arg._short = _short;
    arg._long = _long;
    arg.description = description;
    arg.value._int = value;

    array_push(record->args, arg);
}

void add_argument_flag(char _short, const char *_long, const char *description, bool *value, argument_record_t *record)
{
    ASSERT(record);
    ASSERT(record->args);
    ASSERT(value);

    argument_t arg;
    arg.type = ARGTYPE_FLAG;
    arg._short = _short;
    arg._long = _long;
    arg.description = description;
    arg.value._bool = value;

    array_push(record->args, arg);
}

static void read_argument(argument_t *arg, const char *param)
{
    ASSERT(arg);
    ASSERT(param);

    switch (arg->type)
    {
    case ARGTYPE_STRING:
        arg->value.str_callback(param);
        break;
    case ARGTYPE_INT64:
    {
        int64_t value = atoi64(param); // TODO: verify param is integer
        *arg->value._int = value;
        break;
    }

    case ARGTYPE_FLAG:
    default:
        ASSERT(0);
    }
}

int parse_arguments(int argc, const char **argv, argument_record_t *record, array_t(const char *) *remaining)
{
    ASSERT(record);
    ASSERT(record->args);
    ASSERT(remaining);

    array_create(const char *, *remaining);

    hashtable_t long_ht;
    hashtable_create(&long_ht);
    
    hashtable_t short_ht;
    hashtable_create(&short_ht);

    for (size_t i = 0; i < array_size(record->args); i++)
    {
        if (record->args[i].type == ARGTYPE_FLAG)
            *record->args[i].value._bool = false;

        if (record->args[i]._short != 0x00)
        {
            ASSERT(isalpha(record->args[i]._short));
            ht_insert(&short_ht, (uint64_t)record->args[i]._short, &record->args[i]);
        }

        if (record->args[i]._long != NULL)
        {
            ht_insert(&long_ht, record->args[i]._long, &record->args[i]);
        }
    }

    argument_t *current_arg = NULL;
    bool errors_reported = false;

    for (int i = 0; i < argc; i++)
    {
        if (argv[i][0] == '-')
        {
            if (isdigit(strlen(argv[i]) > 1 && argv[i][1]))
            {
                goto param; // TODO: this is ugly control flow
            }

            if (current_arg != NULL)
            {
                ASSERT(i > 0);
                fprintf(stderr, "argument '%s' expected parameter\n", argv[i-1]);
                current_arg = NULL;
                errors_reported = true;
            }

            const char *key = &argv[i][1];
            if (strlen(key) <= 0)
            {
                fprintf(stderr, "expected argument after '-'\n");
                current_arg = NULL;
                errors_reported = true;
                continue;
            }
            
            if (strlen(key) == 1)
            {
                if (!isalpha(key[0]))
                {
                    fprintf(stderr, "short hand argument is not an alphabetical character\n");
                    current_arg = NULL;
                    errors_reported = true;
                    continue;
                }

                current_arg = ht_get(&short_ht, (uint64_t)key[0]);
                if (!current_arg)
                {
                    fprintf(stderr, "argument '%s' not recognized\n", argv[i]);
                    current_arg = NULL;
                    errors_reported = true;
                    continue;
                }
                
                if (current_arg->type == ARGTYPE_FLAG)
                {
                    *current_arg->value._bool = true;
                    current_arg = NULL;
                }

                continue;
            }

            if (key[0] != '-')
            {
                fprintf(stderr, "expected '--' prefix for long argument names\n");
                current_arg = NULL;
                errors_reported = true;
                continue;
            }

            key++;

            current_arg = ht_get(&long_ht, key);
            if (!current_arg)
            {
                fprintf(stderr, "argument '%s' not recognized\n", argv[i]);
                current_arg = NULL;
                errors_reported = true;
                continue;
            }

            if (current_arg->type == ARGTYPE_FLAG)
            {
                *current_arg->value._bool = true;
                current_arg = NULL;
            }

            continue;
        }

param:
        if (!current_arg)
        {
            array_push(*remaining, argv[i]);
            continue;
        }

        read_argument(current_arg, argv[i]);
        current_arg = NULL;
    }

    if (current_arg != NULL)
    {
        ASSERT(argc >= 1);
    
        fprintf(stderr, "argument '%s' expected parameter\n", argv[argc-1]);
        current_arg = NULL;
        errors_reported = true;
    }

    hashtable_free(&long_ht);
    hashtable_free(&short_ht);

    return errors_reported ? 1 : 0;
}
