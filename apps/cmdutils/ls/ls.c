#include "argp.h"
#include "ansi.h"

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

static char parsed_path[64];

static void set_path(const char *value)
{
    strncpy(parsed_path, value, sizeof(parsed_path) - 1);
    parsed_path[sizeof(parsed_path) - 1] = '\0';
}

int main(int argc, const char **argv)
{
    argument_record_t options;
    array_t(const char *) remaining = NULL;
    bool show_all = false;
    int64_t limit = 0;

    if (create_argument_record(&options) < 0)
    {
        fputs("ls argp test: could not create option record\n", stderr);
        return 1;
    }

    add_argument_flag('a', "all", "include hidden entries", &show_all, &options);
    add_argument_int64('n', "number", NULL, &limit, &options);
    add_argument_str('p', NULL, "path to list", set_path, &options);
    add_argument_str(0x00, "test123", "test stuff", set_path, &options);

    int parse_status = parse_arguments(argc, argv, &options, &remaining);

    fputs(ANSI_BOLD ANSI_CYAN "ls - argument parser" ANSI_RESET "\n", stdout);
    fputs(ANSI_GRAY "---------------------" ANSI_RESET "\n", stdout);
    fprintf(stdout, "  " ANSI_BOLD "include hidden:" ANSI_RESET " %s\n", show_all ? "yes" : "no");
    fprintf(stdout, "  " ANSI_BOLD "number:" ANSI_RESET "         %lli\n", (long long)limit);
    fprintf(stdout, "  " ANSI_BOLD "path:" ANSI_RESET "           %s\n", parsed_path[0] ? parsed_path : "(not set)");

    fprintf(stdout, "\n" ANSI_BOLD "Positional arguments" ANSI_RESET " (%zu)\n", array_size(remaining));
    if (array_size(remaining) == 0)
    {
        fputs("  " ANSI_GRAY "(none)" ANSI_RESET "\n", stdout);
    }
    else
    {
        for (size_t i = 0; i < array_size(remaining); i++)
            fprintf(stdout, "  " ANSI_GREEN "%zu." ANSI_RESET " %s\n", i + 1, remaining[i]);
    }

    if (parse_status != 0)
        fputs("\n" ANSI_RED ANSI_BOLD "Argument parsing failed." ANSI_RESET "\n", stderr);
    else
        fputs("\n" ANSI_GREEN ANSI_BOLD "Arguments parsed successfully." ANSI_RESET "\n", stdout);

    free_argument_record(&options, &remaining);
    return parse_status;
}
