#include "parser.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    token_list_t *tokens;
    size_t position;
    parse_error_t *error;
} parser_t;

static token_t *peek(parser_t *parser)
{
    return &parser->tokens->items[parser->position];
}

static bool is_word(token_t *token)
{
    return token->type == TOKEN_WORD || token->type == TOKEN_STRING ||
           token->type == TOKEN_VARIABLE || token->type == TOKEN_BRACED_VARIABLE;
}

static ast_node_t *create_node(ast_type_t type)
{
    ast_node_t *node = malloc(sizeof(*node));
    if (node)
    {
        memset(node, 0, sizeof(*node));
        node->type = type;
    }
    return node;
}

static bool append_child(ast_node_t *parent, ast_node_t *child)
{
    ast_node_t **children = realloc(parent->children, (parent->count + 1) * sizeof(*children));
    if (!children) return false;
    parent->children = children;
    parent->children[parent->count++] = child;
    return true;
}

void parser_free(ast_node_t *node)
{
    if (!node) return;
    for (size_t i = 0; i < node->count; i++) parser_free(node->children[i]);
    free(node->children);
    free(node);
}

static ast_node_t *report_error(parser_t *parser, const char *message)
{
    token_t *token = peek(parser);
    if (parser->error)
    {
        parser->error->token_index = parser->position;
        parser->error->line = token->line;
        parser->error->column = token->column;
        parser->error->message = message;
    }
    return NULL;
}

static bool is_command_terminator(token_type_t type)
{
    return type == TOKEN_EOF || type == TOKEN_PIPE || type == TOKEN_AND ||
           type == TOKEN_OR || type == TOKEN_SEMICOLON || type == TOKEN_RPAREN;
}

static ast_node_t *parse_command(parser_t *parser)
{
    ast_node_t *command = create_node(AST_COMMAND);
    if (!command) return report_error(parser, "out of memory");

    while (!is_command_terminator(peek(parser)->type))
    {
        token_t *token = peek(parser);
        bool is_redirection = token->type == TOKEN_REDIRECT_IN ||
                              token->type == TOKEN_REDIRECT_OUT ||
                              token->type == TOKEN_REDIRECT_APPEND;

        if (is_redirection)
        {
            ast_node_t *redirect = create_node(AST_REDIRECTION);
            if (!redirect) goto allocation_failure;
            redirect->op = token->type;
            parser->position++;

            if (!is_word(peek(parser)))
            {
                parser_free(redirect);
                parser_free(command);
                return report_error(parser, "expected a path after redirection");
            }

            redirect->token = peek(parser);
            parser->position++;
            if (!append_child(command, redirect))
            {
                parser_free(redirect);
                goto allocation_failure;
            }
            continue;
        }

        if (!is_word(token))
        {
            parser_free(command);
            return report_error(parser, "expected a command word or redirection");
        }

        ast_node_t *argument = create_node(AST_ARGUMENT);
        if (!argument) goto allocation_failure;
        argument->token = token;
        parser->position++;
        if (!append_child(command, argument))
        {
            parser_free(argument);
            goto allocation_failure;
        }
    }

    if (command->count == 0)
    {
        parser_free(command);
        return report_error(parser, "expected a command");
    }
    return command;

allocation_failure:
    parser_free(command);
    return report_error(parser, "out of memory");
}

static ast_node_t *parse_pipeline(parser_t *parser)
{
    ast_node_t *pipeline = create_node(AST_PIPELINE);
    if (!pipeline) return report_error(parser, "out of memory");

    ast_node_t *command = parse_command(parser);
    if (!command || !append_child(pipeline, command))
    {
        parser_free(command);
        parser_free(pipeline);
        return command ? report_error(parser, "out of memory") : NULL;
    }

    while (peek(parser)->type == TOKEN_PIPE)
    {
        parser->position++;
        command = parse_command(parser);
        if (!command || !append_child(pipeline, command))
        {
            parser_free(command);
            parser_free(pipeline);
            return command ? report_error(parser, "out of memory") : NULL;
        }
    }
    return pipeline;
}

static ast_node_t *parse_statement(parser_t *parser)
{
    ast_node_t *statement = create_node(AST_STATEMENT);
    if (!statement) return report_error(parser, "out of memory");

    ast_node_t *pipeline = parse_pipeline(parser);
    if (!pipeline || !append_child(statement, pipeline))
    {
        parser_free(pipeline);
        parser_free(statement);
        return pipeline ? report_error(parser, "out of memory") : NULL;
    }

    while (peek(parser)->type == TOKEN_AND || peek(parser)->type == TOKEN_OR ||
           peek(parser)->type == TOKEN_SEMICOLON)
    {
        statement->op = peek(parser)->type;
        parser->position++;
        pipeline = parse_pipeline(parser);
        if (!pipeline || !append_child(statement, pipeline))
        {
            parser_free(pipeline);
            parser_free(statement);
            return pipeline ? report_error(parser, "out of memory") : NULL;
        }
    }
    return statement;
}

ast_node_t *parser_parse(token_list_t *tokens, parse_error_t *error)
{
    if (error) *error = (parse_error_t){0};
    if (!tokens || !tokens->items || array_size(tokens->items) == 0) return NULL;

    parser_t parser = {tokens, 0, error};
    ast_node_t *program = create_node(AST_PROGRAM);
    if (!program) return report_error(&parser, "out of memory");

    while (peek(&parser)->type != TOKEN_EOF)
    {
        ast_node_t *statement = parse_statement(&parser);
        if (!statement || !append_child(program, statement))
        {
            parser_free(statement);
            parser_free(program);
            if (statement) report_error(&parser, "out of memory");
            return NULL;
        }
    }
    return program;
}
