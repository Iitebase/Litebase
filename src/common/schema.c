#include "lb_schema.h"
#include "lb_util.h"

LB_Result lb_schema_init(LB_Schema *schema, const char *name, uint32_t column_count, LB_Error *err) {
    if (!schema) {
        lb_error_set(err, LB_ERR_INTERNAL, "schema is NULL");
        return LB_ERR_INTERNAL;
    }
    schema->name = NULL;
    schema->columns = NULL;
    schema->column_count = 0;

    schema->name = lb_strdup(name, err);
    if (!schema->name) {
        return LB_ERR_OOM;
    }

    if (column_count == 0) {
        lb_error_set(err, LB_ERR_SCHEMA, "schema must have at least one column");
        free(schema->name);
        schema->name = NULL;
        return LB_ERR_SCHEMA;
    }

    schema->columns = (LB_Column *)calloc(column_count, sizeof(LB_Column));
    if (!schema->columns) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    schema->column_count = column_count;
    return LB_OK;
}

void lb_schema_free(LB_Schema *schema) {
    if (!schema) {
        return;
    }
    if (schema->columns) {
        for (uint32_t i = 0; i < schema->column_count; ++i) {
            free(schema->columns[i].name);
            schema->columns[i].name = NULL;
        }
        free(schema->columns);
        schema->columns = NULL;
    }
    free(schema->name);
    schema->name = NULL;
    schema->column_count = 0;
}

int lb_schema_find_col(const LB_Schema *schema, const char *name) {
    if (!schema || !name) {
        return -1;
    }
    for (uint32_t i = 0; i < schema->column_count; ++i) {
        if (lb_stricmp(schema->columns[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}
