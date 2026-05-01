#include "lb_util.h"

#include <ctype.h>
#include <errno.h>

char *lb_strdup(const char *s, LB_Error *err) {
    if (!s) {
        return NULL;
    }
    size_t len = strlen(s);
    char *out = (char *)malloc(len + 1);
    if (!out) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return NULL;
    }
    memcpy(out, s, len + 1);
    return out;
}

int lb_stricmp(const char *a, const char *b) {
    if (!a || !b) {
        return (a == b) ? 0 : (a ? 1 : -1);
    }
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) {
            return ca - cb;
        }
        ++a;
        ++b;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

bool lb_file_exists(const char *path) {
    if (!path) {
        return false;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    fclose(f);
    return true;
}

uint32_t lb_fnv1a32(const uint8_t *data, size_t len, uint32_t hash) {
    uint32_t h = hash;
    for (size_t i = 0; i < len; ++i) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

bool lb_safe_add_size(size_t a, size_t b, size_t *out) {
    if (!out) {
        return false;
    }
    if (SIZE_MAX - a < b) {
        return false;
    }
    *out = a + b;
    return true;
}
