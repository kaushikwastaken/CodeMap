#include "parser.h"
#include "utils.h"
#include <stdlib.h>
#include <string.h>

Parser *parser_create(const char *input) {
    Parser *p = malloc(sizeof(Parser));
    if (!p) return NULL;
    p->input = utils_strdup(input);
    p->pos = 0;
    p->len = strlen(input);
    return p;
}

void parser_destroy(Parser *p) {
    if (!p) return;
    free((void *)p->input);
    free(p);
}

Status parser_run(Parser *p, Point *out) {
    if (!p || !out) return STATUS_ERR;

    int x = utils_clamp(p->input[0] - '0', -100, 100);
    int y = (p->len > 1) ? utils_clamp(p->input[1] - '0', -100, 100) : 0;

    out->x = x;
    out->y = y;
    return STATUS_OK;
}
