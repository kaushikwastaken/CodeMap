#include "call_graph.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

void callgraph_init(CallGraph *cg) {
    cg->edges    = NULL;
    cg->count    = 0;
    cg->capacity = 0;
}

void callgraph_free(CallGraph *cg) {
    free(cg->edges);
    cg->edges    = NULL;
    cg->count    = 0;
    cg->capacity = 0;
}

static int callgraph_push(CallGraph *cg, int caller_fi, int caller_di,
                           int callee_fi, int callee_di, int call_line) {
    if (cg->count >= cg->capacity) {
        size_t new_cap = cg->capacity ? cg->capacity * 2 : 64;
        CallEdge *buf = realloc(cg->edges, new_cap * sizeof(CallEdge));
        if (!buf) return -1;
        cg->edges    = buf;
        cg->capacity = new_cap;
    }
    CallEdge *e = &cg->edges[cg->count++];
    e->caller_file_idx = caller_fi;
    e->caller_def_idx  = caller_di;
    e->callee_file_idx = callee_fi;
    e->callee_def_idx  = callee_di;
    e->call_line       = call_line;
    return 0;
}

/*
 * Find which function definition in file fi "owns" a given line number.
 * A call at line L is owned by the function whose [line, end_line] range
 * contains L.
 */
static int find_owning_function(const FileNode *f, int line) {
    for (size_t i = 0; i < f->symbols.def_count; i++) {
        SymKind k = f->symbols.defs[i].kind;
        if (k != SYM_FUNCTION && k != SYM_METHOD) continue;
        if (line >= f->symbols.defs[i].line &&
            line <= f->symbols.defs[i].end_line)
            return (int)i;
    }
    return -1;
}

/*
 * Find the definition of a function by name across all files.
 * Returns the file index and def index via out parameters.
 * Prefers non-static definitions in .c files.
 */
static int find_definition(const DepGraph *g, const char *name,
                           int *out_file, int *out_def) {
    for (size_t fi = 0; fi < g->file_count; fi++) {
        const FileNode *f = &g->files[fi];
        for (size_t di = 0; di < f->symbols.def_count; di++) {
            SymKind k = f->symbols.defs[di].kind;
            if ((k == SYM_FUNCTION || k == SYM_METHOD) &&
                strcmp(f->symbols.defs[di].name, name) == 0) {
                *out_file = (int)fi;
                *out_def  = (int)di;
                return 0;
            }
        }
    }
    return -1; /* not found (stdlib or external) */
}

int callgraph_build(CallGraph *cg, const DepGraph *g) {
    for (size_t fi = 0; fi < g->file_count; fi++) {
        const FileNode *f = &g->files[fi];
        for (size_t ri = 0; ri < f->symbols.ref_count; ri++) {
            const SymRef *ref = &f->symbols.refs[ri];
            if (ref->kind != REF_CALL) continue;

            /* find which function this call lives inside */
            int caller_di = find_owning_function(f, ref->line);
            if (caller_di < 0) continue; /* call at file scope (unlikely) */

            /* find the callee definition */
            int callee_fi, callee_di;
            if (find_definition(g, ref->name, &callee_fi, &callee_di) != 0)
                continue; /* stdlib or unresolved */

            callgraph_push(cg, (int)fi, caller_di,
                          callee_fi, callee_di, ref->line);
        }
    }
    return 0;
}

static void emit_str(FILE *out, const char *s) {
    fputc('"', out);
    for (; *s; s++) {
        switch (*s) {
        case '"':  fputs("\\\"", out); break;
        case '\\': fputs("\\\\", out); break;
        case '\n': fputs("\\n", out); break;
        default:   fputc(*s, out);    break;
        }
    }
    fputc('"', out);
}

int callgraph_emit_json(FILE *out, const CallGraph *cg, const DepGraph *g) {
    fprintf(out, "  \"call_graph\": [\n");
    for (size_t i = 0; i < cg->count; i++) {
        const CallEdge *e = &cg->edges[i];
        const FileNode *cf = &g->files[e->caller_file_idx];
        const FileNode *ef = &g->files[e->callee_file_idx];
        const SymDef *caller = &cf->symbols.defs[e->caller_def_idx];
        const SymDef *callee = &ef->symbols.defs[e->callee_def_idx];

        fprintf(out, "    {");
        fprintf(out, "\"caller_file\": ");
        emit_str(out, cf->path);
        fprintf(out, ", \"caller\": ");
        emit_str(out, caller->name);
        fprintf(out, ", \"callee_file\": ");
        emit_str(out, ef->path);
        fprintf(out, ", \"callee\": ");
        emit_str(out, callee->name);
        fprintf(out, ", \"line\": %d", e->call_line);
        fprintf(out, "}%s\n", i + 1 < cg->count ? "," : "");
    }
    fprintf(out, "  ]");
    return 0;
}
