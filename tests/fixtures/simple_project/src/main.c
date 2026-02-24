#include "parser.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <input>\n", argv[0]);
        return 1;
    }

    Parser *p = parser_create(argv[1]);
    if (!p) return 1;

    Point result;
    Status s = parser_run(p, &result);
    if (s == STATUS_OK) {
        printf("(%d, %d)\n", result.x, result.y);
    } else {
        fprintf(stderr, "Parse error\n");
    }

    parser_destroy(p);
    return (int)s;
}
