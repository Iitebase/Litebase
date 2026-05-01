#include "tokenizer.h"
#include "lb_util.h"

#include <ctype.h>

static bool token_list_push(LB_TokenList *list, LB_TokenType type, const char *start, size_t len, LB_Error *err) {
    if (list->count == list->capacity) {
        size_t new_cap = list->capacity == 0 ? 16 : list->capacity * 2;
        LB_Token *new_items = (LB_Token *)realloc(list->items, sizeof(LB_Token) * new_cap);
        if (!new_items) {
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return false;
        }
        list->items = new_items;
        list->capacity = new_cap;
    }

    LB_Token *tok = &list->items[list->count++];
    tok->type = type;
    tok->lexeme = NULL;

    if (start && len > 0) {
        tok->lexeme = (char *)malloc(len + 1);
        if (!tok->lexeme) {
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return false;
        }
        memcpy(tok->lexeme, start, len);
        tok->lexeme[len] = '\0';
    }
    return true;
}

static bool match_keyword(const char *start, size_t len, const char *kw) {
    size_t kw_len = strlen(kw);
    if (len != kw_len) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        if (tolower((unsigned char)start[i]) != tolower((unsigned char)kw[i])) {
            return false;
        }
    }
    return true;
}

static LB_TokenType keyword_type(const char *start, size_t len) {
    if (match_keyword(start, len, "select")) return TOK_SELECT;
    if (match_keyword(start, len, "insert")) return TOK_INSERT;
    if (match_keyword(start, len, "update")) return TOK_UPDATE;
    if (match_keyword(start, len, "delete")) return TOK_DELETE;
    if (match_keyword(start, len, "create")) return TOK_CREATE;
    if (match_keyword(start, len, "table")) return TOK_TABLE;
    if (match_keyword(start, len, "into")) return TOK_INTO;
    if (match_keyword(start, len, "values")) return TOK_VALUES;
    if (match_keyword(start, len, "from")) return TOK_FROM;
    if (match_keyword(start, len, "where")) return TOK_WHERE;
    if (match_keyword(start, len, "order")) return TOK_ORDER;
    if (match_keyword(start, len, "by")) return TOK_BY;
    if (match_keyword(start, len, "asc")) return TOK_ASC;
    if (match_keyword(start, len, "desc")) return TOK_DESC;
    if (match_keyword(start, len, "limit")) return TOK_LIMIT;
    if (match_keyword(start, len, "offset")) return TOK_OFFSET;
    if (match_keyword(start, len, "set")) return TOK_SET;
    if (match_keyword(start, len, "as")) return TOK_AS;
    if (match_keyword(start, len, "and")) return TOK_AND;
    if (match_keyword(start, len, "or")) return TOK_OR;
    if (match_keyword(start, len, "true")) return TOK_TRUE;
    if (match_keyword(start, len, "false")) return TOK_FALSE;
    if (match_keyword(start, len, "null")) return TOK_NULL;
    if (match_keyword(start, len, "count")) return TOK_COUNT;
    return TOK_IDENT;
}

LB_Result lb_tokenize(const char *sql, LB_TokenList *out, LB_Error *err) {
    if (!sql || !out) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid arguments");
        return LB_ERR_INTERNAL;
    }

    memset(out, 0, sizeof(LB_TokenList));

    const char *p = sql;
    while (*p) {
        if (isspace((unsigned char)*p)) {
            ++p;
            continue;
        }

        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *start = p;
            ++p;
            while (isalnum((unsigned char)*p) || *p == '_') {
                ++p;
            }
            size_t len = (size_t)(p - start);
            LB_TokenType type = keyword_type(start, len);
            if (type == TOK_IDENT) {
                if (!token_list_push(out, type, start, len, err)) {
                    lb_token_list_free(out);
                    return LB_ERR_OOM;
                }
            } else {
                if (!token_list_push(out, type, NULL, 0, err)) {
                    lb_token_list_free(out);
                    return LB_ERR_OOM;
                }
            }
            continue;
        }

        if (isdigit((unsigned char)*p)) {
            const char *start = p;
            bool has_dot = false;
            while (isdigit((unsigned char)*p) || *p == '.') {
                if (*p == '.') {
                    if (has_dot) {
                        break;
                    }
                    has_dot = true;
                }
                ++p;
            }
            size_t len = (size_t)(p - start);
            if (!token_list_push(out, TOK_NUMBER, start, len, err)) {
                lb_token_list_free(out);
                return LB_ERR_OOM;
            }
            continue;
        }

        if (*p == '\'') {
            const char *scan = p + 1;
            size_t len = 0;
            bool closed = false;
            while (*scan) {
                if (*scan == '\'') {
                    if (scan[1] == '\'') {
                        len += 1;
                        scan += 2;
                        continue;
                    }
                    closed = true;
                    break;
                }
                len += 1;
                ++scan;
            }
            if (!closed) {
                lb_error_set(err, LB_ERR_PARSE, "unterminated string literal");
                lb_token_list_free(out);
                return LB_ERR_PARSE;
            }

            char *buf = (char *)malloc(len + 1);
            if (!buf) {
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                lb_token_list_free(out);
                return LB_ERR_OOM;
            }

            const char *s = p + 1;
            size_t idx = 0;
            while (s < scan) {
                if (*s == '\'' && s[1] == '\'') {
                    buf[idx++] = '\'';
                    s += 2;
                    continue;
                }
                buf[idx++] = *s;
                ++s;
            }
            buf[idx] = '\0';

            if (!token_list_push(out, TOK_STRING, buf, idx, err)) {
                free(buf);
                lb_token_list_free(out);
                return LB_ERR_OOM;
            }
            free(buf);
            p = scan + 1;
            continue;
        }

        switch (*p) {
            case ',':
                if (!token_list_push(out, TOK_COMMA, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '(':
                if (!token_list_push(out, TOK_LPAREN, NULL, 0, err)) goto oom;
                ++p;
                break;
            case ')':
                if (!token_list_push(out, TOK_RPAREN, NULL, 0, err)) goto oom;
                ++p;
                break;
            case ';':
                if (!token_list_push(out, TOK_SEMI, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '*':
                if (!token_list_push(out, TOK_STAR, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '+':
                if (!token_list_push(out, TOK_PLUS, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '-':
                if (!token_list_push(out, TOK_MINUS, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '/':
                if (!token_list_push(out, TOK_SLASH, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '=':
                if (!token_list_push(out, TOK_EQ, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '<':
                if (!token_list_push(out, TOK_LT, NULL, 0, err)) goto oom;
                ++p;
                break;
            case '>':
                if (!token_list_push(out, TOK_GT, NULL, 0, err)) goto oom;
                ++p;
                break;
            default:
                lb_error_set(err, LB_ERR_PARSE, "unexpected character: %c", *p);
                lb_token_list_free(out);
                return LB_ERR_PARSE;
        }
    }

    if (!token_list_push(out, TOK_EOF, NULL, 0, err)) {
        lb_token_list_free(out);
        return LB_ERR_OOM;
    }

    return LB_OK;

oom:
    lb_token_list_free(out);
    lb_error_set(err, LB_ERR_OOM, "out of memory");
    return LB_ERR_OOM;
}

void lb_token_list_free(LB_TokenList *list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; i < list->count; ++i) {
        free(list->items[i].lexeme);
        list->items[i].lexeme = NULL;
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}
