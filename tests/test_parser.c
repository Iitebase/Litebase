#include "test_util.h"
#include "lb_parser.h"

void test_parser(void) {
    LB_Error err;
    lb_error_clear(&err);

    LB_Statement *stmt = NULL;
    LB_Result res = lb_parse_sql("CREATE TABLE users (id INT, name TEXT)", &stmt, &err);
    ASSERT(res == LB_OK);
    ASSERT(stmt->type == LB_STMT_CREATE_TABLE);
    ASSERT(stmt->as.create_table.column_count == 2);
    lb_statement_free(stmt);

    res = lb_parse_sql("SELECT id, name FROM users WHERE id > 1 ORDER BY id LIMIT 5", &stmt, &err);
    ASSERT(res == LB_OK);
    ASSERT(stmt->type == LB_STMT_SELECT);
    ASSERT(stmt->as.select.item_count == 2);
    lb_statement_free(stmt);
}
