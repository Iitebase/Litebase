#ifndef LB_EXEC_H
#define LB_EXEC_H

#include "lb_planner.h"

typedef struct {
    uint32_t column_count;
    char **column_names;
    LB_Row *rows;
    uint64_t row_count;
} LB_ResultSet;

LB_Result lb_exec(const LB_Plan *plan, LB_Database *db, LB_ResultSet **out, LB_Error *err);
void lb_result_set_free(LB_ResultSet *rs);

#endif
