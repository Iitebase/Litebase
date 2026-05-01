#ifndef LB_TOKENIZER_H
#define LB_TOKENIZER_H

#include "lb_error.h"

typedef enum {
    TOK_EOF = 0,
    TOK_IDENT,
    TOK_NUMBER,
    TOK_STRING,
    TOK_COMMA,
    TOK_LPAREN,
    TOK_RPAREN,
    TOK_SEMI,
    TOK_STAR,
    TOK_PLUS,
    TOK_MINUS,
    TOK_SLASH,
    TOK_EQ,
    TOK_LT,
    TOK_GT,
    TOK_SELECT,
    TOK_INSERT,
    TOK_UPDATE,
    TOK_DELETE,
    TOK_CREATE,
    TOK_TABLE,
    TOK_INTO,
    TOK_VALUES,
    TOK_FROM,
    TOK_WHERE,
    TOK_ORDER,
    TOK_BY,
    TOK_ASC,
    TOK_DESC,
    TOK_LIMIT,
    TOK_OFFSET,
    TOK_SET,
    TOK_AS,
    TOK_AND,
    TOK_OR,
    TOK_TRUE,
    TOK_FALSE,
    TOK_NULL,
    TOK_COUNT
} LB_TokenType;

typedef struct {
    LB_TokenType type;
    char *lexeme;
} LB_Token;

typedef struct {
    LB_Token *items;
    size_t count;
    size_t capacity;
} LB_TokenList;

LB_Result lb_tokenize(const char *sql, LB_TokenList *out, LB_Error *err);
void lb_token_list_free(LB_TokenList *list);

#endif
