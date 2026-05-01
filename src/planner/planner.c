#include "lb_planner.h"
#include "lb_util.h"

static LB_BoundExpr *bound_expr_alloc(LB_Error *err) {
    LB_BoundExpr *expr = (LB_BoundExpr *)calloc(1, sizeof(LB_BoundExpr));
    if (!expr) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
    }
    return expr;
}

static void bound_expr_free(LB_BoundExpr *expr) {
    if (!expr) {
        return;
    }
    switch (expr->type) {
        case LB_BEXPR_LITERAL:
            lb_value_free(&expr->as.literal);
            break;
        case LB_BEXPR_BINARY:
            bound_expr_free(expr->as.binary.left);
            bound_expr_free(expr->as.binary.right);
            break;
        case LB_BEXPR_UNARY:
            bound_expr_free(expr->as.unary.expr);
            break;
        case LB_BEXPR_COUNT:
        case LB_BEXPR_COLUMN:
            break;
    }
    free(expr);
}

static LB_Type merge_numeric_type(LB_Type a, LB_Type b) {
    if (a == LB_TYPE_FLOAT || b == LB_TYPE_FLOAT) {
        return LB_TYPE_FLOAT;
    }
    return LB_TYPE_INT;
}

static LB_BoundExpr *bind_expr(const LB_Schema *schema, const LB_Expr *expr, bool allow_columns, LB_Error *err) {
    if (!expr) {
        return NULL;
    }

    LB_BoundExpr *out = bound_expr_alloc(err);
    if (!out) {
        return NULL;
    }

    switch (expr->type) {
        case LB_EXPR_LITERAL:
            out->type = LB_BEXPR_LITERAL;
            out->value_type = expr->as.literal.type;
            if (!lb_value_copy(&expr->as.literal, &out->as.literal, err)) {
                bound_expr_free(out);
                return NULL;
            }
            return out;
        case LB_EXPR_COLUMN: {
            if (!allow_columns) {
                lb_error_set(err, LB_ERR_TYPE, "column references not allowed here");
                bound_expr_free(out);
                return NULL;
            }
            int idx = lb_schema_find_col(schema, expr->as.column_name);
            if (idx < 0) {
                lb_error_set(err, LB_ERR_SCHEMA, "unknown column '%s'", expr->as.column_name);
                bound_expr_free(out);
                return NULL;
            }
            out->type = LB_BEXPR_COLUMN;
            out->as.column_index = (uint32_t)idx;
            out->value_type = schema->columns[idx].type;
            return out;
        }
        case LB_EXPR_UNARY: {
            out->type = LB_BEXPR_UNARY;
            out->as.unary.op = expr->as.unary.op;
            out->as.unary.expr = bind_expr(schema, expr->as.unary.expr, allow_columns, err);
            if (!out->as.unary.expr) {
                bound_expr_free(out);
                return NULL;
            }
            out->value_type = out->as.unary.expr->value_type;
            return out;
        }
        case LB_EXPR_BINARY: {
            out->type = LB_BEXPR_BINARY;
            out->as.binary.op = expr->as.binary.op;
            out->as.binary.left = bind_expr(schema, expr->as.binary.left, allow_columns, err);
            out->as.binary.right = bind_expr(schema, expr->as.binary.right, allow_columns, err);
            if (!out->as.binary.left || !out->as.binary.right) {
                bound_expr_free(out);
                return NULL;
            }
            LB_Type lt = out->as.binary.left->value_type;
            LB_Type rt = out->as.binary.right->value_type;
            if (expr->as.binary.op == LB_BIN_AND || expr->as.binary.op == LB_BIN_OR ||
                expr->as.binary.op == LB_BIN_EQ || expr->as.binary.op == LB_BIN_LT ||
                expr->as.binary.op == LB_BIN_GT) {
                out->value_type = LB_TYPE_BOOL;
            } else {
                if ((lt != LB_TYPE_INT && lt != LB_TYPE_FLOAT && lt != LB_TYPE_NULL) ||
                    (rt != LB_TYPE_INT && rt != LB_TYPE_FLOAT && rt != LB_TYPE_NULL)) {
                    lb_error_set(err, LB_ERR_TYPE, "numeric operation on non-numeric types");
                    bound_expr_free(out);
                    return NULL;
                }
                out->value_type = merge_numeric_type(lt, rt);
            }
            return out;
        }
        case LB_EXPR_FUNC: {
            if (!expr->as.func.name || lb_stricmp(expr->as.func.name, "count") != 0) {
                lb_error_set(err, LB_ERR_UNSUPPORTED, "unsupported function");
                bound_expr_free(out);
                return NULL;
            }
            out->type = LB_BEXPR_COUNT;
            out->value_type = LB_TYPE_INT;
            out->as.count.count_star = expr->as.func.is_count_star;
            if (!expr->as.func.is_count_star) {
                if (!expr->as.func.arg || expr->as.func.arg->type != LB_EXPR_COLUMN) {
                    lb_error_set(err, LB_ERR_UNSUPPORTED, "COUNT() supports only columns or *");
                    bound_expr_free(out);
                    return NULL;
                }
                int idx = lb_schema_find_col(schema, expr->as.func.arg->as.column_name);
                if (idx < 0) {
                    lb_error_set(err, LB_ERR_SCHEMA, "unknown column in COUNT()");
                    bound_expr_free(out);
                    return NULL;
                }
                out->as.count.column_index = (uint32_t)idx;
            }
            return out;
        }
    }

    bound_expr_free(out);
    lb_error_set(err, LB_ERR_INTERNAL, "unknown expression type");
    return NULL;
}

static void free_select_plan(LB_SelectPlan *plan) {
    if (!plan) {
        return;
    }
    bound_expr_free(plan->where);
    if (plan->projections) {
        for (uint32_t i = 0; i < plan->projection_count; ++i) {
            bound_expr_free(plan->projections[i]);
            free(plan->aliases[i]);
        }
        free(plan->projections);
        free(plan->aliases);
    }
}

static void free_insert_plan(LB_InsertPlan *plan) {
    if (!plan) {
        return;
    }
    if (plan->values) {
        for (uint32_t i = 0; i < plan->value_count; ++i) {
            bound_expr_free(plan->values[i]);
        }
        free(plan->values);
    }
    free(plan->column_map);
}

static void free_update_plan(LB_UpdatePlan *plan) {
    if (!plan) {
        return;
    }
    bound_expr_free(plan->where);
    if (plan->assign_exprs) {
        for (uint32_t i = 0; i < plan->assign_count; ++i) {
            bound_expr_free(plan->assign_exprs[i]);
        }
        free(plan->assign_exprs);
    }
    free(plan->assign_cols);
}

static void free_create_plan(LB_CreatePlan *plan) {
    lb_schema_free(&plan->schema);
}

LB_Result lb_plan(const LB_Database *db, const LB_Statement *stmt, LB_Plan **out, LB_Error *err) {
    if (!db || !stmt || !out) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid arguments");
        return LB_ERR_INTERNAL;
    }

    LB_Plan *plan = (LB_Plan *)calloc(1, sizeof(LB_Plan));
    if (!plan) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }

    switch (stmt->type) {
        case LB_STMT_CREATE_TABLE: {
            plan->type = LB_PLAN_CREATE;
            const LB_AstColumnDef *cols = stmt->as.create_table.columns;
            uint32_t count = stmt->as.create_table.column_count;
            LB_Result res = lb_schema_init(&plan->as.create.schema, stmt->as.create_table.table_name, count, err);
            if (res != LB_OK) {
                free(plan);
                return res;
            }
            for (uint32_t i = 0; i < count; ++i) {
                plan->as.create.schema.columns[i].name = lb_strdup(cols[i].name, err);
                plan->as.create.schema.columns[i].type = cols[i].type;
            }
            break;
        }
        case LB_STMT_INSERT: {
            plan->type = LB_PLAN_INSERT;
            LB_Table *table = lb_db_find_table((LB_Database *)db, stmt->as.insert.table_name);
            if (!table) {
                lb_error_set(err, LB_ERR_SCHEMA, "unknown table '%s'", stmt->as.insert.table_name);
                free(plan);
                return LB_ERR_SCHEMA;
            }
            uint32_t col_count = table->schema.column_count;
            uint32_t value_count = stmt->as.insert.value_count;
            if (stmt->as.insert.has_column_list) {
                if (value_count != stmt->as.insert.column_count) {
                    lb_error_set(err, LB_ERR_SCHEMA, "column count does not match values");
                    free(plan);
                    return LB_ERR_SCHEMA;
                }
            } else if (value_count != col_count) {
                lb_error_set(err, LB_ERR_SCHEMA, "value count does not match table columns");
                free(plan);
                return LB_ERR_SCHEMA;
            }

            plan->as.insert.table = table;
            plan->as.insert.column_map_count = stmt->as.insert.has_column_list ? stmt->as.insert.column_count : col_count;
            plan->as.insert.column_map = (uint32_t *)calloc(plan->as.insert.column_map_count, sizeof(uint32_t));
            if (!plan->as.insert.column_map) {
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                free(plan);
                return LB_ERR_OOM;
            }

            if (stmt->as.insert.has_column_list) {
                for (uint32_t i = 0; i < stmt->as.insert.column_count; ++i) {
                    int idx = lb_schema_find_col(&table->schema, stmt->as.insert.columns[i]);
                    if (idx < 0) {
                        lb_error_set(err, LB_ERR_SCHEMA, "unknown column '%s'", stmt->as.insert.columns[i]);
                        free_insert_plan(&plan->as.insert);
                        free(plan);
                        return LB_ERR_SCHEMA;
                    }
                    plan->as.insert.column_map[i] = (uint32_t)idx;
                }
            } else {
                for (uint32_t i = 0; i < col_count; ++i) {
                    plan->as.insert.column_map[i] = i;
                }
            }

            plan->as.insert.value_count = value_count;
            plan->as.insert.values = (LB_BoundExpr **)calloc(value_count, sizeof(LB_BoundExpr *));
            if (!plan->as.insert.values) {
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                free_insert_plan(&plan->as.insert);
                free(plan);
                return LB_ERR_OOM;
            }

            for (uint32_t i = 0; i < value_count; ++i) {
                plan->as.insert.values[i] = bind_expr(&table->schema, stmt->as.insert.values[i], false, err);
                if (!plan->as.insert.values[i]) {
                    free_insert_plan(&plan->as.insert);
                    free(plan);
                    return LB_ERR_TYPE;
                }
            }
            break;
        }
        case LB_STMT_SELECT: {
            plan->type = LB_PLAN_SELECT;
            const LB_Table *table = lb_db_find_table_const(db, stmt->as.select.table_name);
            if (!table) {
                lb_error_set(err, LB_ERR_SCHEMA, "unknown table '%s'", stmt->as.select.table_name);
                free(plan);
                return LB_ERR_SCHEMA;
            }
            plan->as.select.table = table;

            if (stmt->as.select.where) {
                plan->as.select.where = bind_expr(&table->schema, stmt->as.select.where, true, err);
                if (!plan->as.select.where) {
                    free(plan);
                    return LB_ERR_TYPE;
                }
            }

            if (stmt->as.select.has_order) {
                int idx = lb_schema_find_col(&table->schema, stmt->as.select.order_by);
                if (idx < 0) {
                    lb_error_set(err, LB_ERR_SCHEMA, "unknown ORDER BY column '%s'", stmt->as.select.order_by);
                    free_select_plan(&plan->as.select);
                    free(plan);
                    return LB_ERR_SCHEMA;
                }
                plan->as.select.has_order = true;
                plan->as.select.order_col = (uint32_t)idx;
                plan->as.select.order_desc = stmt->as.select.order_desc;
            }

            plan->as.select.has_limit = stmt->as.select.has_limit;
            plan->as.select.limit = stmt->as.select.limit;
            plan->as.select.has_offset = stmt->as.select.has_offset;
            plan->as.select.offset = stmt->as.select.offset;

            if (stmt->as.select.item_count == 1 && stmt->as.select.items[0].expr->type == LB_EXPR_FUNC) {
                LB_BoundExpr *agg = bind_expr(&table->schema, stmt->as.select.items[0].expr, true, err);
                if (!agg || agg->type != LB_BEXPR_COUNT) {
                    bound_expr_free(agg);
                    lb_error_set(err, LB_ERR_UNSUPPORTED, "only COUNT() is supported as aggregate");
                    free_select_plan(&plan->as.select);
                    free(plan);
                    return LB_ERR_UNSUPPORTED;
                }
                plan->as.select.is_count = true;
                plan->as.select.count_star = agg->as.count.count_star;
                plan->as.select.count_col = agg->as.count.column_index;
                plan->as.select.projection_count = 1;
                plan->as.select.projections = (LB_BoundExpr **)calloc(1, sizeof(LB_BoundExpr *));
                plan->as.select.aliases = (char **)calloc(1, sizeof(char *));
                if (!plan->as.select.projections || !plan->as.select.aliases) {
                    bound_expr_free(agg);
                    lb_error_set(err, LB_ERR_OOM, "out of memory");
                    free_select_plan(&plan->as.select);
                    free(plan);
                    return LB_ERR_OOM;
                }
                if (stmt->as.select.items[0].alias) {
                    plan->as.select.aliases[0] = lb_strdup(stmt->as.select.items[0].alias, err);
                }
                bound_expr_free(agg);
                return (*out = plan), LB_OK;
            }

            for (uint32_t i = 0; i < stmt->as.select.item_count; ++i) {
                if (stmt->as.select.items[i].expr->type == LB_EXPR_FUNC) {
                    lb_error_set(err, LB_ERR_UNSUPPORTED, "aggregate functions require a single COUNT() item");
                    free_select_plan(&plan->as.select);
                    free(plan);
                    return LB_ERR_UNSUPPORTED;
                }
            }

            if (stmt->as.select.item_count == 1 &&
                stmt->as.select.items[0].expr->type == LB_EXPR_COLUMN &&
                strcmp(stmt->as.select.items[0].expr->as.column_name, "*") == 0) {
                plan->as.select.projection_count = table->schema.column_count;
                plan->as.select.projections = (LB_BoundExpr **)calloc(plan->as.select.projection_count, sizeof(LB_BoundExpr *));
                plan->as.select.aliases = (char **)calloc(plan->as.select.projection_count, sizeof(char *));
                if (!plan->as.select.projections || !plan->as.select.aliases) {
                    lb_error_set(err, LB_ERR_OOM, "out of memory");
                    free_select_plan(&plan->as.select);
                    free(plan);
                    return LB_ERR_OOM;
                }
                for (uint32_t i = 0; i < table->schema.column_count; ++i) {
                    LB_Expr fake_expr;
                    memset(&fake_expr, 0, sizeof(fake_expr));
                    fake_expr.type = LB_EXPR_COLUMN;
                    fake_expr.as.column_name = table->schema.columns[i].name;
                    plan->as.select.projections[i] = bind_expr(&table->schema, &fake_expr, true, err);
                    plan->as.select.aliases[i] = lb_strdup(table->schema.columns[i].name, err);
                }
                return (*out = plan), LB_OK;
            }

            plan->as.select.projection_count = stmt->as.select.item_count;
            plan->as.select.projections = (LB_BoundExpr **)calloc(plan->as.select.projection_count, sizeof(LB_BoundExpr *));
            plan->as.select.aliases = (char **)calloc(plan->as.select.projection_count, sizeof(char *));
            if (!plan->as.select.projections || !plan->as.select.aliases) {
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                free_select_plan(&plan->as.select);
                free(plan);
                return LB_ERR_OOM;
            }
            for (uint32_t i = 0; i < plan->as.select.projection_count; ++i) {
                plan->as.select.projections[i] = bind_expr(&table->schema, stmt->as.select.items[i].expr, true, err);
                if (!plan->as.select.projections[i]) {
                    free_select_plan(&plan->as.select);
                    free(plan);
                    return LB_ERR_TYPE;
                }
                if (stmt->as.select.items[i].alias) {
                    plan->as.select.aliases[i] = lb_strdup(stmt->as.select.items[i].alias, err);
                } else if (stmt->as.select.items[i].expr->type == LB_EXPR_COLUMN) {
                    plan->as.select.aliases[i] = lb_strdup(stmt->as.select.items[i].expr->as.column_name, err);
                } else {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "expr%u", i + 1);
                    plan->as.select.aliases[i] = lb_strdup(buf, err);
                }
            }
            break;
        }
        case LB_STMT_UPDATE: {
            plan->type = LB_PLAN_UPDATE;
            LB_Table *table = lb_db_find_table((LB_Database *)db, stmt->as.update.table_name);
            if (!table) {
                lb_error_set(err, LB_ERR_SCHEMA, "unknown table '%s'", stmt->as.update.table_name);
                free(plan);
                return LB_ERR_SCHEMA;
            }
            plan->as.update.table = table;
            if (stmt->as.update.where) {
                plan->as.update.where = bind_expr(&table->schema, stmt->as.update.where, true, err);
                if (!plan->as.update.where) {
                    free(plan);
                    return LB_ERR_TYPE;
                }
            }
            plan->as.update.assign_count = stmt->as.update.assignment_count;
            plan->as.update.assign_cols = (uint32_t *)calloc(plan->as.update.assign_count, sizeof(uint32_t));
            plan->as.update.assign_exprs = (LB_BoundExpr **)calloc(plan->as.update.assign_count, sizeof(LB_BoundExpr *));
            if (!plan->as.update.assign_cols || !plan->as.update.assign_exprs) {
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                free_update_plan(&plan->as.update);
                free(plan);
                return LB_ERR_OOM;
            }
            for (uint32_t i = 0; i < plan->as.update.assign_count; ++i) {
                int idx = lb_schema_find_col(&table->schema, stmt->as.update.assignments[i].name);
                if (idx < 0) {
                    lb_error_set(err, LB_ERR_SCHEMA, "unknown column '%s'", stmt->as.update.assignments[i].name);
                    free_update_plan(&plan->as.update);
                    free(plan);
                    return LB_ERR_SCHEMA;
                }
                plan->as.update.assign_cols[i] = (uint32_t)idx;
                plan->as.update.assign_exprs[i] = bind_expr(&table->schema, stmt->as.update.assignments[i].expr, true, err);
                if (!plan->as.update.assign_exprs[i]) {
                    free_update_plan(&plan->as.update);
                    free(plan);
                    return LB_ERR_TYPE;
                }
            }
            break;
        }
        case LB_STMT_DELETE: {
            plan->type = LB_PLAN_DELETE;
            LB_Table *table = lb_db_find_table((LB_Database *)db, stmt->as.delete_stmt.table_name);
            if (!table) {
                lb_error_set(err, LB_ERR_SCHEMA, "unknown table '%s'", stmt->as.delete_stmt.table_name);
                free(plan);
                return LB_ERR_SCHEMA;
            }
            plan->as.delete_stmt.table = table;
            if (stmt->as.delete_stmt.where) {
                plan->as.delete_stmt.where = bind_expr(&table->schema, stmt->as.delete_stmt.where, true, err);
                if (!plan->as.delete_stmt.where) {
                    free(plan);
                    return LB_ERR_TYPE;
                }
            }
            break;
        }
    }

    *out = plan;
    return LB_OK;
}

void lb_plan_free(LB_Plan *plan) {
    if (!plan) {
        return;
    }
    switch (plan->type) {
        case LB_PLAN_SELECT:
            free_select_plan(&plan->as.select);
            break;
        case LB_PLAN_INSERT:
            free_insert_plan(&plan->as.insert);
            break;
        case LB_PLAN_UPDATE:
            free_update_plan(&plan->as.update);
            break;
        case LB_PLAN_DELETE:
            bound_expr_free(plan->as.delete_stmt.where);
            break;
        case LB_PLAN_CREATE:
            free_create_plan(&plan->as.create);
            break;
    }
    free(plan);
}
