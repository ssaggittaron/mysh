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
    return type == TOK_REDIR_IN || type == TOK_REDIR_OUT || type == TOK_REDIR_APP ||
           type == TOK_REDIR_RDWR || type == TOK_REDIR_BOTH || type == TOK_REDIR_BAPP;
}

static RedirType token_to_redir_type(TokenType type) {
    switch (type) {
    case TOK_REDIR_IN:
        return REDIR_IN;
    case TOK_REDIR_OUT:
        return REDIR_OUT;
    case TOK_REDIR_APP:
        return REDIR_APPEND;
    case TOK_REDIR_RDWR:
        return REDIR_RDWR;
    case TOK_REDIR_BOTH:
        return REDIR_BOTH;
    case TOK_REDIR_BAPP:
        return REDIR_BOTH_APPEND;
    default:
        return REDIR_IN;
    }
}

static AstNode *parse_list(Parser *p);

static bool parse_redirection(Parser *p, Redir *out_redir) {
    TokenType op = advance(p)->type;
    if (peek(p)->type != TOK_WORD) {
        p->status = PARSE_ERROR;
        return false;
    }
    const Token *target_tok = advance(p);
    out_redir->type = token_to_redir_type(op);
    out_redir->target = word_clone(&target_tok->word);
    return true;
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
            Redir r;
            if (!parse_redirection(p, &r)) {
                for (size_t i = 0; i < word_count; i++) {
                    word_free(&words[i]);
                }
                free(words);
                for (size_t i = 0; i < redir_count; i++) {
                    word_free(&redirs[i].target);
                }
                free(redirs);
                return NULL;
            }
            if (redir_count >= redir_cap) {
                redir_cap = redir_cap == 0 ? 4 : redir_cap * 2;
                redirs = xrealloc(redirs, redir_cap * sizeof(Redir));
            }
            redirs[redir_count++] = r;
        } else {
            const Token *tok = advance(p);
            if (word_count >= word_cap) {
                word_cap = word_cap == 0 ? 4 : word_cap * 2;
                words = xrealloc(words, word_cap * sizeof(Word));
            }
            words[word_count++] = word_clone(&tok->word);
        }
    }

    if (word_count == 0) {
        for (size_t i = 0; i < redir_count; i++) {
            word_free(&redirs[i].target);
        }
        free(redirs);
        free(words);
        p->status = PARSE_ERROR;
        return NULL;
    }

    return ast_new_simple(words, word_count, redirs, redir_count);
}

static AstNode *parse_subshell(Parser *p) {
    advance(p);
    skip_newlines(p);

    if (peek(p)->type == TOK_EOF) {
        p->status = PARSE_INCOMPLETE;
        return NULL;
    }
    if (peek(p)->type == TOK_RPAREN) {
        p->status = PARSE_ERROR;
        return NULL;
    }

    AstNode *body = parse_list(p);
    if (body == NULL) {
        return NULL;
    }

    skip_newlines(p);
    if (peek(p)->type == TOK_EOF) {
        ast_free(body);
        p->status = PARSE_INCOMPLETE;
        return NULL;
    }
    if (peek(p)->type != TOK_RPAREN) {
        ast_free(body);
        p->status = PARSE_ERROR;
        return NULL;
    }
    advance(p);

    Redir *redirs = NULL;
    size_t redir_count = 0;
    size_t redir_cap = 0;

    while (is_redir_token(peek(p)->type)) {
        Redir r;
        if (!parse_redirection(p, &r)) {
            ast_free(body);
            for (size_t i = 0; i < redir_count; i++) {
                word_free(&redirs[i].target);
            }
            free(redirs);
            return NULL;
        }
        if (redir_count >= redir_cap) {
            redir_cap = redir_cap == 0 ? 4 : redir_cap * 2;
            redirs = xrealloc(redirs, redir_cap * sizeof(Redir));
        }
        redirs[redir_count++] = r;
    }

    return ast_new_subshell(body, redirs, redir_count);
}

static AstNode *parse_command(Parser *p) {
    if (peek(p)->type == TOK_LPAREN) {
        return parse_subshell(p);
    }
    return parse_simple(p);
}

static AstNode *parse_pipeline(Parser *p) {
    AstNode *first = parse_command(p);
    if (first == NULL) {
        return NULL;
    }

    if (peek(p)->type != TOK_PIPE && peek(p)->type != TOK_PIPE_BOTH) {
        return first;
    }

    size_t cap = 4;
    size_t count = 1;
    AstNode **commands = xmalloc(cap * sizeof(AstNode *));
    PipeOp *ops = xmalloc(cap * sizeof(PipeOp));
    commands[0] = first;

    while (peek(p)->type == TOK_PIPE || peek(p)->type == TOK_PIPE_BOTH) {
        PipeOp op = peek(p)->type == TOK_PIPE_BOTH ? PIPE_BOTH : PIPE_STDOUT;
        advance(p);
        skip_newlines(p);

        if (peek(p)->type == TOK_EOF) {
            for (size_t i = 0; i < count; i++) {
                ast_free(commands[i]);
            }
            free(commands);
            free(ops);
            p->status = PARSE_INCOMPLETE;
            return NULL;
        }

        AstNode *next_cmd = parse_command(p);
        if (next_cmd == NULL) {
            for (size_t i = 0; i < count; i++) {
                ast_free(commands[i]);
            }
            free(commands);
            free(ops);
            return NULL;
        }

        if (count >= cap) {
            cap *= 2;
            commands = xrealloc(commands, cap * sizeof(AstNode *));
            ops = xrealloc(ops, cap * sizeof(PipeOp));
        }
        ops[count - 1] = op;
        commands[count++] = next_cmd;
    }

    return ast_new_pipeline(commands, ops, count);
}

static AstNode *parse_and_or(Parser *p) {
    AstNode *left = parse_pipeline(p);
    if (left == NULL) {
        return NULL;
    }

    while (peek(p)->type == TOK_AND || peek(p)->type == TOK_OR) {
        AndOrOp op = peek(p)->type == TOK_AND ? AND_OR_AND : AND_OR_OR;
        advance(p);
        skip_newlines(p);

        if (peek(p)->type == TOK_EOF) {
            ast_free(left);
            p->status = PARSE_INCOMPLETE;
            return NULL;
        }

        AstNode *right = parse_pipeline(p);
        if (right == NULL) {
            ast_free(left);
            return NULL;
        }
        left = ast_new_and_or(op, left, right);
    }

    return left;
}

static AstNode *parse_list(Parser *p) {
    AstNode *first = parse_and_or(p);
    if (first == NULL) {
        return NULL;
    }

    size_t cap = 4;
    size_t count = 1;
    ListItem *items = xmalloc(cap * sizeof(ListItem));
    items[0].node = first;
    items[0].background = false;

    for (;;) {
        TokenType t = peek(p)->type;
        if (t == TOK_AMP) {
            items[count - 1].background = true;
            advance(p);
        } else if (t == TOK_SEMI || t == TOK_NEWLINE) {
            advance(p);
        } else {
            break;
        }

        skip_newlines(p);
        if (peek(p)->type == TOK_EOF || peek(p)->type == TOK_RPAREN) {
            break;
        }

        AstNode *next_item = parse_and_or(p);
        if (next_item == NULL) {
            for (size_t i = 0; i < count; i++) {
                ast_free(items[i].node);
            }
            free(items);
            return NULL;
        }

        if (count >= cap) {
            cap *= 2;
            items = xrealloc(items, cap * sizeof(ListItem));
        }
        items[count].node = next_item;
        items[count].background = false;
        count++;
    }

    if (count == 1 && !items[0].background) {
        AstNode *single = items[0].node;
        free(items);
        return single;
    }

    return ast_new_list(items, count);
}

ParseStatus parser_parse(const TokenList *tokens, AstNode **out_ast) {
    *out_ast = NULL;
    Parser p = {tokens, 0, PARSE_OK};

    skip_newlines(&p);
    if (peek(&p)->type == TOK_EOF) {
        return PARSE_EMPTY;
    }

    AstNode *root = parse_list(&p);
    if (root == NULL) {
        return p.status == PARSE_OK ? PARSE_ERROR : p.status;
    }

    skip_newlines(&p);
    if (peek(&p)->type != TOK_EOF) {
        ast_free(root);
        return PARSE_ERROR;
    }

    *out_ast = root;
    return PARSE_OK;
}
