#ifndef LB_VALUE_H
#define LB_VALUE_H

#include "lb_error.h"

typedef enum {
    LB_TYPE_INT = 1,
    LB_TYPE_FLOAT = 2,
    LB_TYPE_TEXT = 3,
    LB_TYPE_BOOL = 4,
    LB_TYPE_NULL = 5
} LB_Type;

typedef struct {
    uint32_t len;
    char *data;
} LB_Text;

typedef struct {
    LB_Type type;
    union {
        int64_t i;
        double f;
        int b;
        LB_Text s;
    } as;
} LB_Value;

LB_Value lb_value_null(void);
LB_Value lb_value_int(int64_t v);
LB_Value lb_value_float(double v);
LB_Value lb_value_bool(int v);
LB_Value lb_value_text(const char *s, uint32_t len, LB_Error *err);

bool lb_value_is_null(const LB_Value *v);
void lb_value_free(LB_Value *v);
bool lb_value_copy(const LB_Value *src, LB_Value *out, LB_Error *err);
int lb_value_compare(const LB_Value *a, const LB_Value *b, bool *is_null, LB_Error *err);
bool lb_value_to_string(const LB_Value *v, char *buf, size_t buf_len);

#endif
