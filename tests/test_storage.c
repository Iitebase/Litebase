#include "test_util.h"
#include "lb_db.h"
#include "lb_storage.h"
#include "lb_util.h"

static void remove_file(const char *path) {
    if (path) {
        remove(path);
    }
}

void test_storage(void) {
    const char *path = "test_storage.db";
    remove_file(path);
    remove_file("test_storage.db.lock");

    LB_Error err;
    lb_error_clear(&err);

    LB_Database *db = NULL;
    LB_Result res = lb_db_open(path, true, false, &db, &err);
    ASSERT(res == LB_OK);

    LB_Schema schema;
    res = lb_schema_init(&schema, "people", 2, &err);
    ASSERT(res == LB_OK);
    schema.columns[0].name = lb_strdup("id", &err);
    schema.columns[0].type = LB_TYPE_INT;
    schema.columns[1].name = lb_strdup("name", &err);
    schema.columns[1].type = LB_TYPE_TEXT;

    res = lb_db_create_table(db, &schema, &err);
    ASSERT(res == LB_OK);

    LB_Value row[2];
    row[0] = lb_value_int(1);
    row[1] = lb_value_text("Ada", 3, &err);
    res = lb_table_append_row(&db->tables[0], row, 2, &err);
    ASSERT(res == LB_OK);
    lb_value_free(&row[0]);
    lb_value_free(&row[1]);

    res = lb_storage_save(db, &err);
    ASSERT(res == LB_OK);
    lb_db_close(db);

    res = lb_db_open(path, false, false, &db, &err);
    ASSERT(res == LB_OK);
    ASSERT(db->table_count == 1);
    ASSERT(db->tables[0].row_count == 1);
    ASSERT(db->tables[0].rows[0].values[0].as.i == 1);
    ASSERT(db->tables[0].rows[0].values[1].type == LB_TYPE_TEXT);
    lb_db_close(db);

    lb_schema_free(&schema);
    remove_file(path);
    remove_file("test_storage.db.lock");
}
