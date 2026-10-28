#include "parser.h"
#include "shell.h"

#include <stdlib.h>

typedef struct {
    const TokenList *tokens;
    size_t pos;
    ParseStatus status;
} Parser;

static const Token *peek(const Parser *p) {
    return &p->tokens->items[p->pos];
}

static const Token *advance(Parser *p) {
    const Token *tok = &p->tokens->items[p->pos];
    if (tok->type != TOK_EOF) {
        p->pos++;
    }
    return tok;
}

static void skip_newlines(Parser *p) {
    while (peek(p)->type == TOK_NEWLINE) {
        advance(p);
    }
}

static bool is_redir_token(TokenType type) {
    return type == TOK_REDIR_IN || type == TOK_REDIR_OUT || type == TOK_REDIR_APP;
}

static RedirType token_to_redir_type(TokenType type) {
    if (type == TOK_REDIR_OUT) return REDIR_OUT;
    if (type == TOK_REDIR_APP) return REDIR_APPEND;
    return REDIR_IN;
}

static AstNode *parse_simple(Parser *p) {
    Word *words = NULL;
    size_t word_count = 0;
    size_t word_cap = 0;
    Redir *redirs = NULL;
    size_t redir_count = 0;
    size_t redir_cap = 0;

    while (peek(p)->type == TOK_WORD || is_redir_token(peek(p)->type)) {
        if (is_redir_token(peek(p)->type)) {
            TokenType op = advance(p)->type;
            if (peek(p)->type != TOK_WORD) {
                p->status = PARSE_ERROR;
                return NULL;
            }
            Redir r = {token_to_redir_type(op), word_clone(&advance(p)->word)};
            if (redir_count >= redir_cap) {
                redir_cap = redir_cap == 0 ? 4 : redir_cap * 2;
                redirs = xrealloc(redirs, redir_cap * sizeof(Redir));
            }
            redirs[redir_count++] = r;
        } else {
            if (word_count >= word_cap) {
                word_cap = word_cap == 0 ? 4 : word_cap * 2;
                words = xrealloc(words, word_cap * sizeof(Word));
            }
            words[word_count++] = word_clone(&advance(p)->word);
        }
    }

    if (word_count == 0) {
        p->status = PARSE_ERROR;
        return NULL;
    }
    return ast_new_simple(words, word_count, redirs, redir_count);
}

ParseStatus parser_parse(const TokenList *tokens, AstNode **out_ast) {
    *out_ast = NULL;
    Parser p = {tokens, 0, PARSE_OK};
    skip_newlines(&p);
    if (peek(&p)->type == TOK_EOF) {
        return PARSE_EMPTY;
    }
    AstNode *root = parse_simple(&p);
    if (root == NULL) {
        return PARSE_ERROR;
    }
    *out_ast = root;
    return PARSE_OK;
}
