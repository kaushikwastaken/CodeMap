#ifndef CODEMAP_H
#define CODEMAP_H

#include "lang_driver.h"
#include "graph.h"
#include "call_graph.h"
#include "json_emit.h"

/* Scan a directory tree and populate a DepGraph with all recognized files. */
int codemap_scan(const char *root_path, DepGraph *out);

#endif /* CODEMAP_H */
