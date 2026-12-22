#include <hydra/kernel.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <unistd.h>
#include "lexer.h"
#include "parser.h"
#include <ansi.h>

#define LINE_ALLOCATION_SIZE 256
#define TOKEN_DELIM " \t\r\n\a"

int shell_help(char **args)
{
    fputs(ANSI_BOLD ANSI_CYAN "Hydra Shell" ANSI_RESET "  " ANSI_GRAY "builtins: cd, pwd, help, exit" ANSI_RESET "\n", stdout);
    return 0;
}

int shell_exit(char **args)
{
    syscall_exit(0);
}

char line[50];
char *shell_getline(char *line)
{
    line[0] = 0;

    uint8_t size = 0;
    while (size < 49)
    {
        int input = fgetc(stdin);
        if (input < 0 || input == 0)
        {
            syscall_suspend();
            continue;
        }
        char ascii = (char)input;

        if (ascii == '\b' || ascii == 0x7F)
        {
            if (size > 0)
            {
                size--;
                line[size] = '\0';
            }
            continue;
        }

        if (ascii == '\r' || ascii == '\n')
        {
            break;
        }

        line[size++] = ascii;
    }

    line[size] = 0;

    return line;
}

static bool is_full_path(const char *str)
{
    return str[0] == '/';
}

static bool file_exists(const char *path)
{
    FILE *file = fopen(path, "r");
    if (file)
    {
        fclose(file);
        return true;
    }
    return false;
}

static char *strdup(const char *str)
{
    char *dup = malloc(strlen(str) + 1);
    strcpy(dup, str);
    return dup;
}

int shell_launch(char **args)
{
    if (!args || !args[0] || !args[0][0]) return 0;
    char *path = NULL;
    if (is_full_path(args[0]) && file_exists(args[0]))
    {
        path = strdup(args[0]);
    }
    else
    {
        const char *path_env = getenv("PATH");
        if (!path_env)
        {
            fprintf(stderr, ANSI_RED "shell: PATH variable is not set" ANSI_RESET "\n");
            return 1;
        }

        char *path_copy = strdup(path_env);
        if (!path_copy)
        {
            fputs(ANSI_RED "shell: allocation failure" ANSI_RESET "\n", stderr);
            return 1;
        }

        char *dir = path_copy;
        while (*dir)
        {
            char *end = strchr(dir, ':');
            size_t dir_length = end ? (size_t)(end - dir) : strlen(dir);
            if (dir_length == 0)
            {
                dir = end ? end + 1 : dir + dir_length;
                continue;
            }

            size_t command_length = strlen(args[0]);
            char *p = malloc(dir_length + command_length + 2);
            if (!p) break;
            memcpy(p, dir, dir_length);
            p[dir_length] = '\0';
            if (!is_full_path(p)) { free(p); dir = end ? end + 1 : dir + dir_length; continue; }
            if (dir_length > 1 && p[dir_length - 1] == '/') p[dir_length - 1] = '\0';
            strcat(p, "/");
            strcat(p, args[0]);
            
            if (file_exists(p))
            {
                path = p;
                break;
            }

            free(p);

            if (!end) break;
            dir = end + 1;
        }

        free(path_copy);
    }

    if (!path)
    {
        const char *path_env = getenv("PATH");
        fprintf(stderr, ANSI_RED "shell: command '%s' not found" ANSI_RESET " (PATH=%s)\n", args[0], path_env ? path_env : "<unset>");
        return 1;
    }

    int fd = syscall_pipe();
    if (fd < 0)
    {
        fputs(ANSI_RED "shell: failed to create output pipe" ANSI_RESET "\n", stderr);
    }

    int64_t pid = syscall_fork();
    if (pid < 0)
    {
        fputs(ANSI_RED "shell: failed to fork process" ANSI_RESET "\n", stderr);
        free(path);
        syscall_exit(1);
    }
    
    if (pid == 0)
    {
        uint16_t num_args;
        for (num_args = 0; args[num_args] != NULL; num_args++);

        process_create_info_t create_info = {
            .args = (const char **)args,
            .num_args = num_args,
            .envars = NULL,
            .num_envars = 0,
            .stdin_idx = (uint64_t)stdin - 1,
            .stdout_idx = (uint64_t)fd,
            .stderr_idx = (uint64_t)stderr - 1,
        };
        int64_t exec_status = syscall_exec(path, &create_info);

        printf("failed to execute process (error %i)\n", (int)exec_status);
        free(path);
        syscall_exit(1);
    }

    free(path);

    uint8_t output[128];
    for (;;)
    {
        int64_t count = syscall_read((uint64_t)fd, output, sizeof(output));
        if (count < 0)
        {
            fprintf(stderr, "shell: failed reading child output (%i)\n", (int)count);
            break;
        }
        if (count > 0)
        {
            (void)fwrite((const char *)output, 1, (size_t)count, stdout);
            continue;
        }

        if (syscall_ping((uint64_t)pid) == pid) continue;
        break;
    }

    syscall_close((uint64_t)fd);

    return pid;
}

static char *expand_variables(const char *text)
{
    char *result = malloc(256);
    if (!result) return NULL;
    size_t used = 0;
    while (*text && used < 254)
    {
        if (*text != '$') { result[used++] = *text++; continue; }
        text++;
        bool braced = *text == '{';
        if (braced) text++;
        char name[64]; size_t n = 0;
        while ((*text == '_' || (*text >= '0' && *text <= '9') || (*text >= 'a' && *text <= 'z') || (*text >= 'A' && *text <= 'Z')) && n + 1 < sizeof(name)) name[n++] = *text++;
        name[n] = 0;
        if (braced && *text == '}') text++;
        const char *value = getenv(name);
        if (value) while (*value && used < 254) result[used++] = *value++;
    }
    result[used] = 0;
    return result;
}

static int shell_execute(char **args)
{
    if (args[0] == NULL || args[0][0] == '\0')
    {
        return 0;
    }

    if (strcmp(args[0], "exit") == 0)
    {
        return shell_exit(args);
    }
    else if (strcmp(args[0], "help") == 0)
    {
        return shell_help(args);
    }
    else if (strcmp(args[0], "cd") == 0)
    {
        if (!args[1] || chdir(args[1]) < 0)
        {
            fputs(ANSI_RED "cd: unable to change directory" ANSI_RESET "\n", stderr);
            return 1;
        }
        return 0;
    }
    else if (strcmp(args[0], "pwd") == 0)
    {
        char cwd[128];
        if (!getcwd(cwd, sizeof(cwd)))
        {
            fputs(ANSI_RED "pwd: unable to get current directory" ANSI_RESET "\n", stderr);
            return 1;
        }
        printf("%s\n", cwd);
        return 0;
    }

    return shell_launch(args);
}

static int interpret_program(const char *source)
{
    token_list_t tokens;
    lexer_error_t lex_error;
    if (lexer_tokenize(source, &tokens, &lex_error) < 0)
    {
        fprintf(stderr, ANSI_RED "lexer error" ANSI_RESET " at " ANSI_YELLOW "%i:%i" ANSI_RESET ": %s\n", (int)lex_error.line, (int)lex_error.column, lex_error.message);
        return 2;
    }
    parse_error_t parse_error;
    ast_node_t *program = parser_parse(&tokens, &parse_error);
    if (!program)
    {
        fprintf(stderr, ANSI_RED "syntax error" ANSI_RESET " at " ANSI_YELLOW "%i:%i" ANSI_RESET ": %s\n", (int)parse_error.line, (int)parse_error.column, parse_error.message);
        lexer_tokens_free(&tokens);
        return 2;
    }

    int status = 0;
    for (size_t s = 0; s < program->count; s++)
    {
        ast_node_t *statement = program->children[s];
        if (!statement->count) continue;
        ast_node_t *pipeline = statement->children[0];
        if (!pipeline->count) continue;
        ast_node_t *command = pipeline->children[0];
        size_t argc = 0;
        for (size_t i = 0; i < command->count; i++) if (command->children[i]->type == AST_ARGUMENT) argc++;
        char **args = malloc((argc + 1) * sizeof(char *));
        if (!args) { status = 1; break; }
        memset(args, 0, (argc + 1) * sizeof(char *));
        size_t arg = 0;
        for (size_t i = 0; i < command->count; i++)
        {
            ast_node_t *child = command->children[i];
            if (child->type != AST_ARGUMENT) continue;
            char *raw = lexer_token_text(child->token);
            args[arg++] = raw ? expand_variables(raw) : NULL;
            free(raw);
            if (!args[arg - 1]) { status = 1; break; }
        }
        if (!status) status = shell_execute(args);
        for (size_t i = 0; i < arg; i++) free(args[i]);
        free(args);
        if (status && statement->op == TOKEN_AND) break;
    }
    parser_free(program);
    lexer_tokens_free(&tokens);
    return status;
}

void shell_loop(void)
{
    shell_getline(line);
    if (!line)
    {
        return;
    }

    (void)interpret_program(line);
}

int main(void)
{
    while (1)
    {
        char cwd[128];
        if (getcwd(cwd, sizeof(cwd)))
            printf(ANSI_BOLD ANSI_GREEN "hydra" ANSI_RESET ":" ANSI_CYAN "%s" ANSI_RESET "$ ", cwd);
        else
            printf(ANSI_BOLD ANSI_GREEN "hydra" ANSI_RESET ":?" ANSI_YELLOW "$ " ANSI_RESET);
        shell_loop();
    }
    return 0;
}
