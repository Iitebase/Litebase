#ifndef LB_DB_H
#define LB_DB_H

#include "lb_schema.h"

typedef struct {
    LB_Value *values;
} LB_Row;

typedef struct {
    LB_Schema schema;
    uint64_t row_count;
    LB_Row *rows;
} LB_Table;

typedef struct {
    char *path;
    uint32_t table_count;
    LB_Table *tables;
    bool dirty;
    bool read_only;
    char *lock_path;
} LB_Database;

LB_Result lb_db_open(const char *path, bool create_if_missing, bool read_only, LB_Database **out, LB_Error *err);
void lb_db_close(LB_Database *db);

LB_Table *lb_db_find_table(LB_Database *db, const char *name);
const LB_Table *lb_db_find_table_const(const LB_Database *db, const char *name);

LB_Result lb_db_create_table(LB_Database *db, const LB_Schema *schema, LB_Error *err);
LB_Result lb_table_append_row(LB_Table *table, const LB_Value *values, uint32_t value_count, LB_Error *err);
LB_Result lb_table_delete_at(LB_Table *table, uint64_t index, LB_Error *err);
void lb_table_free(LB_Table *table);

#endif
