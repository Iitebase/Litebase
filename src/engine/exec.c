#include "lb_exec.h"
#include "expr.h"
#include "lb_storage.h"
#include "lb_util.h"

#include <inttypes.h>

typedef struct {
    LB_Value *values;
    uint32_t value_count;
    bool owns_values;
} LB_ExecRow;

static void exec_row_free(LB_ExecRow *row) {
    if (!row || !row->owns_values) {
        return;
    }
    for (uint32_t i = 0; i < row->value_count; ++i) {
        lb_value_free(&row->values[i]);
    }
    free(row->values);
    row->values = NULL;
    row->value_count = 0;
    row->owns_values = false;
}

typedef struct ExecNode ExecNode;

typedef bool (*ExecOpenFn)(ExecNode *node, LB_Error *err);
typedef bool (*ExecNextFn)(ExecNode *node, LB_ExecRow *row, LB_Error *err);
typedef void (*ExecCloseFn)(ExecNode *node);

struct ExecNode {
    ExecOpenFn open;
    ExecNextFn next;
    ExecCloseFn close;
    void *state;
    ExecNode *child;
};

typedef struct {
    const LB_Table *table;
    uint64_t index;
} SeqScanState;

static bool seqscan_open(ExecNode *node, LB_Error *err) {
    LB_UNUSED(err);
    SeqScanState *state = (SeqScanState *)node->state;
    state->index = 0;
    return true;
}

static bool seqscan_next(ExecNode *node, LB_ExecRow *row, LB_Error *err) {
    LB_UNUSED(err);
    SeqScanState *state = (SeqScanState *)node->state;
    if (state->index >= state->table->row_count) {
        return false;
    }
    row->values = state->table->rows[state->index].values;
    row->value_count = state->table->schema.column_count;
    row->owns_values = false;
    state->index += 1;
    return true;
}

static void seqscan_close(ExecNode *node) {
    LB_UNUSED(node);
}

typedef struct {
    ExecNode *child;
    LB_BoundExpr *predicate;
    uint32_t column_count;
} FilterState;

static bool filter_open(ExecNode *node, LB_Error *err) {
    FilterState *state = (FilterState *)node->state;
    return state->child->open(state->child, err);
}

static bool filter_next(ExecNode *node, LB_ExecRow *row, LB_Error *err) {
    FilterState *state = (FilterState *)node->state;
    LB_ExecRow child_row;
    memset(&child_row, 0, sizeof(child_row));

    while (state->child->next(state->child, &child_row, err)) {
        LB_Value result = lb_value_null();
        LB_Result res = lb_eval_expr(state->predicate, (LB_Row *)&(LB_Row){.values = child_row.values}, state->column_count, &result, err);
        if (res != LB_OK) {
            exec_row_free(&child_row);
            return false;
        }
        LB_Truth truth = lb_truth_from_value(&result, err);
        lb_value_free(&result);
        if (err && err->code != LB_OK) {
            exec_row_free(&child_row);
            return false;
        }
        if (truth == LB_TRUTH_TRUE) {
            *row = child_row;
            return true;
        }
        exec_row_free(&child_row);
    }
    return false;
}

static void filter_close(ExecNode *node) {
    FilterState *state = (FilterState *)node->state;
    state->child->close(state->child);
}

typedef struct {
    ExecNode *child;
    LB_BoundExpr **exprs;
    uint32_t expr_count;
    uint32_t input_count;
} ProjectState;

static bool project_open(ExecNode *node, LB_Error *err) {
    ProjectState *state = (ProjectState *)node->state;
    return state->child->open(state->child, err);
}

static bool project_next(ExecNode *node, LB_ExecRow *row, LB_Error *err) {
    ProjectState *state = (ProjectState *)node->state;
    LB_ExecRow child_row;
    memset(&child_row, 0, sizeof(child_row));

    if (!state->child->next(state->child, &child_row, err)) {
        return false;
    }

    row->values = (LB_Value *)calloc(state->expr_count, sizeof(LB_Value));
    if (!row->values) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        exec_row_free(&child_row);
        return false;
    }
    row->value_count = state->expr_count;
    row->owns_values = true;

    for (uint32_t i = 0; i < state->expr_count; ++i) {
        LB_Result res = lb_eval_expr(state->exprs[i], (LB_Row *)&(LB_Row){.values = child_row.values}, state->input_count, &row->values[i], err);
        if (res != LB_OK) {
            exec_row_free(&child_row);
            exec_row_free(row);
            return false;
        }
    }

    exec_row_free(&child_row);
    return true;
}

static void project_close(ExecNode *node) {
    ProjectState *state = (ProjectState *)node->state;
    state->child->close(state->child);
}

typedef struct {
    ExecNode *child;
    uint32_t order_col;
    bool desc;
    uint64_t index;
    LB_ExecRow *rows;
    uint64_t row_count;
    uint32_t column_count;
    bool prepared;
} SortState;

static SortState *g_sort_state = NULL;

static int compare_rows(const void *a, const void *b) {
    const SortState *state = g_sort_state;
    const LB_ExecRow *ra = (const LB_ExecRow *)a;
    const LB_ExecRow *rb = (const LB_ExecRow *)b;
    const LB_Value *va = &ra->values[state->order_col];
    const LB_Value *vb = &rb->values[state->order_col];

    bool a_null = (va->type == LB_TYPE_NULL);
    bool b_null = (vb->type == LB_TYPE_NULL);
    if (a_null && b_null) {
        return 0;
    }
    if (a_null) {
        return state->desc ? -1 : 1;
    }
    if (b_null) {
        return state->desc ? 1 : -1;
    }

    bool is_null = false;
    LB_Error err;
    lb_error_clear(&err);
    int cmp = lb_value_compare(va, vb, &is_null, &err);
    return state->desc ? -cmp : cmp;
}

static bool sort_open(ExecNode *node, LB_Error *err) {
    SortState *state = (SortState *)node->state;
    if (!state->child->open(state->child, err)) {
        return false;
    }

    state->row_count = 0;
    state->rows = NULL;

    LB_ExecRow row;
    memset(&row, 0, sizeof(row));
    while (state->child->next(state->child, &row, err)) {
        LB_ExecRow *new_rows = (LB_ExecRow *)realloc(state->rows, sizeof(LB_ExecRow) * (state->row_count + 1));
        if (!new_rows) {
            exec_row_free(&row);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return false;
        }
        state->rows = new_rows;
        state->rows[state->row_count] = row;
        state->row_count += 1;
        memset(&row, 0, sizeof(row));
    }

    if (state->row_count > 1) {
        g_sort_state = state;
        qsort(state->rows, (size_t)state->row_count, sizeof(LB_ExecRow), compare_rows);
        g_sort_state = NULL;
    }

    state->index = 0;
    state->prepared = true;
    return true;
}

static bool sort_next(ExecNode *node, LB_ExecRow *row, LB_Error *err) {
    LB_UNUSED(err);
    SortState *state = (SortState *)node->state;
    if (state->index >= state->row_count) {
        return false;
    }
    *row = state->rows[state->index++];
    return true;
}

static void sort_close(ExecNode *node) {
    SortState *state = (SortState *)node->state;
    if (state->rows) {
        for (uint64_t i = 0; i < state->row_count; ++i) {
            exec_row_free(&state->rows[i]);
        }
        free(state->rows);
    }
    state->rows = NULL;
    state->row_count = 0;
    state->child->close(state->child);
}

typedef struct {
    ExecNode *child;
    uint64_t limit;
    uint64_t offset;
    bool has_limit;
    uint64_t seen;
    uint64_t emitted;
} LimitState;

static bool limit_open(ExecNode *node, LB_Error *err) {
    LimitState *state = (LimitState *)node->state;
    state->seen = 0;
    state->emitted = 0;
    return state->child->open(state->child, err);
}

static bool limit_next(ExecNode *node, LB_ExecRow *row, LB_Error *err) {
    LimitState *state = (LimitState *)node->state;
    LB_ExecRow child_row;
    memset(&child_row, 0, sizeof(child_row));

    while (state->child->next(state->child, &child_row, err)) {
        if (state->seen < state->offset) {
            state->seen += 1;
            exec_row_free(&child_row);
            continue;
        }
        if (state->has_limit && state->emitted >= state->limit) {
            exec_row_free(&child_row);
            return false;
        }
        state->seen += 1;
        state->emitted += 1;
        *row = child_row;
        return true;
    }
    return false;
}

static void limit_close(ExecNode *node) {
    LimitState *state = (LimitState *)node->state;
    state->child->close(state->child);
}

typedef struct {
    ExecNode *child;
    bool done;
    bool count_star;
    uint32_t count_col;
    uint32_t input_count;
} AggState;

static bool agg_open(ExecNode *node, LB_Error *err) {
    AggState *state = (AggState *)node->state;
    state->done = false;
    return state->child->open(state->child, err);
}

static bool agg_next(ExecNode *node, LB_ExecRow *row, LB_Error *err) {
    AggState *state = (AggState *)node->state;
    if (state->done) {
        return false;
    }

    uint64_t count = 0;
    LB_ExecRow child_row;
    memset(&child_row, 0, sizeof(child_row));
    while (state->child->next(state->child, &child_row, err)) {
        if (state->count_star) {
            count += 1;
        } else {
            if (child_row.values[state->count_col].type != LB_TYPE_NULL) {
                count += 1;
            }
        }
        exec_row_free(&child_row);
    }

    row->values = (LB_Value *)calloc(1, sizeof(LB_Value));
    if (!row->values) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return false;
    }
    row->values[0] = lb_value_int((int64_t)count);
    row->value_count = 1;
    row->owns_values = true;
    state->done = true;
    return true;
}

static void agg_close(ExecNode *node) {
    AggState *state = (AggState *)node->state;
    state->child->close(state->child);
}

static ExecNode *make_seqscan(const LB_Table *table) {
    ExecNode *node = (ExecNode *)calloc(1, sizeof(ExecNode));
    SeqScanState *state = (SeqScanState *)calloc(1, sizeof(SeqScanState));
    if (!node || !state) {
        free(node);
        free(state);
        return NULL;
    }
    state->table = table;
    node->state = state;
    node->open = seqscan_open;
    node->next = seqscan_next;
    node->close = seqscan_close;
    node->child = NULL;
    return node;
}

static ExecNode *make_filter(ExecNode *child, LB_BoundExpr *predicate, uint32_t column_count) {
    ExecNode *node = (ExecNode *)calloc(1, sizeof(ExecNode));
    FilterState *state = (FilterState *)calloc(1, sizeof(FilterState));
    if (!node || !state) {
        free(node);
        free(state);
        return NULL;
    }
    state->child = child;
    state->predicate = predicate;
    state->column_count = column_count;
    node->state = state;
    node->open = filter_open;
    node->next = filter_next;
    node->close = filter_close;
    node->child = child;
    return node;
}

static ExecNode *make_project(ExecNode *child, LB_BoundExpr **exprs, uint32_t expr_count, uint32_t input_count) {
    ExecNode *node = (ExecNode *)calloc(1, sizeof(ExecNode));
    ProjectState *state = (ProjectState *)calloc(1, sizeof(ProjectState));
    if (!node || !state) {
        free(node);
        free(state);
        return NULL;
    }
    state->child = child;
    state->exprs = exprs;
    state->expr_count = expr_count;
    state->input_count = input_count;
    node->state = state;
    node->open = project_open;
    node->next = project_next;
    node->close = project_close;
    node->child = child;
    return node;
}

static ExecNode *make_sort(ExecNode *child, uint32_t order_col, bool desc, uint32_t column_count) {
    ExecNode *node = (ExecNode *)calloc(1, sizeof(ExecNode));
    SortState *state = (SortState *)calloc(1, sizeof(SortState));
    if (!node || !state) {
        free(node);
        free(state);
        return NULL;
    }
    state->child = child;
    state->order_col = order_col;
    state->desc = desc;
    state->column_count = column_count;
    node->state = state;
    node->open = sort_open;
    node->next = sort_next;
    node->close = sort_close;
    node->child = child;
    return node;
}

static ExecNode *make_limit(ExecNode *child, uint64_t limit, bool has_limit, uint64_t offset) {
    ExecNode *node = (ExecNode *)calloc(1, sizeof(ExecNode));
    LimitState *state = (LimitState *)calloc(1, sizeof(LimitState));
    if (!node || !state) {
        free(node);
        free(state);
        return NULL;
    }
    state->child = child;
    state->limit = limit;
    state->offset = offset;
    state->has_limit = has_limit;
    node->state = state;
    node->open = limit_open;
    node->next = limit_next;
    node->close = limit_close;
    node->child = child;
    return node;
}

static ExecNode *make_aggregate(ExecNode *child, bool count_star, uint32_t count_col, uint32_t input_count) {
    ExecNode *node = (ExecNode *)calloc(1, sizeof(ExecNode));
    AggState *state = (AggState *)calloc(1, sizeof(AggState));
    if (!node || !state) {
        free(node);
        free(state);
        return NULL;
    }
    state->child = child;
    state->count_star = count_star;
    state->count_col = count_col;
    state->input_count = input_count;
    node->state = state;
    node->open = agg_open;
    node->next = agg_next;
    node->close = agg_close;
    node->child = child;
    return node;
}

static void free_pipeline(ExecNode *node) {
    if (!node) {
        return;
    }
    if (node->child) {
        free_pipeline(node->child);
    }
    if (node->state) {
        free(node->state);
    }
    free(node);
}

static LB_Result collect_results(ExecNode *node, LB_ResultSet **out, char **names, uint32_t name_count, LB_Error *err) {
    if (err) {
        lb_error_clear(err);
    }
    if (!node->open(node, err)) {
        return LB_ERR_INTERNAL;
    }

    LB_ResultSet *rs = (LB_ResultSet *)calloc(1, sizeof(LB_ResultSet));
    if (!rs) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    rs->column_count = name_count;
    rs->column_names = names;
    rs->rows = NULL;
    rs->row_count = 0;

    LB_ExecRow row;
    memset(&row, 0, sizeof(row));
    while (node->next(node, &row, err)) {
        LB_Row *new_rows = (LB_Row *)realloc(rs->rows, sizeof(LB_Row) * (rs->row_count + 1));
        if (!new_rows) {
            exec_row_free(&row);
            lb_result_set_free(rs);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            node->close(node);
            return LB_ERR_OOM;
        }
        rs->rows = new_rows;

        LB_Row *dst = &rs->rows[rs->row_count];
        dst->values = (LB_Value *)calloc(row.value_count, sizeof(LB_Value));
        if (!dst->values) {
            exec_row_free(&row);
            lb_result_set_free(rs);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            node->close(node);
            return LB_ERR_OOM;
        }
        for (uint32_t i = 0; i < row.value_count; ++i) {
            if (!lb_value_copy(&row.values[i], &dst->values[i], err)) {
                exec_row_free(&row);
                lb_result_set_free(rs);
                node->close(node);
                return LB_ERR_OOM;
            }
        }
        rs->row_count += 1;
        exec_row_free(&row);
    }

    if (err && err->code != LB_OK) {
        lb_result_set_free(rs);
        node->close(node);
        return err->code;
    }

    node->close(node);
    *out = rs;
    return LB_OK;
}

static LB_Result exec_select(const LB_SelectPlan *plan, LB_ResultSet **out, LB_Error *err) {
    ExecNode *pipeline = make_seqscan(plan->table);
    if (!pipeline) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }

    if (plan->where) {
        ExecNode *filter = make_filter(pipeline, plan->where, plan->table->schema.column_count);
        if (!filter) {
            free_pipeline(pipeline);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return LB_ERR_OOM;
        }
        pipeline = filter;
    }

    if (plan->is_count) {
        ExecNode *agg = make_aggregate(pipeline, plan->count_star, plan->count_col, plan->table->schema.column_count);
        if (!agg) {
            free_pipeline(pipeline);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return LB_ERR_OOM;
        }
        pipeline = agg;

        char **names = (char **)calloc(1, sizeof(char *));
        if (!names) {
            free_pipeline(pipeline);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return LB_ERR_OOM;
        }
        const char *count_name = (plan->aliases && plan->aliases[0]) ? plan->aliases[0] : "count";
        names[0] = lb_strdup(count_name, err);
        if (!names[0]) {
            free(names);
            free_pipeline(pipeline);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return LB_ERR_OOM;
        }
        LB_Result res = collect_results(pipeline, out, names, 1, err);
        free_pipeline(pipeline);
        return res;
    }

    if (plan->has_order) {
        ExecNode *sort = make_sort(pipeline, plan->order_col, plan->order_desc, plan->table->schema.column_count);
        if (!sort) {
            free_pipeline(pipeline);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return LB_ERR_OOM;
        }
        pipeline = sort;
    }

    ExecNode *project = make_project(pipeline, plan->projections, plan->projection_count, plan->table->schema.column_count);
    if (!project) {
        free_pipeline(pipeline);
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    pipeline = project;

    if (plan->has_limit || plan->has_offset) {
        ExecNode *limit = make_limit(pipeline, plan->limit, plan->has_limit, plan->offset);
        if (!limit) {
            free_pipeline(pipeline);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return LB_ERR_OOM;
        }
        pipeline = limit;
    }

    char **names = (char **)calloc(plan->projection_count, sizeof(char *));
    if (!names) {
        free_pipeline(pipeline);
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    for (uint32_t i = 0; i < plan->projection_count; ++i) {
        names[i] = lb_strdup(plan->aliases[i], err);
        if (!names[i]) {
            for (uint32_t j = 0; j < i; ++j) {
                free(names[j]);
            }
            free(names);
            free_pipeline(pipeline);
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return LB_ERR_OOM;
        }
    }

    LB_Result res = collect_results(pipeline, out, names, plan->projection_count, err);
    free_pipeline(pipeline);
    return res;
}

static LB_Result exec_insert(const LB_InsertPlan *plan, LB_Database *db, LB_Error *err) {
    if (db->read_only) {
        lb_error_set(err, LB_ERR_TXN, "database is read-only");
        return LB_ERR_TXN;
    }

    uint32_t col_count = plan->table->schema.column_count;
    LB_Value *row_values = (LB_Value *)calloc(col_count, sizeof(LB_Value));
    if (!row_values) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    for (uint32_t i = 0; i < col_count; ++i) {
        row_values[i] = lb_value_null();
    }

    for (uint32_t i = 0; i < plan->value_count; ++i) {
        uint32_t col = plan->column_map[i];
        LB_Value v = lb_value_null();
        LB_Result res = lb_eval_expr(plan->values[i], NULL, 0, &v, err);
        if (res != LB_OK) {
            for (uint32_t j = 0; j < col_count; ++j) {
                lb_value_free(&row_values[j]);
            }
            free(row_values);
            return res;
        }
        res = lb_convert_value(&v, plan->table->schema.columns[col].type, err);
        if (res != LB_OK) {
            lb_value_free(&v);
            for (uint32_t j = 0; j < col_count; ++j) {
                lb_value_free(&row_values[j]);
            }
            free(row_values);
            return res;
        }
        lb_value_free(&row_values[col]);
        row_values[col] = v;
    }

    LB_Result res = lb_table_append_row(plan->table, row_values, col_count, err);
    for (uint32_t i = 0; i < col_count; ++i) {
        lb_value_free(&row_values[i]);
    }
    free(row_values);

    if (res != LB_OK) {
        return res;
    }

    db->dirty = true;
    return lb_storage_save(db, err);
}

static LB_Result exec_update(const LB_UpdatePlan *plan, LB_Database *db, LB_Error *err) {
    if (db->read_only) {
        lb_error_set(err, LB_ERR_TXN, "database is read-only");
        return LB_ERR_TXN;
    }

    uint64_t updated = 0;
    for (uint64_t r = 0; r < plan->table->row_count; ++r) {
        LB_Row *row = &plan->table->rows[r];
        bool match = true;
        if (plan->where) {
            LB_Value predicate = lb_value_null();
            LB_Result res = lb_eval_expr(plan->where, row, plan->table->schema.column_count, &predicate, err);
            if (res != LB_OK) {
                lb_value_free(&predicate);
                return res;
            }
            LB_Truth truth = lb_truth_from_value(&predicate, err);
            lb_value_free(&predicate);
            if (err && err->code != LB_OK) {
                return err->code;
            }
            match = (truth == LB_TRUTH_TRUE);
        }
        if (!match) {
            continue;
        }

        for (uint32_t i = 0; i < plan->assign_count; ++i) {
            uint32_t col = plan->assign_cols[i];
            LB_Value value = lb_value_null();
            LB_Result res = lb_eval_expr(plan->assign_exprs[i], row, plan->table->schema.column_count, &value, err);
            if (res != LB_OK) {
                lb_value_free(&value);
                return res;
            }
            res = lb_convert_value(&value, plan->table->schema.columns[col].type, err);
            if (res != LB_OK) {
                lb_value_free(&value);
                return res;
            }
            lb_value_free(&row->values[col]);
            row->values[col] = value;
        }
        updated += 1;
    }

    if (updated == 0) {
        return LB_OK;
    }

    db->dirty = true;
    return lb_storage_save(db, err);
}

static LB_Result exec_delete(const LB_DeletePlan *plan, LB_Database *db, LB_Error *err) {
    if (db->read_only) {
        lb_error_set(err, LB_ERR_TXN, "database is read-only");
        return LB_ERR_TXN;
    }

    uint64_t *indexes = NULL;
    uint64_t count = 0;

    for (uint64_t r = 0; r < plan->table->row_count; ++r) {
        LB_Row *row = &plan->table->rows[r];
        bool match = true;
        if (plan->where) {
            LB_Value predicate = lb_value_null();
            LB_Result res = lb_eval_expr(plan->where, row, plan->table->schema.column_count, &predicate, err);
            if (res != LB_OK) {
                lb_value_free(&predicate);
                free(indexes);
                return res;
            }
            LB_Truth truth = lb_truth_from_value(&predicate, err);
            lb_value_free(&predicate);
            if (err && err->code != LB_OK) {
                free(indexes);
                return err->code;
            }
            match = (truth == LB_TRUTH_TRUE);
        }
        if (!match) {
            continue;
        }

        uint64_t *new_idx = (uint64_t *)realloc(indexes, sizeof(uint64_t) * (count + 1));
        if (!new_idx) {
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            free(indexes);
            return LB_ERR_OOM;
        }
        indexes = new_idx;
        indexes[count++] = r;
    }

    if (count == 0) {
        free(indexes);
        return LB_OK;
    }

    for (uint64_t i = 0; i < count; ++i) {
        uint64_t idx = indexes[count - 1 - i];
        LB_Result res = lb_table_delete_at(plan->table, idx, err);
        if (res != LB_OK) {
            free(indexes);
            return res;
        }
    }
    free(indexes);

    db->dirty = true;
    return lb_storage_save(db, err);
}

LB_Result lb_exec(const LB_Plan *plan, LB_Database *db, LB_ResultSet **out, LB_Error *err) {
    if (!plan || !db) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid arguments");
        return LB_ERR_INTERNAL;
    }
    if (err) {
        lb_error_clear(err);
    }
    if (out) {
        *out = NULL;
    }

    switch (plan->type) {
        case LB_PLAN_CREATE: {
            LB_Result res = lb_db_create_table(db, &plan->as.create.schema, err);
            if (res != LB_OK) {
                return res;
            }
            return lb_storage_save(db, err);
        }
        case LB_PLAN_INSERT:
            return exec_insert(&plan->as.insert, db, err);
        case LB_PLAN_SELECT:
            return exec_select(&plan->as.select, out, err);
        case LB_PLAN_UPDATE:
            return exec_update(&plan->as.update, db, err);
        case LB_PLAN_DELETE:
            return exec_delete(&plan->as.delete_stmt, db, err);
    }

    lb_error_set(err, LB_ERR_INTERNAL, "unknown plan type");
    return LB_ERR_INTERNAL;
}

void lb_result_set_free(LB_ResultSet *rs) {
    if (!rs) {
        return;
    }
    if (rs->column_names) {
        for (uint32_t i = 0; i < rs->column_count; ++i) {
            free(rs->column_names[i]);
        }
        free(rs->column_names);
    }
    if (rs->rows) {
        for (uint64_t r = 0; r < rs->row_count; ++r) {
            for (uint32_t c = 0; c < rs->column_count; ++c) {
                lb_value_free(&rs->rows[r].values[c]);
            }
            free(rs->rows[r].values);
        }
        free(rs->rows);
    }
    free(rs);
}
