#ifndef LB_UTIL_H
#define LB_UTIL_H

#include "lb_error.h"

char *lb_strdup(const char *s, LB_Error *err);
int lb_stricmp(const char *a, const char *b);
bool lb_file_exists(const char *path);
uint32_t lb_fnv1a32(const uint8_t *data, size_t len, uint32_t hash);
bool lb_safe_add_size(size_t a, size_t b, size_t *out);

#endif
