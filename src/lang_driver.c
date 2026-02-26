#include "lang_driver.h"
#include <stdlib.h>
#include <string.h>

/* ---------- DepList ---------- */

void deplist_init(DepList *dl) {
    dl->items    = NULL;
    dl->count    = 0;
    dl->capacity = 0;
}

int deplist_push(DepList *dl, const char *target, DepKind kind, int line) {
    if (dl->count >= dl->capacity) {
        size_t new_cap = dl->capacity ? dl->capacity * 2 : 8;
        Dep *buf = realloc(dl->items, new_cap * sizeof(Dep));
        if (!buf) return -1;
        dl->items    = buf;
        dl->capacity = new_cap;
    }
    Dep *d = &dl->items[dl->count++];
    size_t len = strlen(target);
    d->target = malloc(len + 1);
    if (!d->target) return -1;
    memcpy(d->target, target, len + 1);
    d->kind = kind;
    d->line = line;
    return 0;
}

void deplist_free(DepList *dl) {
    for (size_t i = 0; i < dl->count; i++) {
        free(dl->items[i].target);
    }
    free(dl->items);
    dl->items    = NULL;
    dl->count    = 0;
    dl->capacity = 0;
}

/* ---------- SymbolList ---------- */

void symbollist_init(SymbolList *sl) {
    sl->defs      = NULL;
    sl->def_count = 0;
    sl->def_cap   = 0;
    sl->refs      = NULL;
    sl->ref_count = 0;
    sl->ref_cap   = 0;
}

static char *safe_strdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *dup = malloc(len + 1);
    if (!dup) return NULL;
    memcpy(dup, s, len + 1);
    return dup;
}

int symbollist_push_def(SymbolList *sl, const char *name, SymKind kind,
                        int line, int end_line, const char *signature) {
    if (sl->def_count >= sl->def_cap) {
        size_t new_cap = sl->def_cap ? sl->def_cap * 2 : 16;
        SymDef *buf = realloc(sl->defs, new_cap * sizeof(SymDef));
        if (!buf) return -1;
        sl->defs    = buf;
        sl->def_cap = new_cap;
    }
    SymDef *d = &sl->defs[sl->def_count++];
    d->name      = safe_strdup(name);
    d->kind      = kind;
    d->line      = line;
    d->end_line  = end_line;
    d->signature = safe_strdup(signature);
    return d->name ? 0 : -1;
}

int symbollist_push_ref(SymbolList *sl, const char *name, RefKind kind,
                        int line) {
    if (sl->ref_count >= sl->ref_cap) {
        size_t new_cap = sl->ref_cap ? sl->ref_cap * 2 : 32;
        SymRef *buf = realloc(sl->refs, new_cap * sizeof(SymRef));
        if (!buf) return -1;
        sl->refs    = buf;
        sl->ref_cap = new_cap;
    }
    SymRef *r = &sl->refs[sl->ref_count++];
    r->name = safe_strdup(name);
    r->kind = kind;
    r->line = line;
    return r->name ? 0 : -1;
}

void symbollist_free(SymbolList *sl) {
    for (size_t i = 0; i < sl->def_count; i++) {
        free(sl->defs[i].name);
        free(sl->defs[i].signature);
    }
    free(sl->defs);
    for (size_t i = 0; i < sl->ref_count; i++) {
        free(sl->refs[i].name);
    }
    free(sl->refs);
    sl->defs = NULL;
    sl->refs = NULL;
    sl->def_count = sl->def_cap = 0;
    sl->ref_count = sl->ref_cap = 0;
}

/* ---------- Driver registry ---------- */

#define MAX_DRIVERS 32

static const LangDriver *g_drivers[MAX_DRIVERS];
static size_t g_driver_count = 0;

void lang_register(const LangDriver *drv) {
    if (g_driver_count < MAX_DRIVERS)
        g_drivers[g_driver_count++] = drv;
}

const LangDriver *lang_for_extension(const char *ext) {
    for (size_t i = 0; i < g_driver_count; i++) {
        for (const char *const *e = g_drivers[i]->extensions; *e; e++) {
            if (strcmp(*e, ext) == 0)
                return g_drivers[i];
        }
    }
    return NULL;
}

extern const LangDriver lang_c_driver;
extern const LangDriver lang_cpp_driver;
extern const LangDriver lang_python_driver;
extern const LangDriver lang_java_driver;
extern const LangDriver lang_rust_driver;
extern const LangDriver lang_js_driver;
extern const LangDriver lang_ts_driver;
extern const LangDriver lang_go_driver;
extern const LangDriver lang_ruby_driver;

void lang_register_defaults(void) {
    lang_register(&lang_c_driver);
    lang_register(&lang_cpp_driver);
    lang_register(&lang_python_driver);
    lang_register(&lang_java_driver);
    lang_register(&lang_rust_driver);
    lang_register(&lang_js_driver);
    lang_register(&lang_ts_driver);
    lang_register(&lang_go_driver);
    lang_register(&lang_ruby_driver);
}
