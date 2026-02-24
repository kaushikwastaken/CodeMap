#ifndef TYPES_H
#define TYPES_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    int32_t x;
    int32_t y;
} Point;

typedef enum {
    STATUS_OK = 0,
    STATUS_ERR = 1
} Status;

#endif /* TYPES_H */
