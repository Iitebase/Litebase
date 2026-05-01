#include "test_util.h"
#include "lb_db.h"
#include "lb_exec.h"
#include "lb_parser.h"
#include "lb_planner.h"

static void run_sql(LB_Database *db, const char *sql) {
    LB_Error err;
    lb_error_clear(&err);

    LB_Statement *stmt = NULL;
    LB_Result res = lb_parse_sql(sql, &stmt, &err);
    ASSERT(res == LB_OK);

    LB_Plan *plan = NULL;
    res = lb_plan(db, stmt, &plan, &err);
    ASSERT(res == LB_OK);

    LB_ResultSet *rs = NULL;
    res = lb_exec(plan, db, &rs, &err);
    ASSERT(res == LB_OK);

    lb_result_set_free(rs);
    lb_plan_free(plan);
    lb_statement_free(stmt);
}

void test_exec(void) {
    const char *path = "test_exec.db";
    remove(path);
    remove("test_exec.db.lock");

    LB_Error err;
    lb_error_clear(&err);

    LB_Database *db = NULL;
    LB_Result res = lb_db_open(path, true, false, &db, &err);
    ASSERT(res == LB_OK);

    run_sql(db, "CREATE TABLE items (id INT, value INT)");
    run_sql(db, "INSERT INTO items (id, value) VALUES (1, 10)");
    run_sql(db, "INSERT INTO items (id, value) VALUES (2, 20)");

    LB_Statement *stmt = NULL;
    res = lb_parse_sql("SELECT id FROM items WHERE value > 10 ORDER BY id", &stmt, &err);
    ASSERT(res == LB_OK);

    LB_Plan *plan = NULL;
    res = lb_plan(db, stmt, &plan, &err);
    ASSERT(res == LB_OK);

    LB_ResultSet *rs = NULL;
    res = lb_exec(plan, db, &rs, &err);
    ASSERT(res == LB_OK);
    ASSERT(rs->row_count == 1);
    ASSERT(rs->rows[0].values[0].as.i == 2);

    lb_result_set_free(rs);
    lb_plan_free(plan);
    lb_statement_free(stmt);

    res = lb_parse_sql("SELECT COUNT(*) FROM items WHERE value > 0", &stmt, &err);
    ASSERT(res == LB_OK);
    res = lb_plan(db, stmt, &plan, &err);
    ASSERT(res == LB_OK);
    rs = NULL;
    res = lb_exec(plan, db, &rs, &err);
    ASSERT(res == LB_OK);
    ASSERT(rs->row_count == 1);
    ASSERT(rs->rows[0].values[0].as.i == 2);

    lb_result_set_free(rs);
    lb_plan_free(plan);
    lb_statement_free(stmt);

    lb_db_close(db);
    remove(path);
    remove("test_exec.db.lock");
}
