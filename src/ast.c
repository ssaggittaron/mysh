#include "ast.h"
#include "shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

AstNode *ast_new_simple(Word *words, size_t word_count, Redir *redirs, size_t redir_count) {
    AstNode *node = xcalloc(1, sizeof(AstNode));
    node->type = NODE_SIMPLE;
    node->data.simple.words = words;
    node->data.simple.word_count = word_count;
    node->data.simple.redirs = redirs;
    node->data.simple.redir_count = redir_count;
    return node;
}

AstNode *ast_new_subshell(AstNode *body, Redir *redirs, size_t redir_count) {
    AstNode *node = xcalloc(1, sizeof(AstNode));
    node->type = NODE_SUBSHELL;
    node->data.subshell.body = body;
    node->data.subshell.redirs = redirs;
    node->data.subshell.redir_count = redir_count;
    return node;
}

AstNode *ast_new_pipeline(AstNode **commands, PipeOp *ops, size_t count) {
    AstNode *node = xcalloc(1, sizeof(AstNode));
    node->type = NODE_PIPELINE;
    node->data.pipeline.commands = commands;
    node->data.pipeline.ops = ops;
    node->data.pipeline.count = count;
    return node;
}

AstNode *ast_new_and_or(AndOrOp op, AstNode *left, AstNode *right) {
    AstNode *node = xcalloc(1, sizeof(AstNode));
    node->type = NODE_AND_OR;
    node->data.and_or.op = op;
    node->data.and_or.left = left;
    node->data.and_or.right = right;
    return node;
}

AstNode *ast_new_list(ListItem *items, size_t count) {
    AstNode *node = xcalloc(1, sizeof(AstNode));
    node->type = NODE_LIST;
    node->data.list.items = items;
    node->data.list.count = count;
    return node;
}

static void free_redirs(Redir *redirs, size_t count) {
    for (size_t i = 0; i < count; i++) {
        word_free(&redirs[i].target);
    }
    free(redirs);
}

void ast_free(AstNode *node) {
    if (node == NULL) {
        return;
    }
    switch (node->type) {
    case NODE_SIMPLE:
        for (size_t i = 0; i < node->data.simple.word_count; i++) {
            word_free(&node->data.simple.words[i]);
        }
        free(node->data.simple.words);
        free_redirs(node->data.simple.redirs, node->data.simple.redir_count);
        break;
    case NODE_SUBSHELL:
        ast_free(node->data.subshell.body);
        free_redirs(node->data.subshell.redirs, node->data.subshell.redir_count);
        break;
    case NODE_PIPELINE:
        for (size_t i = 0; i < node->data.pipeline.count; i++) {
            ast_free(node->data.pipeline.commands[i]);
        }
        free(node->data.pipeline.commands);
        free(node->data.pipeline.ops);
        break;
    case NODE_AND_OR:
        ast_free(node->data.and_or.left);
        ast_free(node->data.and_or.right);
        break;
    case NODE_LIST:
        for (size_t i = 0; i < node->data.list.count; i++) {
            ast_free(node->data.list.items[i].node);
        }
        free(node->data.list.items);
        break;
    }
    free(node);
}

const char *redir_type_symbol(RedirType type) {
    switch (type) {
    case REDIR_IN: return "<";
    case REDIR_OUT: return ">";
    case REDIR_APPEND: return ">>";
    case REDIR_RDWR: return "<>";
    case REDIR_BOTH: return "&>";
    case REDIR_BOTH_APPEND: return "&>>";
    }
    return "?";
}

void ast_dump(const AstNode *node) {
    (void)node;
}

char *ast_to_string(const AstNode *node) {
    (void)node;
    return xstrdup("");
}
