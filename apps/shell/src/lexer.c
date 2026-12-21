#include "lexer.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static int set_error(lexer_error_t *error, lexer_error_code_t code,
                     size_t offset, size_t line, size_t column, const char *message)
{
    if (error)
    {
        error->code = code;
        error->offset = offset;
        error->line = line;
        error->column = column;
        error->message = message;
    }
    return -1;
}

static bool append_token(token_list_t *tokens, token_type_t type, const char *text,
                         size_t length, size_t source_length, size_t offset, size_t line, size_t column)
{
    token_t token = {type, text, length, offset, line, column, source_length};
    array_push(tokens->items, token);
    return true;
}

static bool is_identifier_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_identifier_char(char c)
{
    return is_identifier_start(c) || (c >= '0' && c <= '9');
}

static bool is_operator_start(char c)
{
    return c == '|' || c == '&' || c == ';' || c == '<' || c == '>' || c == '(' || c == ')';
}

static bool append_operator(token_list_t *tokens, const char *source,
                            size_t *offset, size_t *column, size_t line)
{
    size_t length = 1;
    token_type_t type;
    char c = source[*offset];

    if (c == '|' && source[*offset + 1] == '|') { type = TOKEN_OR; length = 2; }
    else if (c == '&' && source[*offset + 1] == '&') { type = TOKEN_AND; length = 2; }
    else if (c == '>' && source[*offset + 1] == '>') { type = TOKEN_REDIRECT_APPEND; length = 2; }
    else if (c == '|') type = TOKEN_PIPE;
    else if (c == ';') type = TOKEN_SEMICOLON;
    else if (c == '<') type = TOKEN_REDIRECT_IN;
    else if (c == '>') type = TOKEN_REDIRECT_OUT;
    else if (c == '(') type = TOKEN_LPAREN;
    else type = TOKEN_RPAREN;

    if (!append_token(tokens, type, source + *offset, length, length, *offset, line, *column)) return false;
    *offset += length;
    *column += length;
    return true;
}

static int lex_word(const char *source, token_list_t *tokens, lexer_error_t *error,
                    size_t *offset, size_t *line, size_t *column)
{
    size_t start = *offset, start_line = *line, start_column = *column;
    size_t capacity = strlen(source + start) + 1;
    char *text = malloc(capacity);
    if (!text) return set_error(error, LEX_ERROR_OUT_OF_MEMORY, start, *line, *column, "out of memory");

    size_t length = 0;
    char quote = '\0';
    bool contained_quote = false;
    while (source[*offset])
    {
        char c = source[*offset];
        if (!quote && (c == ' ' || c == '\t' || c == '\r' || c == '\n' || is_operator_start(c) || c == '#')) break;
        if (!quote && (c == '\'' || c == '"'))
        {
            quote = c;
            contained_quote = true;
            (*offset)++; (*column)++;
            continue;
        }
        if (quote && c == quote)
        {
            quote = '\0';
            (*offset)++; (*column)++;
            continue;
        }
        if (c == '\\' && quote != '\'')
        {
            if (!source[*offset + 1])
            {
                free(text);
                return set_error(error, LEX_ERROR_DANGLING_ESCAPE, *offset, *line, *column, "backslash has no character to escape");
            }
            (*offset)++; (*column)++;
            c = source[*offset];
        }
        if (c == '$')
        {
            size_t variable_offset = *offset;
            (*offset)++; (*column)++;
            bool braced = source[*offset] == '{';
            if (braced) { (*offset)++; (*column)++; }
            if (!is_identifier_start(source[*offset]))
            {
                free(text);
                return set_error(error, LEX_ERROR_INVALID_VARIABLE, variable_offset, *line, *column, "expected a variable name after '$'");
            }
            while (is_identifier_char(source[*offset])) { (*offset)++; (*column)++; }
            if (braced)
            {
                if (source[*offset] != '}') { free(text); return set_error(error, LEX_ERROR_INVALID_VARIABLE, variable_offset, *line, *column, "expected '}' after variable name"); }
                (*offset)++; (*column)++;
            }
            /* Keep variable syntax intact for expansion in a later shell stage. */
            size_t variable_length = *offset - variable_offset;
            memcpy(text + length, source + variable_offset, variable_length);
            length += variable_length;
            continue;
        }
        text[length++] = c;
        (*offset)++; (*column)++;
    }

    if (quote)
    {
        free(text);
        return set_error(error, quote == '\'' ? LEX_ERROR_UNTERMINATED_SINGLE_QUOTE : LEX_ERROR_UNTERMINATED_DOUBLE_QUOTE,
                         start, start_line, start_column, quote == '\'' ? "missing closing single quote" : "missing closing double quote");
    }
    bool ok = append_token(tokens, contained_quote ? TOKEN_STRING : TOKEN_WORD,
                           source + start, length, *offset - start, start, start_line, start_column);
    free(text);
    if (!ok) return set_error(error, LEX_ERROR_OUT_OF_MEMORY, start, start_line, start_column, "out of memory");
    return 0;
}

int lexer_tokenize(const char *source, token_list_t *tokens, lexer_error_t *error)
{
    if (error) *error = (lexer_error_t){0};
    if (!source || !tokens) return set_error(error, LEX_ERROR_NONE, 0, 1, 1, "invalid lexer input");
    *tokens = (token_list_t){0};
    array_create(token_t, tokens->items);

    size_t offset = 0, line = 1, column = 1;
    while (source[offset])
    {
        char c = source[offset];
        if (c == ' ' || c == '\t' || c == '\r') { offset++; column++; continue; }
        if (c == '\n') { offset++; line++; column = 1; continue; }
        if (c == '#') { while (source[offset] && source[offset] != '\n') { offset++; column++; } continue; }
        if (is_operator_start(c))
        {
            if (!append_operator(tokens, source, &offset, &column, line)) goto out_of_memory;
            continue;
        }
        if (lex_word(source, tokens, error, &offset, &line, &column) < 0)
        {
            lexer_tokens_free(tokens);
            return -1;
        }
    }

    if (!append_token(tokens, TOKEN_EOF, source + offset, 0, 0, offset, line, column)) goto out_of_memory;
    return 0;

out_of_memory:
    lexer_tokens_free(tokens);
    return set_error(error, LEX_ERROR_OUT_OF_MEMORY, offset, line, column, "out of memory while creating tokens");
}

void lexer_tokens_free(token_list_t *tokens)
{
    if (!tokens) return;
    if (tokens->items) array_free(tokens->items);
}

char *lexer_token_text(const token_t *token)
{
    if (!token || !token->source) return NULL;
    char *text = malloc(token->source_length + 1);
    if (!text) return NULL;
    size_t output = 0;
    char quote = '\0';
    for (size_t i = 0; i < token->source_length; i++)
    {
        char c = token->source[i];
        if (!quote && (c == '\'' || c == '"')) { quote = c; continue; }
        if (quote && c == quote) { quote = '\0'; continue; }
        if (c == '\\' && quote != '\'' && i + 1 < token->source_length) c = token->source[++i];
        text[output++] = c;
    }
    text[output] = '\0';
    return text;
}
