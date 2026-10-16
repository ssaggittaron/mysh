#include "lexer.h"
#include "shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    return c == ' ' || c == '\t' || c == '\n' || c == '|' || c == '&' || c == ';' ||
           c == '<' || c == '>';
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
        if (input[pos] == '\n') {
            Token tok = {TOK_NEWLINE, {NULL, 0, 0}};
            token_list_push(out_tokens, tok);
            pos++;
            continue;
        }
        TokenType op = TOK_EOF;
        if (input[pos] == '|') op = TOK_PIPE;
        else if (input[pos] == '&') op = TOK_AMP;
        else if (input[pos] == ';') op = TOK_SEMI;
        else if (input[pos] == '<') op = TOK_REDIR_IN;
        else if (input[pos] == '>') op = TOK_REDIR_OUT;
        if (op != TOK_EOF) {
            Token tok = {op, {NULL, 0, 0}};
            token_list_push(out_tokens, tok);
            pos++;
            continue;
        }

        size_t start = pos;
        while (input[pos] != '\0' && !is_metachar(input[pos])) {
            pos++;
        }
        size_t n = pos - start;
        char *s = xmalloc(n + 1);
        memcpy(s, input + start, n);
        s[n] = '\0';
        Word w = {NULL, 0, 0};
        word_push_part(&w, s, QUOTE_NONE);
        Token tok = {TOK_WORD, w};
        token_list_push(out_tokens, tok);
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
    return type == TOK_WORD ? "WORD" : "TOK";
}

void token_list_dump(const TokenList *list) {
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i].type == TOK_WORD) {
            char *t = word_to_string(&list->items[i].word);
            printf("WORD(\"%s\")\n", t);
            free(t);
        }
    }
}
