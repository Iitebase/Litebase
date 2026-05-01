#include "lb_db.h"
#include "lb_storage.h"
#include "lb_util.h"

#include <errno.h>

static char *lb_make_lock_path(const char *path, LB_Error *err) {
    size_t len = strlen(path);
    size_t total = len + 6;
    char *buf = (char *)malloc(total);
    if (!buf) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return NULL;
    }
    snprintf(buf, total, "%s.lock", path);
    return buf;
}

LB_Result lb_db_open(const char *path, bool create_if_missing, bool read_only, LB_Database **out, LB_Error *err) {
    if (!path || !out) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid arguments");
        return LB_ERR_INTERNAL;
    }

    LB_Database *db = (LB_Database *)calloc(1, sizeof(LB_Database));
    if (!db) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }

    db->path = lb_strdup(path, err);
    if (!db->path) {
        free(db);
        return LB_ERR_OOM;
    }

    db->read_only = read_only;
    db->dirty = false;

    if (!read_only) {
        db->lock_path = lb_make_lock_path(path, err);
        if (!db->lock_path) {
            lb_db_close(db);
            return LB_ERR_OOM;
        }

        FILE *lock = fopen(db->lock_path, "wx");
        if (!lock) {
            lb_error_set(err, LB_ERR_BUSY, "database is locked by another writer");
            free(db->lock_path);
            db->lock_path = NULL;
            lb_db_close(db);
            return LB_ERR_BUSY;
        }
        fclose(lock);
    }

    if (lb_file_exists(path)) {
        LB_Result res = lb_storage_load(db, err);
        if (res != LB_OK) {
            lb_db_close(db);
            return res;
        }
    } else if (create_if_missing) {
        db->table_count = 0;
        db->tables = NULL;
        if (!read_only) {
            LB_Result res = lb_storage_save(db, err);
            if (res != LB_OK) {
                lb_db_close(db);
                return res;
            }
        }
    } else {
        lb_error_set(err, LB_ERR_NOT_FOUND, "database file not found");
        lb_db_close(db);
        return LB_ERR_NOT_FOUND;
    }

    *out = db;
    return LB_OK;
}

void lb_table_free(LB_Table *table) {
    if (!table) {
        return;
    }
    for (uint64_t r = 0; r < table->row_count; ++r) {
        LB_Row *row = &table->rows[r];
        for (uint32_t c = 0; c < table->schema.column_count; ++c) {
            lb_value_free(&row->values[c]);
        }
        free(row->values);
    }
    free(table->rows);
    table->rows = NULL;
    table->row_count = 0;
    lb_schema_free(&table->schema);
}

void lb_db_close(LB_Database *db) {
    if (!db) {
        return;
    }
    if (db->dirty && !db->read_only) {
        LB_Error err;
        lb_error_clear(&err);
        lb_storage_save(db, &err);
    }

    for (uint32_t i = 0; i < db->table_count; ++i) {
        lb_table_free(&db->tables[i]);
    }
    free(db->tables);
    db->tables = NULL;
    db->table_count = 0;

    if (db->lock_path) {
        remove(db->lock_path);
        free(db->lock_path);
        db->lock_path = NULL;
    }

    free(db->path);
    db->path = NULL;
    free(db);
}

LB_Table *lb_db_find_table(LB_Database *db, const char *name) {
    if (!db || !name) {
        return NULL;
    }
    for (uint32_t i = 0; i < db->table_count; ++i) {
        if (lb_stricmp(db->tables[i].schema.name, name) == 0) {
            return &db->tables[i];
        }
    }
    return NULL;
}

const LB_Table *lb_db_find_table_const(const LB_Database *db, const char *name) {
    if (!db || !name) {
        return NULL;
    }
    for (uint32_t i = 0; i < db->table_count; ++i) {
        if (lb_stricmp(db->tables[i].schema.name, name) == 0) {
            return &db->tables[i];
        }
    }
    return NULL;
}

LB_Result lb_db_create_table(LB_Database *db, const LB_Schema *schema, LB_Error *err) {
    if (!db || !schema) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid arguments");
        return LB_ERR_INTERNAL;
    }
    if (db->read_only) {
        lb_error_set(err, LB_ERR_TXN, "database is read-only");
        return LB_ERR_TXN;
    }
    if (lb_db_find_table(db, schema->name)) {
        lb_error_set(err, LB_ERR_SCHEMA, "table already exists");
        return LB_ERR_SCHEMA;
    }

    LB_Table *new_tables = (LB_Table *)realloc(db->tables, sizeof(LB_Table) * (db->table_count + 1));
    if (!new_tables) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    db->tables = new_tables;

    LB_Table *table = &db->tables[db->table_count];
    memset(table, 0, sizeof(LB_Table));

    LB_Result res = lb_schema_init(&table->schema, schema->name, schema->column_count, err);
    if (res != LB_OK) {
        return res;
    }
    for (uint32_t i = 0; i < schema->column_count; ++i) {
        table->schema.columns[i].type = schema->columns[i].type;
        table->schema.columns[i].name = lb_strdup(schema->columns[i].name, err);
        if (!table->schema.columns[i].name) {
            lb_table_free(table);
            return LB_ERR_OOM;
        }
    }

    table->row_count = 0;
    table->rows = NULL;

    db->table_count += 1;
    db->dirty = true;
    return LB_OK;
}

LB_Result lb_table_append_row(LB_Table *table, const LB_Value *values, uint32_t value_count, LB_Error *err) {
    if (!table || !values || value_count != table->schema.column_count) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid row arguments");
        return LB_ERR_INTERNAL;
    }

    LB_Row *new_rows = (LB_Row *)realloc(table->rows, sizeof(LB_Row) * (table->row_count + 1));
    if (!new_rows) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    table->rows = new_rows;

    LB_Row *row = &table->rows[table->row_count];
    row->values = (LB_Value *)calloc(value_count, sizeof(LB_Value));
    if (!row->values) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }

    for (uint32_t i = 0; i < value_count; ++i) {
        if (!lb_value_copy(&values[i], &row->values[i], err)) {
            for (uint32_t j = 0; j < i; ++j) {
                lb_value_free(&row->values[j]);
            }
            free(row->values);
            row->values = NULL;
            return LB_ERR_OOM;
        }
    }

    table->row_count += 1;
    return LB_OK;
}

LB_Result lb_table_delete_at(LB_Table *table, uint64_t index, LB_Error *err) {
    if (!table || index >= table->row_count) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid row index");
        return LB_ERR_INTERNAL;
    }

    LB_Row *row = &table->rows[index];
    for (uint32_t i = 0; i < table->schema.column_count; ++i) {
        lb_value_free(&row->values[i]);
    }
    free(row->values);
    row->values = NULL;

    if (index < table->row_count - 1) {
        memmove(&table->rows[index], &table->rows[index + 1], sizeof(LB_Row) * (table->row_count - index - 1));
    }
    table->row_count -= 1;

    if (table->row_count == 0) {
        free(table->rows);
        table->rows = NULL;
        return LB_OK;
    }

    LB_Row *new_rows = (LB_Row *)realloc(table->rows, sizeof(LB_Row) * table->row_count);
    if (new_rows) {
        table->rows = new_rows;
    }
    return LB_OK;
}
