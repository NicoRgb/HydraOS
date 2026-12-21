#pragma once

#include <stddef.h>
#include <array.h>

typedef enum
{
    TOKEN_EOF,
    TOKEN_WORD,
    TOKEN_STRING,
    TOKEN_STRING_LITERAL,
    TOKEN_VARIABLE,
    TOKEN_BRACED_VARIABLE,
    TOKEN_PIPE,
    TOKEN_AND,
    TOKEN_OR,
    TOKEN_SEMICOLON,
    TOKEN_REDIRECT_IN,
    TOKEN_REDIRECT_OUT,
    TOKEN_REDIRECT_APPEND,
    TOKEN_LPAREN,
    TOKEN_RPAREN
} token_type_t;

typedef struct
{
    token_type_t type;
    const char *source;
    size_t length;
    size_t offset;
    size_t line;
    size_t column;
    size_t source_length;
} token_t;

typedef enum
{
    LEX_ERROR_NONE,
    LEX_ERROR_UNTERMINATED_SINGLE_QUOTE,
    LEX_ERROR_UNTERMINATED_DOUBLE_QUOTE,
    LEX_ERROR_DANGLING_ESCAPE,
    LEX_ERROR_INVALID_VARIABLE,
    LEX_ERROR_OUT_OF_MEMORY
} lexer_error_code_t;

typedef struct
{
    lexer_error_code_t code;
    size_t offset;
    size_t line;
    size_t column;
    const char *message;
} lexer_error_t;

typedef struct
{
    array_t(token_t) items;
} token_list_t;

int lexer_tokenize(const char *source, token_list_t *tokens, lexer_error_t *error);
void lexer_tokens_free(token_list_t *tokens);
char *lexer_token_text(const token_t *token);
