#ifndef LEXER_H
#define LEXER_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    QUOTE_NONE,
    QUOTE_SINGLE,
    QUOTE_DOUBLE
} QuoteKind;

typedef struct {
    char *text;
    QuoteKind quote;
} WordPart;

typedef struct {
    WordPart *parts;
    size_t count;
    size_t capacity;
} Word;

typedef enum {
    TOK_WORD,
    TOK_NEWLINE,
    TOK_PIPE,
    TOK_PIPE_BOTH,
    TOK_AMP,
    TOK_SEMI,
    TOK_AND,
    TOK_OR,
    TOK_LPAREN,
    TOK_RPAREN,
    TOK_REDIR_IN,
    TOK_REDIR_OUT,
    TOK_REDIR_APP,
    TOK_REDIR_RDWR,
    TOK_REDIR_BOTH,
    TOK_REDIR_BAPP,
    TOK_EOF
} TokenType;

typedef struct {
    TokenType type;
    Word word;
} Token;

typedef struct {
    Token *items;
    size_t count;
    size_t capacity;
} TokenList;

typedef enum {
    LEX_OK,
    LEX_INCOMPLETE,
    LEX_ERROR
} LexStatus;

Word word_clone(const Word *word);
void word_free(Word *word);
char *word_to_string(const Word *word);

LexStatus lexer_tokenize(const char *input, TokenList *out_tokens);
void token_list_free(TokenList *list);
const char *token_type_name(TokenType type);
void token_list_dump(const TokenList *list);

#endif
