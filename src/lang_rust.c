/*
 * Rust language driver for CodeMap.
 *
 * Extracts: use/mod dependencies, fn/impl/struct/enum/trait defs, calls.
 */
#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_rust(void);

static const char *const rust_extensions[] = {".rs", NULL};

static void extract_name(TSNode node, const char *src, char *buf, size_t bufsz) {
    uint32_t s = ts_node_start_byte(node);
    uint32_t e = ts_node_end_byte(node);
    size_t len = e - s;
    if (len >= bufsz) len = bufsz - 1;
    memcpy(buf, src + s, len);
    buf[len] = '\0';
}

static int rust_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t cc = ts_node_child_count(root);
    for (uint32_t i = 0; i < cc; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "use_declaration") == 0) {
            /* use foo::bar; or use foo::bar::{Baz, Qux}; */
            TSNode arg = ts_node_child_by_field_name(child, "argument", 8);
            if (!ts_node_is_null(arg)) {
                char buf[512];
                extract_name(arg, src, buf, sizeof(buf));
                int line = (int)ts_node_start_point(child).row + 1;
                deplist_push(out, buf, DEP_LOCAL, line);
            }
        }

        if (strcmp(type, "mod_item") == 0) {
            /* mod foo; (external module reference) */
            TSNode nm = ts_node_child_by_field_name(child, "name", 4);
            TSNode body = ts_node_child_by_field_name(child, "body", 4);
            if (!ts_node_is_null(nm) && ts_node_is_null(body)) {
                char buf[512];
                extract_name(nm, src, buf, sizeof(buf));
                int line = (int)ts_node_start_point(child).row + 1;
                deplist_push(out, buf, DEP_LOCAL, line);
            }
        }

        if (strcmp(type, "extern_crate_declaration") == 0) {
            TSNode nm = ts_node_child_by_field_name(child, "name", 4);
            if (!ts_node_is_null(nm)) {
                char buf[512];
                extract_name(nm, src, buf, sizeof(buf));
                int line = (int)ts_node_start_point(child).row + 1;
                deplist_push(out, buf, DEP_SYSTEM, line);
            }
        }

        if (ts_node_child_count(child) > 0)
            rust_extract_deps(child, src, out);
    }
    return 0;
}

static void rust_walk(TSNode node, const char *src, SymbolList *out,
                      int in_impl) {
    const char *type = ts_node_type(node);
    char name_buf[256];

    if (strcmp(type, "function_item") == 0) {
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

            SymKind kind = in_impl ? SYM_METHOD : SYM_FUNCTION;
            symbollist_push_def(out, name_buf, kind, sl, el,
                                sig_buf[0] ? sig_buf : NULL);
        }
    }

    if (strcmp(type, "struct_item") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_STRUCT, sl, el, NULL);
        }
    }

    if (strcmp(type, "enum_item") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_ENUM, sl, el, NULL);
        }
    }

    if (strcmp(type, "trait_item") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_TRAIT, sl, el, NULL);
        }
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                rust_walk(ts_node_child(body, j), src, out, 1);
        }
        return;
    }

    if (strcmp(type, "impl_item") == 0) {
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                rust_walk(ts_node_child(body, j), src, out, 1);
        }
        return;
    }

    if (strcmp(type, "type_item") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_TYPEDEF, sl, sl, NULL);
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

    if (strcmp(type, "macro_invocation") == 0) {
        TSNode macro = ts_node_child_by_field_name(node, "macro", 5);
        if (!ts_node_is_null(macro)) {
            extract_name(macro, src, name_buf, sizeof(name_buf));
            int line = (int)ts_node_start_point(macro).row + 1;
            symbollist_push_ref(out, name_buf, REF_MACRO_USE, line);
        }
    }

    uint32_t cc = ts_node_child_count(node);
    for (uint32_t i = 0; i < cc; i++)
        rust_walk(ts_node_child(node, i), src, out, in_impl);
}

static int rust_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    rust_walk(root, src, out, 0);
    return 0;
}

const LangDriver lang_rust_driver = {
    .name            = "rust",
    .extensions      = rust_extensions,
    .get_language    = tree_sitter_rust,
    .extract_deps    = rust_extract_deps,
    .extract_symbols = rust_extract_symbols,
};
