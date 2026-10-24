#ifndef AST_H
#define AST_H

#include "lexer.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    REDIR_IN,
    REDIR_OUT,
    REDIR_APPEND,
    REDIR_RDWR,
    REDIR_BOTH,
    REDIR_BOTH_APPEND
} RedirType;

typedef struct {
    RedirType type;
    Word target;
} Redir;

typedef enum {
    PIPE_STDOUT,
    PIPE_BOTH
} PipeOp;

typedef enum {
    AND_OR_AND,
    AND_OR_OR
} AndOrOp;

typedef enum {
    NODE_SIMPLE,
    NODE_SUBSHELL,
    NODE_PIPELINE,
    NODE_AND_OR,
    NODE_LIST
} NodeType;

typedef struct AstNode AstNode;

typedef struct {
    AstNode *node;
    bool background;
} ListItem;

struct AstNode {
    NodeType type;
    union {
        struct {
            Word *words;
            size_t word_count;
            Redir *redirs;
            size_t redir_count;
        } simple;
        struct {
            AstNode *body;
            Redir *redirs;
            size_t redir_count;
        } subshell;
        struct {
            AstNode **commands;
            PipeOp *ops;
            size_t count;
        } pipeline;
        struct {
            AndOrOp op;
            AstNode *left;
            AstNode *right;
        } and_or;
        struct {
            ListItem *items;
            size_t count;
        } list;
    } data;
};

AstNode *ast_new_simple(Word *words, size_t word_count, Redir *redirs, size_t redir_count);
AstNode *ast_new_subshell(AstNode *body, Redir *redirs, size_t redir_count);
AstNode *ast_new_pipeline(AstNode **commands, PipeOp *ops, size_t count);
AstNode *ast_new_and_or(AndOrOp op, AstNode *left, AstNode *right);
AstNode *ast_new_list(ListItem *items, size_t count);

void ast_free(AstNode *node);
void ast_dump(const AstNode *node);
char *ast_to_string(const AstNode *node);
const char *redir_type_symbol(RedirType type);

#endif
