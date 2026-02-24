#ifndef PARSER_H
#define PARSER_H

#include "types.h"
#include "utils.h"  /* creates cycle: parser.h <-> utils.h */

typedef struct {
    const char *input;
    size_t      pos;
    size_t      len;
} Parser;

Parser *parser_create(const char *input);
void    parser_destroy(Parser *p);
Status  parser_run(Parser *p, Point *out);

#endif /* PARSER_H */
