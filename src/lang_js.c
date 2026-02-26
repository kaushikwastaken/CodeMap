/*
 * JavaScript/TypeScript language driver for CodeMap.
 *
 * Extracts: import/require dependencies, class/function defs, calls.
 * Handles both JS and TS via the same tree-sitter-javascript grammar for JS,
 * and tree-sitter-typescript for TS files.
 */
#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_javascript(void);
extern const TSLanguage *tree_sitter_typescript(void);

static const char *const js_extensions[] = {".js", ".jsx", ".mjs", NULL};
static const char *const ts_extensions[] = {".ts", ".tsx", NULL};

static void extract_name(TSNode node, const char *src, char *buf, size_t bufsz) {
    uint32_t s = ts_node_start_byte(node);
    uint32_t e = ts_node_end_byte(node);
    size_t len = e - s;
    if (len >= bufsz) len = bufsz - 1;
    memcpy(buf, src + s, len);
    buf[len] = '\0';
}

static int js_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t cc = ts_node_child_count(root);
    for (uint32_t i = 0; i < cc; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "import_statement") == 0) {
            /* import ... from 'module' */
            TSNode source = ts_node_child_by_field_name(child, "source", 6);
            if (!ts_node_is_null(source)) {
                uint32_t s = ts_node_start_byte(source) + 1;
                uint32_t e = ts_node_end_byte(source) - 1;
                size_t len = e - s;
                char buf[512];
                if (len >= sizeof(buf)) len = sizeof(buf) - 1;
                memcpy(buf, src + s, len);
                buf[len] = '\0';
                int line = (int)ts_node_start_point(child).row + 1;
                DepKind kind = (buf[0] == '.' || buf[0] == '/') ? DEP_LOCAL : DEP_SYSTEM;
                deplist_push(out, buf, kind, line);
            }
        }

        if (strcmp(type, "export_statement") == 0) {
            TSNode source = ts_node_child_by_field_name(child, "source", 6);
            if (!ts_node_is_null(source)) {
                uint32_t s = ts_node_start_byte(source) + 1;
                uint32_t e = ts_node_end_byte(source) - 1;
                size_t len = e - s;
                char buf[512];
                if (len >= sizeof(buf)) len = sizeof(buf) - 1;
                memcpy(buf, src + s, len);
                buf[len] = '\0';
                int line = (int)ts_node_start_point(child).row + 1;
                DepKind kind = (buf[0] == '.' || buf[0] == '/') ? DEP_LOCAL : DEP_SYSTEM;
                deplist_push(out, buf, kind, line);
            }
        }

        /* require('module') calls */
        if (strcmp(type, "call_expression") == 0) {
            TSNode fn = ts_node_child_by_field_name(child, "function", 8);
            if (!ts_node_is_null(fn)) {
                char fn_buf[64];
                extract_name(fn, src, fn_buf, sizeof(fn_buf));
                if (strcmp(fn_buf, "require") == 0) {
                    TSNode args = ts_node_child_by_field_name(child, "arguments", 9);
                    if (!ts_node_is_null(args) && ts_node_named_child_count(args) > 0) {
                        TSNode arg0 = ts_node_named_child(args, 0);
                        const char *at = ts_node_type(arg0);
                        if (strcmp(at, "string") == 0 ||
                            strcmp(at, "template_string") == 0) {
                            uint32_t s = ts_node_start_byte(arg0) + 1;
                            uint32_t e = ts_node_end_byte(arg0) - 1;
                            size_t len = e - s;
                            char buf[512];
                            if (len >= sizeof(buf)) len = sizeof(buf) - 1;
                            memcpy(buf, src + s, len);
                            buf[len] = '\0';
                            int line = (int)ts_node_start_point(child).row + 1;
                            DepKind kind = (buf[0] == '.' || buf[0] == '/') ? DEP_LOCAL : DEP_SYSTEM;
                            deplist_push(out, buf, kind, line);
                        }
                    }
                }
            }
        }

        if (ts_node_child_count(child) > 0 &&
            strcmp(type, "import_statement") != 0)
            js_extract_deps(child, src, out);
    }
    return 0;
}

static void js_walk(TSNode node, const char *src, SymbolList *out,
                    int in_class) {
    const char *type = ts_node_type(node);
    char name_buf[256];

    /* function foo() {} */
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
            }
            symbollist_push_def(out, name_buf, SYM_FUNCTION, sl, el,
                                sig_buf[0] ? sig_buf : NULL);
        }
    }

    /* class Foo {} */
    if (strcmp(type, "class_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_CLASS, sl, el, NULL);
        }
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                js_walk(ts_node_child(body, j), src, out, 1);
        }
        return;
    }

    /* method_definition inside class body */
    if (strcmp(type, "method_definition") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_METHOD, sl, el, NULL);
        }
    }

    /* const foo = () => {} or const foo = function() {} */
    if (strcmp(type, "variable_declarator") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        TSNode val = ts_node_child_by_field_name(node, "value", 5);
        if (!ts_node_is_null(nm) && !ts_node_is_null(val)) {
            const char *vt = ts_node_type(val);
            if (strcmp(vt, "arrow_function") == 0 ||
                strcmp(vt, "function") == 0 ||
                strcmp(vt, "function_expression") == 0) {
                extract_name(nm, src, name_buf, sizeof(name_buf));
                int sl = (int)ts_node_start_point(node).row + 1;
                int el = (int)ts_node_end_point(val).row + 1;
                symbollist_push_def(out, name_buf, SYM_FUNCTION, sl, el, NULL);
            }
        }
    }

    /* TypeScript interface */
    if (strcmp(type, "interface_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_INTERFACE, sl, el, NULL);
        }
    }

    /* TypeScript type alias */
    if (strcmp(type, "type_alias_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_TYPEDEF, sl, sl, NULL);
        }
    }

    /* TypeScript enum */
    if (strcmp(type, "enum_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_ENUM, sl, el, NULL);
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

    if (strcmp(type, "new_expression") == 0) {
        TSNode ctor = ts_node_child_by_field_name(node, "constructor", 11);
        if (!ts_node_is_null(ctor)) {
            extract_name(ctor, src, name_buf, sizeof(name_buf));
            int line = (int)ts_node_start_point(ctor).row + 1;
            symbollist_push_ref(out, name_buf, REF_TYPE_USE, line);
        }
    }

    uint32_t cc = ts_node_child_count(node);
    for (uint32_t i = 0; i < cc; i++)
        js_walk(ts_node_child(node, i), src, out, in_class);
}

static int js_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    js_walk(root, src, out, 0);
    return 0;
}

const LangDriver lang_js_driver = {
    .name            = "javascript",
    .extensions      = js_extensions,
    .get_language    = tree_sitter_javascript,
    .extract_deps    = js_extract_deps,
    .extract_symbols = js_extract_symbols,
};

const LangDriver lang_ts_driver = {
    .name            = "typescript",
    .extensions      = ts_extensions,
    .get_language    = tree_sitter_typescript,
    .extract_deps    = js_extract_deps,
    .extract_symbols = js_extract_symbols,
};
