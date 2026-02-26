/*
 * Python language driver for CodeMap.
 *
 * Extracts: import/from-import dependencies, class/function/method defs, calls.
 */
#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_python(void);

static const char *const py_extensions[] = {".py", ".pyi", NULL};

static void extract_name(TSNode node, const char *src, char *buf, size_t bufsz) {
    uint32_t s = ts_node_start_byte(node);
    uint32_t e = ts_node_end_byte(node);
    size_t len = e - s;
    if (len >= bufsz) len = bufsz - 1;
    memcpy(buf, src + s, len);
    buf[len] = '\0';
}

static int py_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t cc = ts_node_child_count(root);
    for (uint32_t i = 0; i < cc; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "import_statement") == 0) {
            /* import foo.bar */
            TSNode name = ts_node_child_by_field_name(child, "name", 4);
            if (ts_node_is_null(name)) {
                /* fallback: first named child */
                for (uint32_t j = 0; j < ts_node_named_child_count(child); j++) {
                    TSNode nc = ts_node_named_child(child, j);
                    const char *nt = ts_node_type(nc);
                    if (strcmp(nt, "dotted_name") == 0 ||
                        strcmp(nt, "aliased_import") == 0) {
                        name = nc;
                        break;
                    }
                }
            }
            if (!ts_node_is_null(name)) {
                /* for aliased_import, get the actual name */
                if (strcmp(ts_node_type(name), "aliased_import") == 0) {
                    TSNode actual = ts_node_child_by_field_name(name, "name", 4);
                    if (!ts_node_is_null(actual)) name = actual;
                }
                char buf[512];
                extract_name(name, src, buf, sizeof(buf));
                int line = (int)ts_node_start_point(child).row + 1;
                deplist_push(out, buf, DEP_LOCAL, line);
            }
        }

        if (strcmp(type, "import_from_statement") == 0) {
            /* from foo.bar import baz */
            TSNode module_name = ts_node_child_by_field_name(child, "module_name", 11);
            if (!ts_node_is_null(module_name)) {
                char buf[512];
                extract_name(module_name, src, buf, sizeof(buf));
                int line = (int)ts_node_start_point(child).row + 1;
                deplist_push(out, buf, DEP_LOCAL, line);
            }
        }

        if (ts_node_child_count(child) > 0 &&
            strcmp(type, "import_statement") != 0 &&
            strcmp(type, "import_from_statement") != 0) {
            py_extract_deps(child, src, out);
        }
    }
    return 0;
}

static void py_walk(TSNode node, const char *src, SymbolList *out,
                    int in_class) {
    const char *type = ts_node_type(node);
    char name_buf[256];

    if (strcmp(type, "function_definition") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;

            /* build signature: def name(params) -> return_type */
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

            SymKind kind = in_class ? SYM_METHOD : SYM_FUNCTION;
            symbollist_push_def(out, name_buf, kind, sl, el,
                                sig_buf[0] ? sig_buf : NULL);
        }
    }

    if (strcmp(type, "class_definition") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_CLASS, sl, el, NULL);
        }
        /* recurse into class body to find methods */
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                py_walk(ts_node_child(body, j), src, out, 1);
        }
        return; /* don't recurse again below */
    }

    if (strcmp(type, "call") == 0) {
        TSNode fn = ts_node_child_by_field_name(node, "function", 8);
        if (!ts_node_is_null(fn)) {
            extract_name(fn, src, name_buf, sizeof(name_buf));
            int line = (int)ts_node_start_point(fn).row + 1;
            symbollist_push_ref(out, name_buf, REF_CALL, line);
        }
    }

    if (strcmp(type, "decorator") == 0) {
        /* skip decorator children to avoid false call refs */
        return;
    }

    uint32_t cc = ts_node_child_count(node);
    for (uint32_t i = 0; i < cc; i++)
        py_walk(ts_node_child(node, i), src, out, in_class);
}

static int py_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    py_walk(root, src, out, 0);
    return 0;
}

const LangDriver lang_python_driver = {
    .name            = "python",
    .extensions      = py_extensions,
    .get_language    = tree_sitter_python,
    .extract_deps    = py_extract_deps,
    .extract_symbols = py_extract_symbols,
};
