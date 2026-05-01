#ifndef LB_EXPR_H
#define LB_EXPR_H

#include "lb_planner.h"

typedef enum {
    LB_TRUTH_FALSE = 0,
    LB_TRUTH_TRUE = 1,
    LB_TRUTH_NULL = 2
} LB_Truth;

LB_Result lb_eval_expr(const LB_BoundExpr *expr, const LB_Row *row, uint32_t column_count, LB_Value *out, LB_Error *err);
LB_Truth lb_truth_from_value(const LB_Value *v, LB_Error *err);
LB_Result lb_convert_value(LB_Value *v, LB_Type dest, LB_Error *err);

#endif
