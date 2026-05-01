#include "lb_error.h"

#include <stdarg.h>

void lb_error_clear(LB_Error *err) {
    if (!err) {
        return;
    }
    err->code = LB_OK;
    err->message[0] = '\0';
}

void lb_error_set(LB_Error *err, LB_ErrorCode code, const char *fmt, ...) {
    if (!err) {
        return;
    }
    err->code = code;
    err->message[0] = '\0';
    if (!fmt) {
        return;
    }

    va_list args;
    va_start(args, fmt);
    vsnprintf(err->message, sizeof(err->message), fmt, args);
    va_end(args);
}
