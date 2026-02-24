#include "graph.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ---------- DepGraph ---------- */

void depgraph_init(DepGraph *g, const char *root) {
    g->files      = NULL;
    g->file_count = 0;
    g->file_cap   = 0;
    size_t len = strlen(root);
    g->root_path = malloc(len + 1);
    if (g->root_path)
        memcpy(g->root_path, root, len + 1);
}

int depgraph_add_file(DepGraph *g, const char *rel_path, const char *language,
                      int line_count, DepList *deps, SymbolList *symbols) {
    if (g->file_count >= g->file_cap) {
        size_t new_cap = g->file_cap ? g->file_cap * 2 : 64;
        FileNode *buf = realloc(g->files, new_cap * sizeof(FileNode));
        if (!buf) return -1;
        g->files   = buf;
        g->file_cap = new_cap;
    }
    FileNode *f = &g->files[g->file_count++];
    size_t plen = strlen(rel_path);
    f->path = malloc(plen + 1);
    if (!f->path) return -1;
    memcpy(f->path, rel_path, plen + 1);

    size_t llen = strlen(language);
    f->language = malloc(llen + 1);
    if (!f->language) return -1;
    memcpy(f->language, language, llen + 1);

    f->line_count = line_count;

    /* take ownership of deps and symbols */
    f->deps    = *deps;
    f->symbols = *symbols;

    /* zero out source so caller doesn't double-free */
    memset(deps, 0, sizeof(*deps));
    memset(symbols, 0, sizeof(*symbols));

    return 0;
}

void depgraph_free(DepGraph *g) {
    for (size_t i = 0; i < g->file_count; i++) {
        free(g->files[i].path);
        free(g->files[i].language);
        deplist_free(&g->files[i].deps);
        symbollist_free(&g->files[i].symbols);
    }
    free(g->files);
    free(g->root_path);
    memset(g, 0, sizeof(*g));
}

/* ---------- Cycle detection — Tarjan's SCC ---------- */

typedef struct {
    int *index;
    int *lowlink;
    bool *on_stack;
    int *stack;
    int  stack_top;
    int  next_index;
    /* result */
    SCCList *result;
    /* adjacency: for each file i, edges[i][j] = 1 if i depends on j */
    size_t n;
    const DepGraph *g;
} TarjanCtx;

static int find_file_index(const DepGraph *g, const char *dep_target,
                           const char *referrer_path) {
    /*
     * Resolve a dependency target relative to the referrer's directory.
     * e.g. referrer="src/main.c", target="parser.h" -> try "src/parser.h"
     *      referrer="src/main.c", target="types.h"  -> try "include/types.h"
     *
     * Strategy: try exact match first, then try path with referrer's directory,
     * then try target as a suffix match on any file.
     */
    for (size_t i = 0; i < g->file_count; i++) {
        if (strcmp(g->files[i].path, dep_target) == 0)
            return (int)i;
    }

    /* try prefixing with referrer directory */
    const char *last_slash = strrchr(referrer_path, '/');
    if (last_slash) {
        size_t dir_len = (size_t)(last_slash - referrer_path + 1);
        size_t tgt_len = strlen(dep_target);
        char buf[1024];
        if (dir_len + tgt_len < sizeof(buf)) {
            memcpy(buf, referrer_path, dir_len);
            memcpy(buf + dir_len, dep_target, tgt_len + 1);
            for (size_t i = 0; i < g->file_count; i++) {
                if (strcmp(g->files[i].path, buf) == 0)
                    return (int)i;
            }
        }
    }

    /* suffix match: if dep_target = "sensor.h", match "include/sensor.h" */
    size_t tlen = strlen(dep_target);
    for (size_t i = 0; i < g->file_count; i++) {
        const char *p = g->files[i].path;
        size_t plen = strlen(p);
        if (plen >= tlen) {
            if (strcmp(p + plen - tlen, dep_target) == 0) {
                if (plen == tlen || p[plen - tlen - 1] == '/')
                    return (int)i;
            }
        }
    }

    return -1; /* system header or unresolvable */
}

static void scclist_push(SCCList *sl, int *members, size_t count) {
    if (sl->count >= sl->capacity) {
        size_t new_cap = sl->capacity ? sl->capacity * 2 : 8;
        SCC *buf = realloc(sl->components, new_cap * sizeof(SCC));
        if (!buf) return;
        sl->components = buf;
        sl->capacity = new_cap;
    }
    SCC *s = &sl->components[sl->count++];
    s->members = malloc(count * sizeof(int));
    if (!s->members) { sl->count--; return; }
    memcpy(s->members, members, count * sizeof(int));
    s->count = count;
}

void scclist_free(SCCList *sl) {
    for (size_t i = 0; i < sl->count; i++) {
        free(sl->components[i].members);
    }
    free(sl->components);
    memset(sl, 0, sizeof(*sl));
}

static void tarjan_strongconnect(TarjanCtx *ctx, int v) {
    ctx->index[v]    = ctx->next_index;
    ctx->lowlink[v]  = ctx->next_index;
    ctx->next_index++;
    ctx->stack[ctx->stack_top++] = v;
    ctx->on_stack[v] = true;

    /* for each edge v -> w */
    const FileNode *f = &ctx->g->files[v];
    for (size_t d = 0; d < f->deps.count; d++) {
        if (f->deps.items[d].kind == DEP_SYSTEM) continue;

        int w = find_file_index(ctx->g, f->deps.items[d].target, f->path);
        if (w < 0) continue;

        if (ctx->index[w] < 0) {
            tarjan_strongconnect(ctx, w);
            if (ctx->lowlink[w] < ctx->lowlink[v])
                ctx->lowlink[v] = ctx->lowlink[w];
        } else if (ctx->on_stack[w]) {
            if (ctx->index[w] < ctx->lowlink[v])
                ctx->lowlink[v] = ctx->index[w];
        }
    }

    /* root of SCC */
    if (ctx->lowlink[v] == ctx->index[v]) {
        int scc_buf[1024];
        size_t scc_count = 0;
        int w;
        do {
            w = ctx->stack[--ctx->stack_top];
            ctx->on_stack[w] = false;
            if (scc_count < 1024)
                scc_buf[scc_count++] = w;
        } while (w != v);

        /* only report SCCs with more than 1 node (actual cycles) */
        if (scc_count > 1) {
            scclist_push(ctx->result, scc_buf, scc_count);
        }
    }
}

SCCList depgraph_find_cycles(const DepGraph *g) {
    size_t n = g->file_count;
    SCCList result = {0};

    if (n == 0) return result;

    int *index    = malloc(n * sizeof(int));
    int *lowlink  = malloc(n * sizeof(int));
    bool *on_stack = calloc(n, sizeof(bool));
    int *stack    = malloc(n * sizeof(int));
    if (!index || !lowlink || !on_stack || !stack) {
        free(index); free(lowlink); free(on_stack); free(stack);
        return result;
    }

    for (size_t i = 0; i < n; i++) index[i] = -1;

    TarjanCtx ctx = {
        .index      = index,
        .lowlink    = lowlink,
        .on_stack   = on_stack,
        .stack      = stack,
        .stack_top  = 0,
        .next_index = 0,
        .result     = &result,
        .n          = n,
        .g          = g,
    };

    for (size_t i = 0; i < n; i++) {
        if (index[i] < 0)
            tarjan_strongconnect(&ctx, (int)i);
    }

    free(index);
    free(lowlink);
    free(on_stack);
    free(stack);
    return result;
}
