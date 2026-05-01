#ifndef LB_SCHEMA_H
#define LB_SCHEMA_H

#include "lb_value.h"

typedef struct {
    char *name;
    LB_Type type;
} LB_Column;

typedef struct {
    char *name;
    uint32_t column_count;
    LB_Column *columns;
} LB_Schema;

LB_Result lb_schema_init(LB_Schema *schema, const char *name, uint32_t column_count, LB_Error *err);
void lb_schema_free(LB_Schema *schema);
int lb_schema_find_col(const LB_Schema *schema, const char *name);

#endif
