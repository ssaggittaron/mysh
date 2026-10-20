#include "lexer.h"
#include "shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

static void strbuf_init(StrBuf *sb) {
    sb->cap = 32;
    sb->len = 0;
    sb->data = xmalloc(sb->cap);
    sb->data[0] = '\0';
}

static void strbuf_push(StrBuf *sb, char c) {
    if (sb->len + 1 >= sb->cap) {
        sb->cap *= 2;
        sb->data = xrealloc(sb->data, sb->cap);
    }
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
}

static void strbuf_free(StrBuf *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

static void word_push_part(Word *word, char *text, QuoteKind quote) {
    if (word->count >= word->capacity) {
        size_t new_cap = word->capacity == 0 ? 4 : word->capacity * 2;
        word->parts = xrealloc(word->parts, new_cap * sizeof(WordPart));
        word->capacity = new_cap;
    }
    word->parts[word->count].text = text;
    word->parts[word->count].quote = quote;
    word->count++;
}

Word word_clone(const Word *word) {
    Word copy = {NULL, 0, 0};
    if (word->count == 0) {
        return copy;
    }
    copy.parts = xmalloc(word->count * sizeof(WordPart));
    copy.count = word->count;
    copy.capacity = word->count;
    for (size_t i = 0; i < word->count; i++) {
        copy.parts[i].text = xstrdup(word->parts[i].text);
        copy.parts[i].quote = word->parts[i].quote;
    }
    return copy;
}

void word_free(Word *word) {
    for (size_t i = 0; i < word->count; i++) {
        free(word->parts[i].text);
    }
    free(word->parts);
    word->parts = NULL;
    word->count = 0;
    word->capacity = 0;
}

char *word_to_string(const Word *word) {
    size_t total = 0;
    for (size_t i = 0; i < word->count; i++) {
        total += strlen(word->parts[i].text);
    }
    char *result = xmalloc(total + 1);
    size_t offset = 0;
    for (size_t i = 0; i < word->count; i++) {
        size_t part_len = strlen(word->parts[i].text);
        memcpy(result + offset, word->parts[i].text, part_len);
        offset += part_len;
    }
    result[offset] = '\0';
    return result;
}

static void token_list_push(TokenList *list, Token tok) {
    if (list->count >= list->capacity) {
        size_t new_cap = list->capacity == 0 ? 16 : list->capacity * 2;
        list->items = xrealloc(list->items, new_cap * sizeof(Token));
        list->capacity = new_cap;
    }
    list->items[list->count++] = tok;
}

static bool is_metachar(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '|' || c == '&' || c == ';' || c == '(' ||
           c == ')' || c == '<' || c == '>';
}

static bool match_operator(const char *s, size_t *out_len, TokenType *out_type) {
    if (strncmp(s, "&>>", 3) == 0) {
        *out_len = 3;
        *out_type = TOK_REDIR_BAPP;
        return true;
    }
    if (strncmp(s, "&&", 2) == 0) {
        *out_len = 2;
        *out_type = TOK_AND;
        return true;
    }
    if (strncmp(s, "||", 2) == 0) {
        *out_len = 2;
        *out_type = TOK_OR;
        return true;
    }
    if (strncmp(s, "|&", 2) == 0) {
        *out_len = 2;
        *out_type = TOK_PIPE_BOTH;
        return true;
    }
    if (strncmp(s, ">>", 2) == 0) {
        *out_len = 2;
        *out_type = TOK_REDIR_APP;
        return true;
    }
    if (strncmp(s, "<>", 2) == 0) {
        *out_len = 2;
        *out_type = TOK_REDIR_RDWR;
        return true;
    }
    if (strncmp(s, "&>", 2) == 0) {
        *out_len = 2;
        *out_type = TOK_REDIR_BOTH;
        return true;
    }

    *out_len = 1;
    switch (s[0]) {
    case '|':
        *out_type = TOK_PIPE;
        return true;
    case '&':
        *out_type = TOK_AMP;
        return true;
    case ';':
        *out_type = TOK_SEMI;
        return true;
    case '(':
        *out_type = TOK_LPAREN;
        return true;
    case ')':
        *out_type = TOK_RPAREN;
        return true;
    case '<':
        *out_type = TOK_REDIR_IN;
        return true;
    case '>':
        *out_type = TOK_REDIR_OUT;
        return true;
    default:
        return false;
    }
}

static LexStatus read_single_quoted(const char *input, size_t *pos, Word *word) {
    (*pos)++;
    StrBuf sb;
    strbuf_init(&sb);

    while (input[*pos] != '\0' && input[*pos] != '\'') {
        strbuf_push(&sb, input[*pos]);
        (*pos)++;
    }

    if (input[*pos] != '\'') {
        strbuf_free(&sb);
        return LEX_INCOMPLETE;
    }

    (*pos)++;
    word_push_part(word, sb.data, QUOTE_SINGLE);
    return LEX_OK;
}

static LexStatus read_double_quoted(const char *input, size_t *pos, Word *word) {
    (*pos)++;
    StrBuf sb;
    strbuf_init(&sb);

    while (input[*pos] != '\0' && input[*pos] != '"') {
        if (input[*pos] == '\\') {
            char next = input[*pos + 1];
            if (next == '\0') {
                strbuf_free(&sb);
                return LEX_INCOMPLETE;
            }
            if (next == '\n') {
                *pos += 2;
                if (input[*pos] == '\0') {
                    strbuf_free(&sb);
                    return LEX_INCOMPLETE;
                }
                continue;
            }
            if (next == '"' || next == '\\') {
                strbuf_push(&sb, next);
                *pos += 2;
                continue;
            }
            strbuf_push(&sb, '\\');
            strbuf_push(&sb, next);
            *pos += 2;
            continue;
        }
        strbuf_push(&sb, input[*pos]);
        (*pos)++;
    }

    if (input[*pos] != '"') {
        strbuf_free(&sb);
        return LEX_INCOMPLETE;
    }

    (*pos)++;
    word_push_part(word, sb.data, QUOTE_DOUBLE);
    return LEX_OK;
}

static LexStatus read_word(const char *input, size_t *pos, Word *word) {
    while (input[*pos] != '\0' && !is_metachar(input[*pos])) {
        if (input[*pos] == '\'') {
            LexStatus st = read_single_quoted(input, pos, word);
            if (st != LEX_OK) {
                return st;
            }
        } else if (input[*pos] == '"') {
            LexStatus st = read_double_quoted(input, pos, word);
            if (st != LEX_OK) {
                return st;
            }
        } else if (input[*pos] == '\\') {
            char next = input[*pos + 1];
            if (next == '\n') {
                *pos += 2;
                if (input[*pos] == '\0') {
                    return LEX_INCOMPLETE;
                }
            } else if (next == '\0') {
                (*pos)++;
            } else {
                char *esc = xmalloc(2);
                esc[0] = next;
                esc[1] = '\0';
                word_push_part(word, esc, QUOTE_SINGLE);
                *pos += 2;
            }
        } else {
            StrBuf sb;
            strbuf_init(&sb);
            while (input[*pos] != '\0' && !is_metachar(input[*pos]) && input[*pos] != '\'' &&
                   input[*pos] != '"' && input[*pos] != '\\') {
                strbuf_push(&sb, input[*pos]);
                (*pos)++;
            }
            word_push_part(word, sb.data, QUOTE_NONE);
        }
    }
    return LEX_OK;
}

LexStatus lexer_tokenize(const char *input, TokenList *out_tokens) {
    out_tokens->items = NULL;
    out_tokens->count = 0;
    out_tokens->capacity = 0;

    size_t pos = 0;
    while (input[pos] != '\0') {
        if (input[pos] == ' ' || input[pos] == '\t') {
            pos++;
            continue;
        }

        if (input[pos] == '\\' && input[pos + 1] == '\n') {
            pos += 2;
            if (input[pos] == '\0') {
                token_list_free(out_tokens);
                return LEX_INCOMPLETE;
            }
            continue;
        }

        if (input[pos] == '\\' && input[pos + 1] == '\0') {
            pos++;
            continue;
        }

        if (input[pos] == '#') {
            while (input[pos] != '\0' && input[pos] != '\n') {
                pos++;
            }
            continue;
        }

        if (input[pos] == '\n') {
            Token tok = {TOK_NEWLINE, {NULL, 0, 0}};
            token_list_push(out_tokens, tok);
            pos++;
            continue;
        }

        size_t op_len = 0;
        TokenType op_type = TOK_EOF;
        if (match_operator(input + pos, &op_len, &op_type)) {
            Token tok = {op_type, {NULL, 0, 0}};
            token_list_push(out_tokens, tok);
            pos += op_len;
            continue;
        }

        Word word = {NULL, 0, 0};
        LexStatus st = read_word(input, &pos, &word);
        if (st != LEX_OK) {
            word_free(&word);
            token_list_free(out_tokens);
            return st;
        }
        if (word.count > 0) {
            Token tok = {TOK_WORD, word};
            token_list_push(out_tokens, tok);
        }
    }

    Token eof_tok = {TOK_EOF, {NULL, 0, 0}};
    token_list_push(out_tokens, eof_tok);
    return LEX_OK;
}

void token_list_free(TokenList *list) {
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i].type == TOK_WORD) {
            word_free(&list->items[i].word);
        }
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

const char *token_type_name(TokenType type) {
    switch (type) {
    case TOK_WORD:
        return "WORD";
    case TOK_NEWLINE:
        return "NEWLINE";
    case TOK_PIPE:
        return "PIPE(|)";
    case TOK_PIPE_BOTH:
        return "PIPE_BOTH(|&)";
    case TOK_AMP:
        return "AMP(&)";
    case TOK_SEMI:
        return "SEMI(;)";
    case TOK_AND:
        return "AND(&&)";
    case TOK_OR:
        return "OR(||)";
    case TOK_LPAREN:
        return "LPAREN(()";
    case TOK_RPAREN:
        return "RPAREN())";
    case TOK_REDIR_IN:
        return "REDIR_IN(<)";
    case TOK_REDIR_OUT:
        return "REDIR_OUT(>)";
    case TOK_REDIR_APP:
        return "REDIR_APP(>>)";
    case TOK_REDIR_RDWR:
        return "REDIR_RDWR(<>)";
    case TOK_REDIR_BOTH:
        return "REDIR_BOTH(&>)";
    case TOK_REDIR_BAPP:
        return "REDIR_BAPP(&>>)";
    case TOK_EOF:
        return "EOF";
    }
    return "UNKNOWN";
}

void token_list_dump(const TokenList *list) {
    for (size_t i = 0; i < list->count; i++) {
        TokenType t = list->items[i].type;
        if (t == TOK_WORD) {
            char *text = word_to_string(&list->items[i].word);
            printf("WORD(\"%s\")\n", text);
            free(text);
        } else {
            printf("%s\n", token_type_name(t));
        }
    }
}
