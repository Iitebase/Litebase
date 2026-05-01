#ifndef LB_PARSER_H
#define LB_PARSER_H

#include "lb_value.h"

typedef enum {
    LB_STMT_CREATE_TABLE,
    LB_STMT_INSERT,
    LB_STMT_SELECT,
    LB_STMT_UPDATE,
    LB_STMT_DELETE
} LB_StmtType;

typedef enum {
    LB_EXPR_LITERAL,
    LB_EXPR_COLUMN,
    LB_EXPR_BINARY,
    LB_EXPR_UNARY,
    LB_EXPR_FUNC
} LB_ExprType;

typedef enum {
    LB_BIN_ADD,
    LB_BIN_SUB,
    LB_BIN_MUL,
    LB_BIN_DIV,
    LB_BIN_EQ,
    LB_BIN_LT,
    LB_BIN_GT,
    LB_BIN_AND,
    LB_BIN_OR
} LB_BinOp;

typedef enum {
    LB_UN_NEG
} LB_UnOp;

typedef struct LB_Expr LB_Expr;

typedef struct {
    char *name;
    LB_Type type;
} LB_AstColumnDef;

typedef struct {
    LB_Expr *expr;
    char *alias;
} LB_SelectItem;

typedef struct {
    char *name;
    LB_Expr *expr;
} LB_Assignment;

struct LB_Expr {
    LB_ExprType type;
    union {
        LB_Value literal;
        char *column_name;
        struct {
            LB_BinOp op;
            LB_Expr *left;
            LB_Expr *right;
        } binary;
        struct {
            LB_UnOp op;
            LB_Expr *expr;
        } unary;
        struct {
            char *name;
            LB_Expr *arg;
            bool is_count_star;
        } func;
    } as;
};

typedef struct {
    LB_StmtType type;
    union {
        struct {
            char *table_name;
            LB_AstColumnDef *columns;
            uint32_t column_count;
        } create_table;
        struct {
            char *table_name;
            char **columns;
            uint32_t column_count;
            bool has_column_list;
            LB_Expr **values;
            uint32_t value_count;
        } insert;
        struct {
            char *table_name;
            LB_SelectItem *items;
            uint32_t item_count;
            LB_Expr *where;
            char *order_by;
            bool order_desc;
            bool has_order;
            bool has_limit;
            uint64_t limit;
            bool has_offset;
            uint64_t offset;
        } select;
        struct {
            char *table_name;
            LB_Assignment *assignments;
            uint32_t assignment_count;
            LB_Expr *where;
        } update;
        struct {
            char *table_name;
            LB_Expr *where;
        } delete_stmt;
    } as;
} LB_Statement;

LB_Result lb_parse_sql(const char *sql, LB_Statement **out, LB_Error *err);
void lb_statement_free(LB_Statement *stmt);

#endif
