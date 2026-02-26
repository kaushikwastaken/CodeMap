#ifndef CODEMAP_LANG_DRIVER_H
#define CODEMAP_LANG_DRIVER_H

#include <tree_sitter/api.h>
#include <stddef.h>

/* ---------- dependency list ---------- */

typedef enum {
    DEP_LOCAL,
    DEP_SYSTEM
} DepKind;

typedef struct {
    char   *target;     /* included/imported path (heap-allocated) */
    DepKind kind;
    int     line;       /* 1-based source line */
} Dep;

typedef struct {
    Dep    *items;
    size_t  count;
    size_t  capacity;
} DepList;

void deplist_init(DepList *dl);
int  deplist_push(DepList *dl, const char *target, DepKind kind, int line);
void deplist_free(DepList *dl);

/* ---------- symbol list ---------- */

typedef enum {
    SYM_FUNCTION,
    SYM_STRUCT,
    SYM_ENUM,
    SYM_TYPEDEF,
    SYM_MACRO,
    SYM_VARIABLE,
    SYM_CLASS,
    SYM_INTERFACE,
    SYM_TRAIT,
    SYM_METHOD,
    SYM_MODULE,
    SYM_NAMESPACE
} SymKind;

typedef enum {
    REF_CALL,
    REF_TYPE_USE,
    REF_MACRO_USE,
    REF_VAR_USE
} RefKind;

typedef struct {
    char   *name;
    SymKind kind;
    int     line;
    int     end_line;
    char   *signature;  /* NULL if not applicable */
} SymDef;

typedef struct {
    char    *name;
    RefKind  kind;
    int      line;
} SymRef;

typedef struct {
    SymDef *defs;
    size_t  def_count;
    size_t  def_cap;
    SymRef *refs;
    size_t  ref_count;
    size_t  ref_cap;
} SymbolList;

void symbollist_init(SymbolList *sl);
int  symbollist_push_def(SymbolList *sl, const char *name, SymKind kind,
                         int line, int end_line, const char *signature);
int  symbollist_push_ref(SymbolList *sl, const char *name, RefKind kind,
                         int line);
void symbollist_free(SymbolList *sl);

/* ---------- language driver ---------- */

typedef struct LangDriver {
    const char          *name;          /* "c", "python", "rust" */
    const char * const  *extensions;    /* {".c", ".h", NULL}    */
    const TSLanguage *(*get_language)(void);
    int (*extract_deps)(TSNode root, const char *src, DepList *out);
    int (*extract_symbols)(TSNode root, const char *src, SymbolList *out);
} LangDriver;

/* Registry */
void               lang_register(const LangDriver *drv);
const LangDriver  *lang_for_extension(const char *ext);
void               lang_register_defaults(void);

#endif /* CODEMAP_LANG_DRIVER_H */
