#ifndef CODEMAP_CALL_GRAPH_H
#define CODEMAP_CALL_GRAPH_H

#include "graph.h"
#include <stdio.h>

/*
 * A resolved call edge: caller function in file A calls callee function
 * defined in file B at a specific line.
 */
typedef struct {
    int     caller_file_idx;
    int     caller_def_idx;     /* index into file's symbols.defs */
    int     callee_file_idx;
    int     callee_def_idx;     /* index into file's symbols.defs */
    int     call_line;          /* line of the call_expression */
} CallEdge;

typedef struct {
    CallEdge *edges;
    size_t    count;
    size_t    capacity;
} CallGraph;

void callgraph_init(CallGraph *cg);
void callgraph_free(CallGraph *cg);

/*
 * Build the call graph by resolving references across the DepGraph.
 * For each call reference in every file, find the function definition
 * (in any file) that matches by name.
 */
int  callgraph_build(CallGraph *cg, const DepGraph *g);

/* Emit call graph edges as a JSON array to the given stream. */
int  callgraph_emit_json(FILE *out, const CallGraph *cg, const DepGraph *g);

#endif /* CODEMAP_CALL_GRAPH_H */
