#ifndef CODEMAP_JSON_EMIT_H
#define CODEMAP_JSON_EMIT_H

#include "graph.h"
#include "call_graph.h"
#include <stdio.h>

/* Write the full dependency graph as JSON to the given stream. */
int json_emit_graph(FILE *out, const DepGraph *g);

/* Write the complete output: dep graph + call graph. */
int json_emit_full(FILE *out, const DepGraph *g, const CallGraph *cg);

#endif /* CODEMAP_JSON_EMIT_H */
