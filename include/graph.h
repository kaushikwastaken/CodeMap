#ifndef CODEMAP_GRAPH_H
#define CODEMAP_GRAPH_H

#include "lang_driver.h"
#include <stddef.h>
#include <stdbool.h>

/* ---------- file node ---------- */

typedef struct {
    char       *path;       /* relative to project root */
    char       *language;
    int         line_count;
    DepList     deps;
    SymbolList  symbols;
} FileNode;

/* ---------- dependency graph ---------- */

typedef struct {
    FileNode  *files;
    size_t     file_count;
    size_t     file_cap;
    char      *root_path;   /* absolute path to project root */
} DepGraph;

void depgraph_init(DepGraph *g, const char *root);
int  depgraph_add_file(DepGraph *g, const char *rel_path, const char *language,
                       int line_count, DepList *deps, SymbolList *symbols);
void depgraph_free(DepGraph *g);

/* ---------- cycle detection (Tarjan SCC) ---------- */

typedef struct {
    int   *members;     /* indices into DepGraph.files */
    size_t count;
} SCC;

typedef struct {
    SCC    *components;
    size_t  count;
    size_t  capacity;
} SCCList;

void    scclist_free(SCCList *sl);
SCCList depgraph_find_cycles(const DepGraph *g);

#endif /* CODEMAP_GRAPH_H */
