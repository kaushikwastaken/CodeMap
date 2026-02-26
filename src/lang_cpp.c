/*
 * C++ language driver for CodeMap.
 *
 * Uses tree-sitter-cpp to extract:
 *   - #include dependencies (same as C)
 *   - class, struct, enum, namespace definitions
 *   - function/method definitions and call references
 */
#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_cpp(void);

static const char *const cpp_extensions[] = {
    ".cpp", ".cc", ".cxx", ".hpp", ".hxx", ".hh", NULL
};

static void extract_name(TSNode node, const char *src, char *buf, size_t bufsz) {
    uint32_t s = ts_node_start_byte(node);
    uint32_t e = ts_node_end_byte(node);
    size_t len = e - s;
    if (len >= bufsz) len = bufsz - 1;
    memcpy(buf, src + s, len);
    buf[len] = '\0';
}

static int cpp_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t cc = ts_node_child_count(root);
    for (uint32_t i = 0; i < cc; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "preproc_include") == 0) {
            TSNode path_node = ts_node_child_by_field_name(child, "path", 4);
            if (ts_node_is_null(path_node)) continue;

            const char *pt = ts_node_type(path_node);
            uint32_t start = ts_node_start_byte(path_node);
            uint32_t end = ts_node_end_byte(path_node);
            int line = (int)ts_node_start_point(path_node).row + 1;

            DepKind kind;
            uint32_t ts, te;
            if (strcmp(pt, "string_literal") == 0) {
                kind = DEP_LOCAL; ts = start + 1; te = end - 1;
            } else if (strcmp(pt, "system_lib_string") == 0) {
                kind = DEP_SYSTEM; ts = start + 1; te = end - 1;
            } else continue;

            size_t len = te - ts;
            char buf[512];
            if (len >= sizeof(buf)) len = sizeof(buf) - 1;
            memcpy(buf, src + ts, len);
            buf[len] = '\0';
            deplist_push(out, buf, kind, line);
        }

        if (ts_node_child_count(child) > 0 && strcmp(type, "preproc_include") != 0)
            cpp_extract_deps(child, src, out);
    }
    return 0;
}

static void cpp_walk(TSNode node, const char *src, SymbolList *out) {
    const char *type = ts_node_type(node);
    char name_buf[256];

    if (strcmp(type, "function_definition") == 0) {
        TSNode declarator = ts_node_child_by_field_name(node, "declarator", 10);
        if (!ts_node_is_null(declarator)) {
            TSNode name_node = ts_node_child_by_field_name(declarator, "declarator", 10);
            if (ts_node_is_null(name_node)) name_node = declarator;
            while (!ts_node_is_null(name_node) &&
                   strcmp(ts_node_type(name_node), "identifier") != 0 &&
                   strcmp(ts_node_type(name_node), "field_identifier") != 0 &&
                   strcmp(ts_node_type(name_node), "qualified_identifier") != 0 &&
                   strcmp(ts_node_type(name_node), "destructor_name") != 0) {
                TSNode inner = ts_node_child_by_field_name(name_node, "declarator", 10);
                if (ts_node_is_null(inner)) break;
                name_node = inner;
            }
            if (!ts_node_is_null(name_node)) {
                extract_name(name_node, src, name_buf, sizeof(name_buf));
                int sl = (int)ts_node_start_point(node).row + 1;
                int el = (int)ts_node_end_point(node).row + 1;

                TSNode ret = ts_node_child_by_field_name(node, "type", 4);
                uint32_t sig_s = ts_node_is_null(ret)
                    ? ts_node_start_byte(declarator) : ts_node_start_byte(ret);
                uint32_t sig_e = ts_node_end_byte(declarator);
                size_t sig_len = sig_e - sig_s;
                char sig_buf[1024];
                if (sig_len >= sizeof(sig_buf)) sig_len = sizeof(sig_buf) - 1;
                memcpy(sig_buf, src + sig_s, sig_len);
                sig_buf[sig_len] = '\0';
                for (size_t j = 0; j < sig_len; j++)
                    if (sig_buf[j] == '\n' || sig_buf[j] == '\r') sig_buf[j] = ' ';

                symbollist_push_def(out, name_buf, SYM_FUNCTION, sl, el, sig_buf);
            }
        }
    }

    if (strcmp(type, "class_specifier") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_CLASS, sl, el, NULL);
        }
    }

    if (strcmp(type, "struct_specifier") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_STRUCT, sl, el, NULL);
        }
    }

    if (strcmp(type, "enum_specifier") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_ENUM, sl, el, NULL);
        }
    }

    if (strcmp(type, "namespace_definition") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_NAMESPACE, sl, el, NULL);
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
        cpp_walk(ts_node_child(node, i), src, out);
}

static int cpp_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    cpp_walk(root, src, out);
    return 0;
}

const LangDriver lang_cpp_driver = {
    .name            = "cpp",
    .extensions      = cpp_extensions,
    .get_language    = tree_sitter_cpp,
    .extract_deps    = cpp_extract_deps,
    .extract_symbols = cpp_extract_symbols,
};
