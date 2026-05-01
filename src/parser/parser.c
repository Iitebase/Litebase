#include "lb_parser.h"
#include "tokenizer.h"
#include "lb_util.h"

#include <ctype.h>

typedef struct {
    LB_TokenList tokens;
    size_t pos;
    LB_Error *err;
} Parser;

static LB_Token *peek(Parser *p) {
    if (p->pos >= p->tokens.count) {
        return &p->tokens.items[p->tokens.count - 1];
    }
    return &p->tokens.items[p->pos];
}

static LB_Token *previous(Parser *p) {
    if (p->pos == 0) {
        return NULL;
    }
    return &p->tokens.items[p->pos - 1];
}

static bool match(Parser *p, LB_TokenType type) {
    if (peek(p)->type == type) {
        p->pos += 1;
        return true;
    }
    return false;
}

static LB_Token *consume(Parser *p, LB_TokenType type, const char *message) {
    if (peek(p)->type == type) {
        p->pos += 1;
        return previous(p);
    }
    lb_error_set(p->err, LB_ERR_PARSE, "%s", message);
    return NULL;
}

static LB_Expr *expr_alloc(Parser *p) {
    LB_Expr *expr = (LB_Expr *)calloc(1, sizeof(LB_Expr));
    if (!expr) {
        lb_error_set(p->err, LB_ERR_OOM, "out of memory");
    }
    return expr;
}

static LB_Expr *parse_expression(Parser *p);

static LB_Expr *parse_primary(Parser *p) {
    if (match(p, TOK_NUMBER)) {
        LB_Token *tok = previous(p);
        bool is_float = false;
        for (const char *c = tok->lexeme; *c; ++c) {
            if (*c == '.') {
                is_float = true;
                break;
            }
        }
        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_LITERAL;
        if (is_float) {
            expr->as.literal = lb_value_float(strtod(tok->lexeme, NULL));
        } else {
            expr->as.literal = lb_value_int(strtoll(tok->lexeme, NULL, 10));
        }
        return expr;
    }

    if (match(p, TOK_STRING)) {
        LB_Token *tok = previous(p);
        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_LITERAL;
        expr->as.literal = lb_value_text(tok->lexeme, (uint32_t)strlen(tok->lexeme), p->err);
        if (p->err && p->err->code != LB_OK) {
            expr_free(expr);
            return NULL;
        }
        return expr;
    }

    if (match(p, TOK_TRUE)) {
        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_LITERAL;
        expr->as.literal = lb_value_bool(1);
        return expr;
    }

    if (match(p, TOK_FALSE)) {
        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_LITERAL;
        expr->as.literal = lb_value_bool(0);
        return expr;
    }

    if (match(p, TOK_NULL)) {
        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_LITERAL;
        expr->as.literal = lb_value_null();
        return expr;
    }

    if (match(p, TOK_IDENT) || match(p, TOK_COUNT)) {
        LB_Token *tok = previous(p);
        bool is_count = (tok->type == TOK_COUNT);
        const char *name = is_count ? "count" : tok->lexeme;
        if (match(p, TOK_LPAREN)) {
            LB_Expr *expr = expr_alloc(p);
            if (!expr) {
                return NULL;
            }
            expr->type = LB_EXPR_FUNC;
            expr->as.func.name = lb_strdup(name, p->err);
            if (!expr->as.func.name) {
                free(expr);
                return NULL;
            }
            expr->as.func.arg = NULL;
            expr->as.func.is_count_star = false;

            if (match(p, TOK_STAR)) {
                expr->as.func.is_count_star = true;
            } else {
                expr->as.func.arg = parse_expression(p);
                if (!expr->as.func.arg) {
                    return NULL;
                }
            }
            if (!consume(p, TOK_RPAREN, "expected ')' after function")) {
                return NULL;
            }
            return expr;
        }

        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_COLUMN;
        expr->as.column_name = lb_strdup(name, p->err);
        if (!expr->as.column_name) {
            free(expr);
            return NULL;
        }
        return expr;
    }

    if (match(p, TOK_STAR)) {
        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_COLUMN;
        expr->as.column_name = lb_strdup("*", p->err);
        if (!expr->as.column_name) {
            free(expr);
            return NULL;
        }
        return expr;
    }

    if (match(p, TOK_LPAREN)) {
        LB_Expr *expr = parse_expression(p);
        if (!expr) {
            return NULL;
        }
        if (!consume(p, TOK_RPAREN, "expected ')'")) {
            return NULL;
        }
        return expr;
    }

    lb_error_set(p->err, LB_ERR_PARSE, "expected expression");
    return NULL;
}

static LB_Expr *parse_unary(Parser *p) {
    if (match(p, TOK_MINUS)) {
        LB_Expr *expr = expr_alloc(p);
        if (!expr) {
            return NULL;
        }
        expr->type = LB_EXPR_UNARY;
        expr->as.unary.op = LB_UN_NEG;
        expr->as.unary.expr = parse_unary(p);
        if (!expr->as.unary.expr) {
            return NULL;
        }
        return expr;
    }
    return parse_primary(p);
}

static LB_Expr *parse_factor(Parser *p) {
    LB_Expr *expr = parse_unary(p);
    while (match(p, TOK_STAR) || match(p, TOK_SLASH)) {
        LB_Token *op = previous(p);
        LB_Expr *right = parse_unary(p);
        if (!right) {
            return NULL;
        }
        LB_Expr *binary = expr_alloc(p);
        if (!binary) {
            return NULL;
        }
        binary->type = LB_EXPR_BINARY;
        binary->as.binary.left = expr;
        binary->as.binary.right = right;
        binary->as.binary.op = (op->type == TOK_STAR) ? LB_BIN_MUL : LB_BIN_DIV;
        expr = binary;
    }
    return expr;
}

static LB_Expr *parse_term(Parser *p) {
    LB_Expr *expr = parse_factor(p);
    while (match(p, TOK_PLUS) || match(p, TOK_MINUS)) {
        LB_Token *op = previous(p);
        LB_Expr *right = parse_factor(p);
        if (!right) {
            return NULL;
        }
        LB_Expr *binary = expr_alloc(p);
        if (!binary) {
            return NULL;
        }
        binary->type = LB_EXPR_BINARY;
        binary->as.binary.left = expr;
        binary->as.binary.right = right;
        binary->as.binary.op = (op->type == TOK_PLUS) ? LB_BIN_ADD : LB_BIN_SUB;
        expr = binary;
    }
    return expr;
}

static LB_Expr *parse_comparison(Parser *p) {
    LB_Expr *expr = parse_term(p);
    if (match(p, TOK_EQ) || match(p, TOK_LT) || match(p, TOK_GT)) {
        LB_Token *op = previous(p);
        LB_Expr *right = parse_term(p);
        if (!right) {
            return NULL;
        }
        LB_Expr *binary = expr_alloc(p);
        if (!binary) {
            return NULL;
        }
        binary->type = LB_EXPR_BINARY;
        binary->as.binary.left = expr;
        binary->as.binary.right = right;
        if (op->type == TOK_EQ) {
            binary->as.binary.op = LB_BIN_EQ;
        } else if (op->type == TOK_LT) {
            binary->as.binary.op = LB_BIN_LT;
        } else {
            binary->as.binary.op = LB_BIN_GT;
        }
        return binary;
    }
    return expr;
}

static LB_Expr *parse_and(Parser *p) {
    LB_Expr *expr = parse_comparison(p);
    while (match(p, TOK_AND)) {
        LB_Expr *right = parse_comparison(p);
        if (!right) {
            return NULL;
        }
        LB_Expr *binary = expr_alloc(p);
        if (!binary) {
            return NULL;
        }
        binary->type = LB_EXPR_BINARY;
        binary->as.binary.left = expr;
        binary->as.binary.right = right;
        binary->as.binary.op = LB_BIN_AND;
        expr = binary;
    }
    return expr;
}

static LB_Expr *parse_or(Parser *p) {
    LB_Expr *expr = parse_and(p);
    while (match(p, TOK_OR)) {
        LB_Expr *right = parse_and(p);
        if (!right) {
            return NULL;
        }
        LB_Expr *binary = expr_alloc(p);
        if (!binary) {
            return NULL;
        }
        binary->type = LB_EXPR_BINARY;
        binary->as.binary.left = expr;
        binary->as.binary.right = right;
        binary->as.binary.op = LB_BIN_OR;
        expr = binary;
    }
    return expr;
}

static LB_Expr *parse_expression(Parser *p) {
    return parse_or(p);
}

static void expr_free(LB_Expr *expr) {
    if (!expr) {
        return;
    }
    switch (expr->type) {
        case LB_EXPR_LITERAL:
            lb_value_free(&expr->as.literal);
            break;
        case LB_EXPR_COLUMN:
            free(expr->as.column_name);
            break;
        case LB_EXPR_BINARY:
            expr_free(expr->as.binary.left);
            expr_free(expr->as.binary.right);
            break;
        case LB_EXPR_UNARY:
            expr_free(expr->as.unary.expr);
            break;
        case LB_EXPR_FUNC:
            free(expr->as.func.name);
            expr_free(expr->as.func.arg);
            break;
    }
    free(expr);
}

static bool parse_select_list(Parser *p, LB_SelectItem **out_items, uint32_t *out_count) {
    LB_SelectItem *items = NULL;
    uint32_t count = 0;

    for (;;) {
        LB_Expr *expr = parse_expression(p);
        if (!expr) {
            goto fail;
        }

        char *alias = NULL;
        if (match(p, TOK_AS)) {
            LB_Token *alias_tok = consume(p, TOK_IDENT, "expected alias after AS");
            if (!alias_tok) {
                expr_free(expr);
                goto fail;
            }
            alias = lb_strdup(alias_tok->lexeme, p->err);
        } else if (peek(p)->type == TOK_IDENT) {
            LB_Token *alias_tok = peek(p);
            alias = lb_strdup(alias_tok->lexeme, p->err);
            p->pos += 1;
        }

        LB_SelectItem *new_items = (LB_SelectItem *)realloc(items, sizeof(LB_SelectItem) * (count + 1));
        if (!new_items) {
            expr_free(expr);
            free(alias);
            lb_error_set(p->err, LB_ERR_OOM, "out of memory");
            goto fail;
        }
        items = new_items;
        items[count].expr = expr;
        items[count].alias = alias;
        count += 1;

        if (!match(p, TOK_COMMA)) {
            break;
        }
    }

    *out_items = items;
    *out_count = count;
    return true;

fail:
    if (items) {
        for (uint32_t i = 0; i < count; ++i) {
            expr_free(items[i].expr);
            free(items[i].alias);
        }
        free(items);
    }
    return false;
}

static LB_Type parse_type(Parser *p) {
    if (match(p, TOK_IDENT)) {
        LB_Token *tok = previous(p);
        if (lb_stricmp(tok->lexeme, "int") == 0) return LB_TYPE_INT;
        if (lb_stricmp(tok->lexeme, "float") == 0) return LB_TYPE_FLOAT;
        if (lb_stricmp(tok->lexeme, "text") == 0) return LB_TYPE_TEXT;
        if (lb_stricmp(tok->lexeme, "bool") == 0 || lb_stricmp(tok->lexeme, "boolean") == 0) return LB_TYPE_BOOL;
    }
    lb_error_set(p->err, LB_ERR_PARSE, "expected column type");
    return LB_TYPE_NULL;
}

static LB_Statement *parse_create(Parser *p) {
    if (!consume(p, TOK_TABLE, "expected TABLE after CREATE")) {
        return NULL;
    }
    LB_Token *name = consume(p, TOK_IDENT, "expected table name");
    if (!name) {
        return NULL;
    }
    if (!consume(p, TOK_LPAREN, "expected '(' after table name")) {
        return NULL;
    }

    LB_AstColumnDef *columns = NULL;
    uint32_t count = 0;

    for (;;) {
        LB_Token *col = consume(p, TOK_IDENT, "expected column name");
        if (!col) {
            goto fail;
        }
        LB_Type type = parse_type(p);
        if (type == LB_TYPE_NULL) {
            goto fail;
        }

        LB_AstColumnDef *new_cols = (LB_AstColumnDef *)realloc(columns, sizeof(LB_AstColumnDef) * (count + 1));
        if (!new_cols) {
            lb_error_set(p->err, LB_ERR_OOM, "out of memory");
            goto fail;
        }
        columns = new_cols;
        columns[count].name = lb_strdup(col->lexeme, p->err);
        columns[count].type = type;
        count += 1;

        if (!match(p, TOK_COMMA)) {
            break;
        }
    }

    if (!consume(p, TOK_RPAREN, "expected ')' after columns")) {
        goto fail;
    }

    LB_Statement *stmt = (LB_Statement *)calloc(1, sizeof(LB_Statement));
    if (!stmt) {
        lb_error_set(p->err, LB_ERR_OOM, "out of memory");
        goto fail;
    }
    stmt->type = LB_STMT_CREATE_TABLE;
    stmt->as.create_table.table_name = lb_strdup(name->lexeme, p->err);
    stmt->as.create_table.columns = columns;
    stmt->as.create_table.column_count = count;
    return stmt;

fail:
    if (columns) {
        for (uint32_t i = 0; i < count; ++i) {
            free(columns[i].name);
        }
        free(columns);
    }
    return NULL;
}

static LB_Statement *parse_insert(Parser *p) {
    if (!consume(p, TOK_INTO, "expected INTO after INSERT")) {
        return NULL;
    }
    LB_Token *name = consume(p, TOK_IDENT, "expected table name");
    if (!name) {
        return NULL;
    }

    char **columns = NULL;
    uint32_t column_count = 0;
    bool has_column_list = false;

    if (match(p, TOK_LPAREN)) {
        has_column_list = true;
        for (;;) {
            LB_Token *col = consume(p, TOK_IDENT, "expected column name");
            if (!col) {
                goto fail;
            }
            char **new_cols = (char **)realloc(columns, sizeof(char *) * (column_count + 1));
            if (!new_cols) {
                lb_error_set(p->err, LB_ERR_OOM, "out of memory");
                goto fail;
            }
            columns = new_cols;
            columns[column_count] = lb_strdup(col->lexeme, p->err);
            column_count += 1;
            if (!match(p, TOK_COMMA)) {
                break;
            }
        }
        if (!consume(p, TOK_RPAREN, "expected ')' after column list")) {
            goto fail;
        }
    }

    if (!consume(p, TOK_VALUES, "expected VALUES")) {
        goto fail;
    }
    if (!consume(p, TOK_LPAREN, "expected '(' after VALUES")) {
        goto fail;
    }

    LB_Expr **values = NULL;
    uint32_t value_count = 0;
    for (;;) {
        LB_Expr *expr = parse_expression(p);
        if (!expr) {
            goto fail;
        }
        LB_Expr **new_vals = (LB_Expr **)realloc(values, sizeof(LB_Expr *) * (value_count + 1));
        if (!new_vals) {
            expr_free(expr);
            lb_error_set(p->err, LB_ERR_OOM, "out of memory");
            goto fail;
        }
        values = new_vals;
        values[value_count++] = expr;
        if (!match(p, TOK_COMMA)) {
            break;
        }
    }
    if (!consume(p, TOK_RPAREN, "expected ')' after values")) {
        goto fail;
    }

    LB_Statement *stmt = (LB_Statement *)calloc(1, sizeof(LB_Statement));
    if (!stmt) {
        lb_error_set(p->err, LB_ERR_OOM, "out of memory");
        goto fail;
    }
    stmt->type = LB_STMT_INSERT;
    stmt->as.insert.table_name = lb_strdup(name->lexeme, p->err);
    stmt->as.insert.columns = columns;
    stmt->as.insert.column_count = column_count;
    stmt->as.insert.has_column_list = has_column_list;
    stmt->as.insert.values = values;
    stmt->as.insert.value_count = value_count;
    return stmt;

fail:
    if (columns) {
        for (uint32_t i = 0; i < column_count; ++i) {
            free(columns[i]);
        }
        free(columns);
    }
    if (values) {
        for (uint32_t i = 0; i < value_count; ++i) {
            expr_free(values[i]);
        }
        free(values);
    }
    return NULL;
}

static LB_Statement *parse_select(Parser *p) {
    LB_SelectItem *items = NULL;
    uint32_t item_count = 0;

    if (!parse_select_list(p, &items, &item_count)) {
        return NULL;
    }

    if (!consume(p, TOK_FROM, "expected FROM")) {
        goto fail;
    }
    LB_Token *name = consume(p, TOK_IDENT, "expected table name");
    if (!name) {
        goto fail;
    }

    LB_Expr *where = NULL;
    if (match(p, TOK_WHERE)) {
        where = parse_expression(p);
        if (!where) {
            goto fail;
        }
    }

    char *order_by = NULL;
    bool order_desc = false;
    bool has_order = false;
    if (match(p, TOK_ORDER)) {
        if (!consume(p, TOK_BY, "expected BY after ORDER")) {
            goto fail;
        }
        LB_Token *col = consume(p, TOK_IDENT, "expected column name after ORDER BY");
        if (!col) {
            goto fail;
        }
        order_by = lb_strdup(col->lexeme, p->err);
        has_order = true;
        if (match(p, TOK_DESC)) {
            order_desc = true;
        } else {
            match(p, TOK_ASC);
        }
    }

    bool has_limit = false;
    uint64_t limit = 0;
    bool has_offset = false;
    uint64_t offset = 0;

    if (match(p, TOK_LIMIT)) {
        LB_Token *tok = consume(p, TOK_NUMBER, "expected LIMIT value");
        if (!tok) {
            goto fail;
        }
        has_limit = true;
        limit = (uint64_t)strtoull(tok->lexeme, NULL, 10);
        if (match(p, TOK_OFFSET)) {
            LB_Token *ot = consume(p, TOK_NUMBER, "expected OFFSET value");
            if (!ot) {
                goto fail;
            }
            has_offset = true;
            offset = (uint64_t)strtoull(ot->lexeme, NULL, 10);
        }
    }

    LB_Statement *stmt = (LB_Statement *)calloc(1, sizeof(LB_Statement));
    if (!stmt) {
        lb_error_set(p->err, LB_ERR_OOM, "out of memory");
        goto fail;
    }
    stmt->type = LB_STMT_SELECT;
    stmt->as.select.table_name = lb_strdup(name->lexeme, p->err);
    stmt->as.select.items = items;
    stmt->as.select.item_count = item_count;
    stmt->as.select.where = where;
    stmt->as.select.order_by = order_by;
    stmt->as.select.order_desc = order_desc;
    stmt->as.select.has_order = has_order;
    stmt->as.select.has_limit = has_limit;
    stmt->as.select.limit = limit;
    stmt->as.select.has_offset = has_offset;
    stmt->as.select.offset = offset;
    return stmt;

fail:
    if (items) {
        for (uint32_t i = 0; i < item_count; ++i) {
            expr_free(items[i].expr);
            free(items[i].alias);
        }
        free(items);
    }
    expr_free(where);
    free(order_by);
    return NULL;
}

static LB_Statement *parse_update(Parser *p) {
    LB_Token *name = consume(p, TOK_IDENT, "expected table name");
    if (!name) {
        return NULL;
    }
    if (!consume(p, TOK_SET, "expected SET")) {
        return NULL;
    }

    LB_Assignment *assignments = NULL;
    uint32_t count = 0;

    for (;;) {
        LB_Token *col = consume(p, TOK_IDENT, "expected column name");
        if (!col) {
            goto fail;
        }
        if (!consume(p, TOK_EQ, "expected '=' after column")) {
            goto fail;
        }
        LB_Expr *expr = parse_expression(p);
        if (!expr) {
            goto fail;
        }
        LB_Assignment *new_assign = (LB_Assignment *)realloc(assignments, sizeof(LB_Assignment) * (count + 1));
        if (!new_assign) {
            expr_free(expr);
            lb_error_set(p->err, LB_ERR_OOM, "out of memory");
            goto fail;
        }
        assignments = new_assign;
        assignments[count].name = lb_strdup(col->lexeme, p->err);
        assignments[count].expr = expr;
        count += 1;
        if (!match(p, TOK_COMMA)) {
            break;
        }
    }

    LB_Expr *where = NULL;
    if (match(p, TOK_WHERE)) {
        where = parse_expression(p);
        if (!where) {
            goto fail;
        }
    }

    LB_Statement *stmt = (LB_Statement *)calloc(1, sizeof(LB_Statement));
    if (!stmt) {
        lb_error_set(p->err, LB_ERR_OOM, "out of memory");
        goto fail;
    }
    stmt->type = LB_STMT_UPDATE;
    stmt->as.update.table_name = lb_strdup(name->lexeme, p->err);
    stmt->as.update.assignments = assignments;
    stmt->as.update.assignment_count = count;
    stmt->as.update.where = where;
    return stmt;

fail:
    if (assignments) {
        for (uint32_t i = 0; i < count; ++i) {
            free(assignments[i].name);
            expr_free(assignments[i].expr);
        }
        free(assignments);
    }
    expr_free(where);
    return NULL;
}

static LB_Statement *parse_delete(Parser *p) {
    if (!consume(p, TOK_FROM, "expected FROM after DELETE")) {
        return NULL;
    }
    LB_Token *name = consume(p, TOK_IDENT, "expected table name");
    if (!name) {
        return NULL;
    }

    LB_Expr *where = NULL;
    if (match(p, TOK_WHERE)) {
        where = parse_expression(p);
        if (!where) {
            return NULL;
        }
    }

    LB_Statement *stmt = (LB_Statement *)calloc(1, sizeof(LB_Statement));
    if (!stmt) {
        lb_error_set(p->err, LB_ERR_OOM, "out of memory");
        expr_free(where);
        return NULL;
    }
    stmt->type = LB_STMT_DELETE;
    stmt->as.delete_stmt.table_name = lb_strdup(name->lexeme, p->err);
    stmt->as.delete_stmt.where = where;
    return stmt;
}

LB_Result lb_parse_sql(const char *sql, LB_Statement **out, LB_Error *err) {
    if (!sql || !out) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid arguments");
        return LB_ERR_INTERNAL;
    }

    Parser parser;
    memset(&parser, 0, sizeof(Parser));
    parser.err = err;

    LB_Result res = lb_tokenize(sql, &parser.tokens, err);
    if (res != LB_OK) {
        return res;
    }

    LB_Statement *stmt = NULL;

    if (match(&parser, TOK_CREATE)) {
        stmt = parse_create(&parser);
    } else if (match(&parser, TOK_INSERT)) {
        stmt = parse_insert(&parser);
    } else if (match(&parser, TOK_SELECT)) {
        stmt = parse_select(&parser);
    } else if (match(&parser, TOK_UPDATE)) {
        stmt = parse_update(&parser);
    } else if (match(&parser, TOK_DELETE)) {
        stmt = parse_delete(&parser);
    } else {
        lb_error_set(err, LB_ERR_PARSE, "unknown statement");
    }

    lb_token_list_free(&parser.tokens);

    if (!stmt) {
        return LB_ERR_PARSE;
    }

    *out = stmt;
    return LB_OK;
}

void lb_statement_free(LB_Statement *stmt) {
    if (!stmt) {
        return;
    }
    switch (stmt->type) {
        case LB_STMT_CREATE_TABLE:
            free(stmt->as.create_table.table_name);
            for (uint32_t i = 0; i < stmt->as.create_table.column_count; ++i) {
                free(stmt->as.create_table.columns[i].name);
            }
            free(stmt->as.create_table.columns);
            break;
        case LB_STMT_INSERT:
            free(stmt->as.insert.table_name);
            for (uint32_t i = 0; i < stmt->as.insert.column_count; ++i) {
                free(stmt->as.insert.columns[i]);
            }
            free(stmt->as.insert.columns);
            for (uint32_t i = 0; i < stmt->as.insert.value_count; ++i) {
                expr_free(stmt->as.insert.values[i]);
            }
            free(stmt->as.insert.values);
            break;
        case LB_STMT_SELECT:
            free(stmt->as.select.table_name);
            for (uint32_t i = 0; i < stmt->as.select.item_count; ++i) {
                expr_free(stmt->as.select.items[i].expr);
                free(stmt->as.select.items[i].alias);
            }
            free(stmt->as.select.items);
            expr_free(stmt->as.select.where);
            free(stmt->as.select.order_by);
            break;
        case LB_STMT_UPDATE:
            free(stmt->as.update.table_name);
            for (uint32_t i = 0; i < stmt->as.update.assignment_count; ++i) {
                free(stmt->as.update.assignments[i].name);
                expr_free(stmt->as.update.assignments[i].expr);
            }
            free(stmt->as.update.assignments);
            expr_free(stmt->as.update.where);
            break;
        case LB_STMT_DELETE:
            free(stmt->as.delete_stmt.table_name);
            expr_free(stmt->as.delete_stmt.where);
            break;
    }
    free(stmt);
}
