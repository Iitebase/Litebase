#include "expr.h"
#include "lb_util.h"

static LB_Truth truth_from_bool(int b) {
    return b ? LB_TRUTH_TRUE : LB_TRUTH_FALSE;
}

LB_Truth lb_truth_from_value(const LB_Value *v, LB_Error *err) {
    if (!v || v->type == LB_TYPE_NULL) {
        return LB_TRUTH_NULL;
    }
    if (v->type != LB_TYPE_BOOL) {
        lb_error_set(err, LB_ERR_TYPE, "expected boolean expression");
        return LB_TRUTH_NULL;
    }
    return truth_from_bool(v->as.b);
}

static LB_Truth truth_and(LB_Truth a, LB_Truth b) {
    if (a == LB_TRUTH_FALSE || b == LB_TRUTH_FALSE) {
        return LB_TRUTH_FALSE;
    }
    if (a == LB_TRUTH_NULL || b == LB_TRUTH_NULL) {
        return LB_TRUTH_NULL;
    }
    return LB_TRUTH_TRUE;
}

static LB_Truth truth_or(LB_Truth a, LB_Truth b) {
    if (a == LB_TRUTH_TRUE || b == LB_TRUTH_TRUE) {
        return LB_TRUTH_TRUE;
    }
    if (a == LB_TRUTH_NULL || b == LB_TRUTH_NULL) {
        return LB_TRUTH_NULL;
    }
    return LB_TRUTH_FALSE;
}

LB_Result lb_convert_value(LB_Value *v, LB_Type dest, LB_Error *err) {
    if (!v) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid value");
        return LB_ERR_INTERNAL;
    }
    if (v->type == LB_TYPE_NULL) {
        return LB_OK;
    }
    if (v->type == dest) {
        return LB_OK;
    }
    if (dest == LB_TYPE_FLOAT && v->type == LB_TYPE_INT) {
        double dv = (double)v->as.i;
        v->type = LB_TYPE_FLOAT;
        v->as.f = dv;
        return LB_OK;
    }
    if (dest == LB_TYPE_INT && v->type == LB_TYPE_FLOAT) {
        int64_t iv = (int64_t)v->as.f;
        v->type = LB_TYPE_INT;
        v->as.i = iv;
        return LB_OK;
    }
    lb_error_set(err, LB_ERR_TYPE, "type conversion not allowed");
    return LB_ERR_TYPE;
}

LB_Result lb_eval_expr(const LB_BoundExpr *expr, const LB_Row *row, uint32_t column_count, LB_Value *out, LB_Error *err) {
    if (!expr || !out) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid expression");
        return LB_ERR_INTERNAL;
    }

    *out = lb_value_null();

    switch (expr->type) {
        case LB_BEXPR_LITERAL:
            if (!lb_value_copy(&expr->as.literal, out, err)) {
                return LB_ERR_OOM;
            }
            return LB_OK;
        case LB_BEXPR_COLUMN:
            if (!row || expr->as.column_index >= column_count) {
                lb_error_set(err, LB_ERR_INTERNAL, "column index out of range");
                return LB_ERR_INTERNAL;
            }
            if (!lb_value_copy(&row->values[expr->as.column_index], out, err)) {
                return LB_ERR_OOM;
            }
            return LB_OK;
        case LB_BEXPR_UNARY: {
            LB_Value inner;
            LB_Result res = lb_eval_expr(expr->as.unary.expr, row, column_count, &inner, err);
            if (res != LB_OK) {
                return res;
            }
            if (inner.type == LB_TYPE_NULL) {
                *out = inner;
                return LB_OK;
            }
            if (inner.type != LB_TYPE_INT && inner.type != LB_TYPE_FLOAT) {
                lb_value_free(&inner);
                lb_error_set(err, LB_ERR_TYPE, "unary '-' requires numeric type");
                return LB_ERR_TYPE;
            }
            if (inner.type == LB_TYPE_INT) {
                *out = lb_value_int(-inner.as.i);
            } else {
                *out = lb_value_float(-inner.as.f);
            }
            lb_value_free(&inner);
            return LB_OK;
        }
        case LB_BEXPR_BINARY: {
            LB_Value left;
            LB_Value right;
            LB_Result res = lb_eval_expr(expr->as.binary.left, row, column_count, &left, err);
            if (res != LB_OK) {
                return res;
            }
            res = lb_eval_expr(expr->as.binary.right, row, column_count, &right, err);
            if (res != LB_OK) {
                lb_value_free(&left);
                return res;
            }

            if (expr->as.binary.op == LB_BIN_AND || expr->as.binary.op == LB_BIN_OR) {
                LB_Truth lt = lb_truth_from_value(&left, err);
                LB_Truth rt = lb_truth_from_value(&right, err);
                LB_Truth result = (expr->as.binary.op == LB_BIN_AND) ? truth_and(lt, rt) : truth_or(lt, rt);
                if (result == LB_TRUTH_NULL) {
                    *out = lb_value_null();
                } else {
                    *out = lb_value_bool(result == LB_TRUTH_TRUE);
                }
                lb_value_free(&left);
                lb_value_free(&right);
                return LB_OK;
            }

            if (expr->as.binary.op == LB_BIN_EQ || expr->as.binary.op == LB_BIN_LT || expr->as.binary.op == LB_BIN_GT) {
                bool is_null = false;
                LB_Error cmp_err;
                lb_error_clear(&cmp_err);
                int cmp = lb_value_compare(&left, &right, &is_null, &cmp_err);
                if (cmp_err.code != LB_OK) {
                    lb_error_set(err, cmp_err.code, "%s", cmp_err.message);
                    lb_value_free(&left);
                    lb_value_free(&right);
                    return cmp_err.code;
                }
                if (is_null) {
                    *out = lb_value_null();
                } else if (expr->as.binary.op == LB_BIN_EQ) {
                    *out = lb_value_bool(cmp == 0);
                } else if (expr->as.binary.op == LB_BIN_LT) {
                    *out = lb_value_bool(cmp < 0);
                } else {
                    *out = lb_value_bool(cmp > 0);
                }
                lb_value_free(&left);
                lb_value_free(&right);
                return LB_OK;
            }

            if (left.type == LB_TYPE_NULL || right.type == LB_TYPE_NULL) {
                *out = lb_value_null();
                lb_value_free(&left);
                lb_value_free(&right);
                return LB_OK;
            }

            if ((left.type != LB_TYPE_INT && left.type != LB_TYPE_FLOAT) ||
                (right.type != LB_TYPE_INT && right.type != LB_TYPE_FLOAT)) {
                lb_value_free(&left);
                lb_value_free(&right);
                lb_error_set(err, LB_ERR_TYPE, "numeric operation on non-numeric types");
                return LB_ERR_TYPE;
            }

            bool use_float = (left.type == LB_TYPE_FLOAT || right.type == LB_TYPE_FLOAT);
            if (use_float) {
                double l = (left.type == LB_TYPE_FLOAT) ? left.as.f : (double)left.as.i;
                double r = (right.type == LB_TYPE_FLOAT) ? right.as.f : (double)right.as.i;
                if (expr->as.binary.op == LB_BIN_DIV && r == 0.0) {
                    lb_value_free(&left);
                    lb_value_free(&right);
                    lb_error_set(err, LB_ERR_TYPE, "division by zero");
                    return LB_ERR_TYPE;
                }
                double result = 0.0;
                switch (expr->as.binary.op) {
                    case LB_BIN_ADD: result = l + r; break;
                    case LB_BIN_SUB: result = l - r; break;
                    case LB_BIN_MUL: result = l * r; break;
                    case LB_BIN_DIV: result = l / r; break;
                    default: break;
                }
                *out = lb_value_float(result);
            } else {
                int64_t l = left.as.i;
                int64_t r = right.as.i;
                if (expr->as.binary.op == LB_BIN_DIV && r == 0) {
                    lb_value_free(&left);
                    lb_value_free(&right);
                    lb_error_set(err, LB_ERR_TYPE, "division by zero");
                    return LB_ERR_TYPE;
                }
                int64_t result = 0;
                switch (expr->as.binary.op) {
                    case LB_BIN_ADD: result = l + r; break;
                    case LB_BIN_SUB: result = l - r; break;
                    case LB_BIN_MUL: result = l * r; break;
                    case LB_BIN_DIV: result = l / r; break;
                    default: break;
                }
                *out = lb_value_int(result);
            }

            lb_value_free(&left);
            lb_value_free(&right);
            return LB_OK;
        }
        case LB_BEXPR_COUNT:
            lb_error_set(err, LB_ERR_INTERNAL, "COUNT() cannot be evaluated as scalar");
            return LB_ERR_INTERNAL;
    }

    lb_error_set(err, LB_ERR_INTERNAL, "unknown expression type");
    return LB_ERR_INTERNAL;
}
