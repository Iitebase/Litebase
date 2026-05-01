#ifndef LB_PLANNER_H
#define LB_PLANNER_H

#include "lb_parser.h"
#include "lb_db.h"

typedef enum {
    LB_BEXPR_LITERAL,
    LB_BEXPR_COLUMN,
    LB_BEXPR_BINARY,
    LB_BEXPR_UNARY,
    LB_BEXPR_COUNT
} LB_BoundExprType;

typedef struct LB_BoundExpr LB_BoundExpr;

struct LB_BoundExpr {
    LB_BoundExprType type;
    LB_Type value_type;
    union {
        LB_Value literal;
        uint32_t column_index;
        struct {
            LB_BinOp op;
            LB_BoundExpr *left;
            LB_BoundExpr *right;
        } binary;
        struct {
            LB_UnOp op;
            LB_BoundExpr *expr;
        } unary;
        struct {
            bool count_star;
            uint32_t column_index;
        } count;
    } as;
};

typedef enum {
    LB_PLAN_CREATE,
    LB_PLAN_INSERT,
    LB_PLAN_SELECT,
    LB_PLAN_UPDATE,
    LB_PLAN_DELETE
} LB_PlanType;

typedef struct {
    const LB_Table *table;
    LB_BoundExpr *where;
    bool has_order;
    uint32_t order_col;
    bool order_desc;
    bool has_limit;
    uint64_t limit;
    bool has_offset;
    uint64_t offset;
    bool is_count;
    bool count_star;
    uint32_t count_col;
    LB_BoundExpr **projections;
    char **aliases;
    uint32_t projection_count;
} LB_SelectPlan;

typedef struct {
    LB_Table *table;
    uint32_t *column_map;
    uint32_t column_map_count;
    LB_BoundExpr **values;
    uint32_t value_count;
} LB_InsertPlan;

typedef struct {
    LB_Table *table;
    LB_BoundExpr *where;
    uint32_t *assign_cols;
    LB_BoundExpr **assign_exprs;
    uint32_t assign_count;
} LB_UpdatePlan;

typedef struct {
    LB_Table *table;
    LB_BoundExpr *where;
} LB_DeletePlan;

typedef struct {
    LB_Schema schema;
} LB_CreatePlan;

typedef struct {
    LB_PlanType type;
    union {
        LB_SelectPlan select;
        LB_InsertPlan insert;
        LB_UpdatePlan update;
        LB_DeletePlan delete_stmt;
        LB_CreatePlan create;
    } as;
} LB_Plan;

LB_Result lb_plan(const LB_Database *db, const LB_Statement *stmt, LB_Plan **out, LB_Error *err);
void lb_plan_free(LB_Plan *plan);

#endif
