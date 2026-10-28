#ifndef PARSER_H
#define PARSER_H

#include "ast.h"
#include "lexer.h"

typedef enum {
    PARSE_OK,
    PARSE_EMPTY,
    PARSE_INCOMPLETE,
    PARSE_ERROR
} ParseStatus;

ParseStatus parser_parse(const TokenList *tokens, AstNode **out_ast);

#endif
