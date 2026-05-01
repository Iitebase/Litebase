#include "lb_db.h"
#include "lb_exec.h"
#include "lb_parser.h"
#include "lb_planner.h"
#include "lb_storage.h"
#include "lb_util.h"

#include <ctype.h>
#include <inttypes.h>

static void print_error(const LB_Error *err) {
    if (!err) {
        return;
    }
    fprintf(stderr, "error: %s\n", err->message[0] ? err->message : "unknown error");
}

static bool is_only_whitespace(const char *s) {
    if (!s) {
        return true;
    }
    while (*s) {
        if (!isspace((unsigned char)*s)) {
            return false;
        }
        ++s;
    }
    return true;
}

static char *read_statement(void) {
    char line[1024];
    char *buf = NULL;
    size_t len = 0;
    bool in_string = false;

    for (;;) {
        printf("litebase> ");
        if (!fgets(line, sizeof(line), stdin)) {
            break;
        }

        size_t line_len = strlen(line);
        char *new_buf = (char *)realloc(buf, len + line_len + 1);
        if (!new_buf) {
            free(buf);
            return NULL;
        }
        buf = new_buf;
        memcpy(buf + len, line, line_len);
        len += line_len;
        buf[len] = '\0';

        for (size_t i = 0; i < line_len; ++i) {
            if (line[i] == '\'') {
                in_string = !in_string;
            }
            if (line[i] == ';' && !in_string) {
                return buf;
            }
        }
    }

    return buf;
}

static void print_result(const LB_ResultSet *rs) {
    if (!rs) {
        printf("OK\n");
        return;
    }

    for (uint32_t i = 0; i < rs->column_count; ++i) {
        printf("%s", rs->column_names[i]);
        if (i + 1 < rs->column_count) {
            printf("\t");
        }
    }
    printf("\n");

    char buf[256];
    for (uint64_t r = 0; r < rs->row_count; ++r) {
        for (uint32_t c = 0; c < rs->column_count; ++c) {
            lb_value_to_string(&rs->rows[r].values[c], buf, sizeof(buf));
            printf("%s", buf);
            if (c + 1 < rs->column_count) {
                printf("\t");
            }
        }
        printf("\n");
    }
    printf("(%" PRIu64 " rows)\n", rs->row_count);
}

int main(int argc, char **argv) {
    const char *path = (argc > 1) ? argv[1] : "litebase.db";

    LB_Error err;
    lb_error_clear(&err);

    LB_Database *db = NULL;
    LB_Result res = lb_db_open(path, true, false, &db, &err);
    if (res != LB_OK) {
        print_error(&err);
        return 1;
    }

    while (1) {
        char *stmt_text = read_statement();
        if (!stmt_text) {
            break;
        }

        if (is_only_whitespace(stmt_text)) {
            free(stmt_text);
            continue;
        }

        if (strncmp(stmt_text, ".exit", 5) == 0 || strncmp(stmt_text, "quit", 4) == 0) {
            free(stmt_text);
            break;
        }

        char *semi = strrchr(stmt_text, ';');
        if (semi) {
            *semi = '\0';
        }

        LB_Statement *stmt = NULL;
        lb_error_clear(&err);
        res = lb_parse_sql(stmt_text, &stmt, &err);
        if (res != LB_OK) {
            print_error(&err);
            free(stmt_text);
            continue;
        }

        LB_Plan *plan = NULL;
        res = lb_plan(db, stmt, &plan, &err);
        if (res != LB_OK) {
            print_error(&err);
            lb_statement_free(stmt);
            free(stmt_text);
            continue;
        }

        LB_ResultSet *rs = NULL;
        res = lb_exec(plan, db, &rs, &err);
        if (res != LB_OK) {
            print_error(&err);
        } else {
            print_result(rs);
        }

        lb_result_set_free(rs);
        lb_plan_free(plan);
        lb_statement_free(stmt);
        free(stmt_text);
    }

    lb_db_close(db);
    return 0;
}
