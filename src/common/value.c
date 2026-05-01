#include "lb_value.h"
#include "lb_util.h"

#include <inttypes.h>

LB_Value lb_value_null(void) {
    LB_Value v;
    v.type = LB_TYPE_NULL;
    v.as.i = 0;
    return v;
}

LB_Value lb_value_int(int64_t v) {
    LB_Value val;
    val.type = LB_TYPE_INT;
    val.as.i = v;
    return val;
}

LB_Value lb_value_float(double v) {
    LB_Value val;
    val.type = LB_TYPE_FLOAT;
    val.as.f = v;
    return val;
}

LB_Value lb_value_bool(int v) {
    LB_Value val;
    val.type = LB_TYPE_BOOL;
    val.as.b = v ? 1 : 0;
    return val;
}

LB_Value lb_value_text(const char *s, uint32_t len, LB_Error *err) {
    LB_Value val;
    val.type = LB_TYPE_TEXT;
    val.as.s.len = len;
    val.as.s.data = NULL;

    if (len == 0) {
        val.as.s.data = (char *)malloc(1);
        if (!val.as.s.data) {
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return lb_value_null();
        }
        val.as.s.data[0] = '\0';
        return val;
    }

    val.as.s.data = (char *)malloc(len + 1);
    if (!val.as.s.data) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return lb_value_null();
    }
    memcpy(val.as.s.data, s, len);
    val.as.s.data[len] = '\0';
    return val;
}

bool lb_value_is_null(const LB_Value *v) {
    return !v || v->type == LB_TYPE_NULL;
}

void lb_value_free(LB_Value *v) {
    if (!v) {
        return;
    }
    if (v->type == LB_TYPE_TEXT && v->as.s.data) {
        free(v->as.s.data);
        v->as.s.data = NULL;
    }
    v->type = LB_TYPE_NULL;
}

bool lb_value_copy(const LB_Value *src, LB_Value *out, LB_Error *err) {
    if (!src || !out) {
        return false;
    }
    *out = *src;
    if (src->type == LB_TYPE_TEXT) {
        if (!src->as.s.data) {
            out->as.s.data = NULL;
            out->as.s.len = 0;
            return true;
        }
        out->as.s.data = (char *)malloc(src->as.s.len + 1);
        if (!out->as.s.data) {
            lb_error_set(err, LB_ERR_OOM, "out of memory");
            return false;
        }
        memcpy(out->as.s.data, src->as.s.data, src->as.s.len);
        out->as.s.data[src->as.s.len] = '\0';
    }
    return true;
}

int lb_value_compare(const LB_Value *a, const LB_Value *b, bool *is_null, LB_Error *err) {
    if (is_null) {
        *is_null = false;
    }
    if (!a || !b || a->type == LB_TYPE_NULL || b->type == LB_TYPE_NULL) {
        if (is_null) {
            *is_null = true;
        }
        return 0;
    }

    if ((a->type == LB_TYPE_INT || a->type == LB_TYPE_FLOAT) &&
        (b->type == LB_TYPE_INT || b->type == LB_TYPE_FLOAT)) {
        double da = (a->type == LB_TYPE_INT) ? (double)a->as.i : a->as.f;
        double db = (b->type == LB_TYPE_INT) ? (double)b->as.i : b->as.f;
        if (da < db) {
            return -1;
        }
        if (da > db) {
            return 1;
        }
        return 0;
    }

    if (a->type != b->type) {
        lb_error_set(err, LB_ERR_TYPE, "type mismatch in comparison");
        return 0;
    }

    switch (a->type) {
        case LB_TYPE_BOOL:
            return (a->as.b > b->as.b) - (a->as.b < b->as.b);
        case LB_TYPE_TEXT:
            return strcmp(a->as.s.data ? a->as.s.data : "", b->as.s.data ? b->as.s.data : "");
        default:
            lb_error_set(err, LB_ERR_TYPE, "unsupported comparison type");
            return 0;
    }
}

bool lb_value_to_string(const LB_Value *v, char *buf, size_t buf_len) {
    if (!buf || buf_len == 0) {
        return false;
    }
    if (!v || v->type == LB_TYPE_NULL) {
        snprintf(buf, buf_len, "NULL");
        return true;
    }

    switch (v->type) {
        case LB_TYPE_INT:
            snprintf(buf, buf_len, "%" PRId64, v->as.i);
            return true;
        case LB_TYPE_FLOAT:
            snprintf(buf, buf_len, "%.10g", v->as.f);
            return true;
        case LB_TYPE_BOOL:
            snprintf(buf, buf_len, "%s", v->as.b ? "true" : "false");
            return true;
        case LB_TYPE_TEXT:
            snprintf(buf, buf_len, "%s", v->as.s.data ? v->as.s.data : "");
            return true;
        default:
            snprintf(buf, buf_len, "?");
            return false;
    }
}
