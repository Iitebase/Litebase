#ifndef LB_ERROR_H
#define LB_ERROR_H

#include "lb_common.h"

typedef enum {
    LB_OK = 0,
    LB_ERR_OOM,
    LB_ERR_IO,
    LB_ERR_PARSE,
    LB_ERR_SCHEMA,
    LB_ERR_NOT_FOUND,
    LB_ERR_TYPE,
    LB_ERR_CORRUPT,
    LB_ERR_TXN,
    LB_ERR_BUSY,
    LB_ERR_INTERNAL,
    LB_ERR_UNSUPPORTED
} LB_ErrorCode;

typedef LB_ErrorCode LB_Result;

typedef struct {
    LB_ErrorCode code;
    char message[256];
} LB_Error;

void lb_error_clear(LB_Error *err);
void lb_error_set(LB_Error *err, LB_ErrorCode code, const char *fmt, ...);

#endif
