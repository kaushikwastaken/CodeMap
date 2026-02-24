#ifndef UTILS_H
#define UTILS_H

/* Deliberately creates a cycle: utils.h -> parser.h -> types.h
   and parser.h -> types.h. The cycle is: utils.h <-> parser.h
   because parser.c also includes utils.h. */
#include "parser.h"

int  utils_clamp(int val, int lo, int hi);
char *utils_strdup(const char *s);

#endif /* UTILS_H */
