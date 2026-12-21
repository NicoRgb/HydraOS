#pragma once

#include <stdlib.h>

typedef enum
{
    LOG_LEVEL_QUIET,
    LOG_LEVEL_NORMAL,
    LOG_LEVEL_VERBOSE,
    LOG_LEVEL_DEBUG
} log_level_t;

void log_set_level(log_level_t level);

void log_debug(const char *fmt, ...);
void log_info(const char *fmt, ...);
void log_warn(const char *fmt, ...);
void log_error(const char *fmt, ...);

#define LOG_DEBUG(...) log_debug(__VA_ARGS__)
#define LOG_INFO(...) log_info(__VA_ARGS__)
#define LOG_WARN(...) log_warn(__VA_ARGS__)
#define LOG_ERROR(...) log_error(__VA_ARGS__)

#define ASSERT(condition)                                                          \
    do                                                                             \
    {                                                                              \
        if (!(condition))                                                          \
        {                                                                          \
            log_error("assertion failure at %s:%d (%s)", __FILE__, __LINE__, #condition); \
            abort();                                                               \
        }                                                                          \
    } while (0)

#define ASSERT_MSG(condition, ...)                                         \
    do                                                                     \
    {                                                                      \
        if (!(condition))                                                  \
        {                                                                  \
            log_error("assertion failure at %s:%d", __FILE__, __LINE__);  \
            log_error(__VA_ARGS__);                                        \
            abort();                                                       \
        }                                                                  \
    } while (0)
