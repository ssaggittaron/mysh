#include "ast.h"
#include "shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuilder;

static void sb_init(StrBuilder *sb) {
    sb->cap = 64;
    sb->len = 0;
    sb->data = xmalloc(sb->cap);
    sb->data[0] = '\0';
}

static void sb_append(StrBuilder *sb, const char *str) {
    size_t add_len = strlen(str);
    while (sb->len + add_len + 1 > sb->cap) {
        sb->cap *= 2;
        sb->data = xrealloc(sb->data, sb->cap);
    }
    memcpy(sb->data + sb->len, str, add_len + 1);
    sb->len += add_len;
}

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
    case REDIR_IN:
        return "<";
    case REDIR_OUT:
        return ">";
    case REDIR_APPEND:
        return ">>";
    case REDIR_RDWR:
        return "<>";
    case REDIR_BOTH:
        return "&>";
    case REDIR_BOTH_APPEND:
        return "&>>";
    }
    return "?";
}

static void print_indent(int depth) {
    for (int i = 0; i < depth; i++) {
        printf("  ");
    }
}

static void dump_redirs(const Redir *redirs, size_t count, int depth) {
    for (size_t i = 0; i < count; i++) {
        print_indent(depth);
        char *target = word_to_string(&redirs[i].target);
        printf("REDIR %s \"%s\"\n", redir_type_symbol(redirs[i].type), target);
        free(target);
    }
}

static void ast_dump_rec(const AstNode *node, int depth) {
    if (node == NULL) {
        return;
    }

    print_indent(depth);
    switch (node->type) {
    case NODE_SIMPLE:
        printf("SIMPLE");
        for (size_t i = 0; i < node->data.simple.word_count; i++) {
            char *text = word_to_string(&node->data.simple.words[i]);
            printf(" \"%s\"", text);
            free(text);
        }
        printf("\n");
        dump_redirs(node->data.simple.redirs, node->data.simple.redir_count, depth + 1);
        break;
    case NODE_SUBSHELL:
        printf("SUBSHELL\n");
        ast_dump_rec(node->data.subshell.body, depth + 1);
        dump_redirs(node->data.subshell.redirs, node->data.subshell.redir_count, depth + 1);
        break;
    case NODE_PIPELINE:
        printf("PIPELINE\n");
        for (size_t i = 0; i < node->data.pipeline.count; i++) {
            ast_dump_rec(node->data.pipeline.commands[i], depth + 1);
            if (i + 1 < node->data.pipeline.count) {
                print_indent(depth + 1);
                printf("OP %s\n", node->data.pipeline.ops[i] == PIPE_BOTH ? "|&" : "|");
            }
        }
        break;
    case NODE_AND_OR:
        printf("AND_OR %s\n", node->data.and_or.op == AND_OR_AND ? "&&" : "||");
        ast_dump_rec(node->data.and_or.left, depth + 1);
        ast_dump_rec(node->data.and_or.right, depth + 1);
        break;
    case NODE_LIST:
        printf("LIST\n");
        for (size_t i = 0; i < node->data.list.count; i++) {
            print_indent(depth + 1);
            printf("ITEM%s\n", node->data.list.items[i].background ? " (background)" : "");
            ast_dump_rec(node->data.list.items[i].node, depth + 2);
        }
        break;
    }
}

void ast_dump(const AstNode *node) {
    ast_dump_rec(node, 0);
}

static void append_redirs(StrBuilder *sb, const Redir *redirs, size_t count) {
    for (size_t i = 0; i < count; i++) {
        char *target = word_to_string(&redirs[i].target);
        sb_append(sb, " ");
        sb_append(sb, redir_type_symbol(redirs[i].type));
        sb_append(sb, " ");
        sb_append(sb, target);
        free(target);
    }
}

static void ast_format_rec(const AstNode *node, StrBuilder *sb) {
    if (node == NULL) {
        return;
    }

    switch (node->type) {
    case NODE_SIMPLE:
        for (size_t i = 0; i < node->data.simple.word_count; i++) {
            if (i > 0) {
                sb_append(sb, " ");
            }
            char *text = word_to_string(&node->data.simple.words[i]);
            sb_append(sb, text);
            free(text);
        }
        append_redirs(sb, node->data.simple.redirs, node->data.simple.redir_count);
        break;
    case NODE_SUBSHELL:
        sb_append(sb, "( ");
        ast_format_rec(node->data.subshell.body, sb);
        sb_append(sb, " )");
        append_redirs(sb, node->data.subshell.redirs, node->data.subshell.redir_count);
        break;
    case NODE_PIPELINE:
        for (size_t i = 0; i < node->data.pipeline.count; i++) {
            if (i > 0) {
                sb_append(sb, node->data.pipeline.ops[i - 1] == PIPE_BOTH ? " |& " : " | ");
            }
            ast_format_rec(node->data.pipeline.commands[i], sb);
        }
        break;
    case NODE_AND_OR:
        ast_format_rec(node->data.and_or.left, sb);
        sb_append(sb, node->data.and_or.op == AND_OR_AND ? " && " : " || ");
        ast_format_rec(node->data.and_or.right, sb);
        break;
    case NODE_LIST:
        for (size_t i = 0; i < node->data.list.count; i++) {
            if (i > 0) {
                sb_append(sb, node->data.list.items[i - 1].background ? " & " : "; ");
            }
            ast_format_rec(node->data.list.items[i].node, sb);
        }
        if (node->data.list.count > 0 &&
            node->data.list.items[node->data.list.count - 1].background) {
            sb_append(sb, " &");
        }
        break;
    }
}

char *ast_to_string(const AstNode *node) {
    StrBuilder sb;
    sb_init(&sb);
    ast_format_rec(node, &sb);
    return sb.data;
}
