#ifndef LB_COMMON_H
#define LB_COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LB_ARRAY_LEN(x) (sizeof(x) / sizeof((x)[0]))
#define LB_UNUSED(x) ((void)(x))
#define LB_MIN(a, b) ((a) < (b) ? (a) : (b))
#define LB_MAX(a, b) ((a) > (b) ? (a) : (b))

#endif
