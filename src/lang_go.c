/*
 * Go language driver for CodeMap.
 *
 * Extracts: import dependencies, func/type/interface defs, calls.
 */
#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_go(void);

static const char *const go_extensions[] = {".go", NULL};

static void extract_name(TSNode node, const char *src, char *buf, size_t bufsz) {
    uint32_t s = ts_node_start_byte(node);
    uint32_t e = ts_node_end_byte(node);
    size_t len = e - s;
    if (len >= bufsz) len = bufsz - 1;
    memcpy(buf, src + s, len);
    buf[len] = '\0';
}

static int go_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t cc = ts_node_child_count(root);
    for (uint32_t i = 0; i < cc; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "import_declaration") == 0) {
            /* single import or import block */
            uint32_t ncc = ts_node_named_child_count(child);
            for (uint32_t j = 0; j < ncc; j++) {
                TSNode spec = ts_node_named_child(child, j);
                const char *st = ts_node_type(spec);

                TSNode path_node;
                if (strcmp(st, "import_spec") == 0) {
                    path_node = ts_node_child_by_field_name(spec, "path", 4);
                } else if (strcmp(st, "import_spec_list") == 0) {
                    uint32_t lcc = ts_node_named_child_count(spec);
                    for (uint32_t k = 0; k < lcc; k++) {
                        TSNode inner = ts_node_named_child(spec, k);
                        if (strcmp(ts_node_type(inner), "import_spec") == 0) {
                            path_node = ts_node_child_by_field_name(inner, "path", 4);
                            if (!ts_node_is_null(path_node)) {
                                uint32_t s = ts_node_start_byte(path_node) + 1;
                                uint32_t e = ts_node_end_byte(path_node) - 1;
                                size_t len = e - s;
                                char buf[512];
                                if (len >= sizeof(buf)) len = sizeof(buf) - 1;
                                memcpy(buf, src + s, len);
                                buf[len] = '\0';
                                int line = (int)ts_node_start_point(inner).row + 1;
                                DepKind kind = (buf[0] == '.' || buf[0] == '/') ? DEP_LOCAL : DEP_SYSTEM;
                                deplist_push(out, buf, kind, line);
                            }
                        }
                    }
                    continue;
                } else {
                    /* interpreted_string_literal directly */
                    path_node = spec;
                }

                if (!ts_node_is_null(path_node) &&
                    (strcmp(ts_node_type(path_node), "interpreted_string_literal") == 0 ||
                     strcmp(ts_node_type(path_node), "raw_string_literal") == 0)) {
                    uint32_t s = ts_node_start_byte(path_node) + 1;
                    uint32_t e = ts_node_end_byte(path_node) - 1;
                    size_t len = e - s;
                    char buf[512];
                    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
                    memcpy(buf, src + s, len);
                    buf[len] = '\0';
                    int line = (int)ts_node_start_point(path_node).row + 1;
                    DepKind kind = (buf[0] == '.' || buf[0] == '/') ? DEP_LOCAL : DEP_SYSTEM;
                    deplist_push(out, buf, kind, line);
                }
            }
        }
    }
    return 0;
}

static void go_walk(TSNode node, const char *src, SymbolList *out,
                    int in_method) {
    const char *type = ts_node_type(node);
    char name_buf[256];

    if (strcmp(type, "function_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;

            TSNode params = ts_node_child_by_field_name(node, "parameters", 10);
            char sig_buf[1024] = {0};
            if (!ts_node_is_null(params)) {
                uint32_t sig_s = ts_node_start_byte(nm);
                uint32_t sig_e = ts_node_end_byte(params);
                size_t sig_len = sig_e - sig_s;
                if (sig_len >= sizeof(sig_buf)) sig_len = sizeof(sig_buf) - 1;
                memcpy(sig_buf, src + sig_s, sig_len);
                sig_buf[sig_len] = '\0';
                for (size_t j = 0; j < sig_len; j++)
                    if (sig_buf[j] == '\n' || sig_buf[j] == '\r') sig_buf[j] = ' ';
            }
            symbollist_push_def(out, name_buf, SYM_FUNCTION, sl, el,
                                sig_buf[0] ? sig_buf : NULL);
        }
    }

    if (strcmp(type, "method_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;

            TSNode params = ts_node_child_by_field_name(node, "parameters", 10);
            char sig_buf[1024] = {0};
            if (!ts_node_is_null(params)) {
                uint32_t sig_s = ts_node_start_byte(nm);
                uint32_t sig_e = ts_node_end_byte(params);
                size_t sig_len = sig_e - sig_s;
                if (sig_len >= sizeof(sig_buf)) sig_len = sizeof(sig_buf) - 1;
                memcpy(sig_buf, src + sig_s, sig_len);
                sig_buf[sig_len] = '\0';
            }
            symbollist_push_def(out, name_buf, SYM_METHOD, sl, el,
                                sig_buf[0] ? sig_buf : NULL);
        }
    }

    if (strcmp(type, "type_declaration") == 0) {
        uint32_t ncc = ts_node_named_child_count(node);
        for (uint32_t j = 0; j < ncc; j++) {
            TSNode spec = ts_node_named_child(node, j);
            const char *st = ts_node_type(spec);
            if (strcmp(st, "type_spec") == 0) {
                TSNode nm = ts_node_child_by_field_name(spec, "name", 4);
                TSNode tp = ts_node_child_by_field_name(spec, "type", 4);
                if (!ts_node_is_null(nm)) {
                    extract_name(nm, src, name_buf, sizeof(name_buf));
                    int sl = (int)ts_node_start_point(spec).row + 1;
                    int el = (int)ts_node_end_point(spec).row + 1;

                    SymKind kind = SYM_STRUCT;
                    if (!ts_node_is_null(tp)) {
                        const char *tt = ts_node_type(tp);
                        if (strcmp(tt, "interface_type") == 0)
                            kind = SYM_INTERFACE;
                        else if (strcmp(tt, "struct_type") == 0)
                            kind = SYM_STRUCT;
                    }
                    symbollist_push_def(out, name_buf, kind, sl, el, NULL);
                }
            }
        }
    }

    if (strcmp(type, "call_expression") == 0) {
        TSNode fn = ts_node_child_by_field_name(node, "function", 8);
        if (!ts_node_is_null(fn)) {
            extract_name(fn, src, name_buf, sizeof(name_buf));
            int line = (int)ts_node_start_point(fn).row + 1;
            symbollist_push_ref(out, name_buf, REF_CALL, line);
        }
    }

    uint32_t cc = ts_node_child_count(node);
    for (uint32_t i = 0; i < cc; i++)
        go_walk(ts_node_child(node, i), src, out, in_method);
}

static int go_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    go_walk(root, src, out, 0);
    return 0;
}

const LangDriver lang_go_driver = {
    .name            = "go",
    .extensions      = go_extensions,
    .get_language    = tree_sitter_go,
    .extract_deps    = go_extract_deps,
    .extract_symbols = go_extract_symbols,
};
