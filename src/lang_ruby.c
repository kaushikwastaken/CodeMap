/*
 * Ruby language driver for CodeMap.
 *
 * Extracts: require/require_relative deps, class/module/method defs, calls.
 */
#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_ruby(void);

static const char *const ruby_extensions[] = {".rb", NULL};

static void extract_name(TSNode node, const char *src, char *buf, size_t bufsz) {
    uint32_t s = ts_node_start_byte(node);
    uint32_t e = ts_node_end_byte(node);
    size_t len = e - s;
    if (len >= bufsz) len = bufsz - 1;
    memcpy(buf, src + s, len);
    buf[len] = '\0';
}

static int ruby_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t cc = ts_node_child_count(root);
    for (uint32_t i = 0; i < cc; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        /* require 'foo' or require_relative 'bar' */
        if (strcmp(type, "call") == 0) {
            TSNode method = ts_node_child_by_field_name(child, "method", 6);
            if (!ts_node_is_null(method)) {
                char fn_buf[64];
                extract_name(method, src, fn_buf, sizeof(fn_buf));

                if (strcmp(fn_buf, "require") == 0 ||
                    strcmp(fn_buf, "require_relative") == 0) {
                    DepKind kind = (strcmp(fn_buf, "require_relative") == 0)
                        ? DEP_LOCAL : DEP_SYSTEM;
                    TSNode args = ts_node_child_by_field_name(child, "arguments", 9);
                    if (!ts_node_is_null(args)) {
                        uint32_t nac = ts_node_named_child_count(args);
                        for (uint32_t j = 0; j < nac; j++) {
                            TSNode arg = ts_node_named_child(args, j);
                            const char *at = ts_node_type(arg);
                            if (strcmp(at, "string") == 0) {
                                /* string content is a child */
                                uint32_t scc = ts_node_named_child_count(arg);
                                for (uint32_t k = 0; k < scc; k++) {
                                    TSNode part = ts_node_named_child(arg, k);
                                    if (strcmp(ts_node_type(part), "string_content") == 0) {
                                        char buf[512];
                                        extract_name(part, src, buf, sizeof(buf));
                                        int line = (int)ts_node_start_point(child).row + 1;
                                        deplist_push(out, buf, kind, line);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        if (ts_node_child_count(child) > 0)
            ruby_extract_deps(child, src, out);
    }
    return 0;
}

static void ruby_walk(TSNode node, const char *src, SymbolList *out,
                      int in_class) {
    const char *type = ts_node_type(node);
    char name_buf[256];

    if (strcmp(type, "method") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            SymKind kind = in_class ? SYM_METHOD : SYM_FUNCTION;
            symbollist_push_def(out, name_buf, kind, sl, el, NULL);
        }
    }

    if (strcmp(type, "singleton_method") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_METHOD, sl, el, NULL);
        }
    }

    if (strcmp(type, "class") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_CLASS, sl, el, NULL);
        }
        /* recurse into class body */
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                ruby_walk(ts_node_child(body, j), src, out, 1);
        }
        return;
    }

    if (strcmp(type, "module") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_MODULE, sl, el, NULL);
        }
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                ruby_walk(ts_node_child(body, j), src, out, 1);
        }
        return;
    }

    if (strcmp(type, "call") == 0) {
        TSNode method = ts_node_child_by_field_name(node, "method", 6);
        if (!ts_node_is_null(method)) {
            extract_name(method, src, name_buf, sizeof(name_buf));
            /* skip require/require_relative (already handled in deps) */
            if (strcmp(name_buf, "require") != 0 &&
                strcmp(name_buf, "require_relative") != 0) {
                int line = (int)ts_node_start_point(method).row + 1;
                symbollist_push_ref(out, name_buf, REF_CALL, line);
            }
        }
    }

    uint32_t cc = ts_node_child_count(node);
    for (uint32_t i = 0; i < cc; i++)
        ruby_walk(ts_node_child(node, i), src, out, in_class);
}

static int ruby_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    ruby_walk(root, src, out, 0);
    return 0;
}

const LangDriver lang_ruby_driver = {
    .name            = "ruby",
    .extensions      = ruby_extensions,
    .get_language    = tree_sitter_ruby,
    .extract_deps    = ruby_extract_deps,
    .extract_symbols = ruby_extract_symbols,
};
