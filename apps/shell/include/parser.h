#pragma once
#include "lexer.h"

typedef enum { AST_PROGRAM, AST_STATEMENT, AST_PIPELINE, AST_COMMAND, AST_ARGUMENT, AST_REDIRECTION } ast_type_t;
typedef struct ast_node ast_node_t;
struct ast_node {
    ast_type_t type;
    token_type_t op;
    token_t *token;
    ast_node_t **children;
    size_t count;
};
typedef struct { size_t token_index; size_t line, column; const char *message; } parse_error_t;
ast_node_t *parser_parse(token_list_t *tokens, parse_error_t *error);
void parser_free(ast_node_t *node);
