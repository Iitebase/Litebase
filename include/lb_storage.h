#ifndef LB_STORAGE_H
#define LB_STORAGE_H

#include "lb_db.h"

LB_Result lb_storage_load(LB_Database *db, LB_Error *err);
LB_Result lb_storage_save(LB_Database *db, LB_Error *err);

#endif
