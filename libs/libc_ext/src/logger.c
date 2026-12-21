#include "logger.h"

#include <stdarg.h>
#include <stdio.h>

typedef enum
{
    MESSAGE_DEBUG,
    MESSAGE_INFO,
    MESSAGE_WARN,
    MESSAGE_ERROR
} message_level_t;

static log_level_t current_level = LOG_LEVEL_NORMAL;

void log_set_level(log_level_t level)
{
    if (level <= LOG_LEVEL_DEBUG)
        current_level = level;
}

static void write_message(message_level_t level, const char *label, const char *format, va_list args)
{
    if ((level == MESSAGE_DEBUG && current_level < LOG_LEVEL_DEBUG) ||
        (level == MESSAGE_INFO && current_level < LOG_LEVEL_VERBOSE) ||
        (level == MESSAGE_WARN && current_level < LOG_LEVEL_NORMAL))
        return;

    fprintf(stderr, "[%s] ", label);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
}

void log_debug(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    write_message(MESSAGE_DEBUG, "debug", format, args);
    va_end(args);
}

void log_info(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    write_message(MESSAGE_INFO, "info", format, args);
    va_end(args);
}

void log_warn(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    write_message(MESSAGE_WARN, "warning", format, args);
    va_end(args);
}

void log_error(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    write_message(MESSAGE_ERROR, "error", format, args);
    va_end(args);
}
