/*
 * Java language driver for CodeMap.
 *
 * Extracts: import dependencies, class/interface/enum/method defs, calls.
 */
#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_java(void);

static const char *const java_extensions[] = {".java", NULL};

static void extract_name(TSNode node, const char *src, char *buf, size_t bufsz) {
    uint32_t s = ts_node_start_byte(node);
    uint32_t e = ts_node_end_byte(node);
    size_t len = e - s;
    if (len >= bufsz) len = bufsz - 1;
    memcpy(buf, src + s, len);
    buf[len] = '\0';
}

static int java_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t cc = ts_node_child_count(root);
    for (uint32_t i = 0; i < cc; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "import_declaration") == 0) {
            /* import com.foo.Bar; or import com.foo.*; */
            uint32_t start = ts_node_start_byte(child);
            uint32_t end = ts_node_end_byte(child);
            size_t len = end - start;
            char raw[512];
            if (len >= sizeof(raw)) len = sizeof(raw) - 1;
            memcpy(raw, src + start, len);
            raw[len] = '\0';

            /* strip "import " and trailing ";" */
            char *p = raw;
            if (strncmp(p, "import ", 7) == 0) p += 7;
            if (strncmp(p, "static ", 7) == 0) p += 7;
            size_t plen = strlen(p);
            while (plen > 0 && (p[plen-1] == ';' || p[plen-1] == ' '
                                || p[plen-1] == '\n')) p[--plen] = '\0';

            int line = (int)ts_node_start_point(child).row + 1;
            deplist_push(out, p, DEP_LOCAL, line);
        }
    }
    return 0;
}

static void java_walk(TSNode node, const char *src, SymbolList *out,
                      int in_class) {
    const char *type = ts_node_type(node);
    char name_buf[256];

    if (strcmp(type, "class_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_CLASS, sl, el, NULL);
        }
        /* recurse into body */
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                java_walk(ts_node_child(body, j), src, out, 1);
        }
        return;
    }

    if (strcmp(type, "interface_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_INTERFACE, sl, el, NULL);
        }
        TSNode body = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(body)) {
            uint32_t bcc = ts_node_child_count(body);
            for (uint32_t j = 0; j < bcc; j++)
                java_walk(ts_node_child(body, j), src, out, 1);
        }
        return;
    }

    if (strcmp(type, "enum_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_ENUM, sl, el, NULL);
        }
        return;
    }

    if (strcmp(type, "method_declaration") == 0 ||
        strcmp(type, "constructor_declaration") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int sl = (int)ts_node_start_point(node).row + 1;
            int el = (int)ts_node_end_point(node).row + 1;

            TSNode params = ts_node_child_by_field_name(node, "parameters", 10);
            char sig_buf[1024] = {0};
            if (!ts_node_is_null(params)) {
                TSNode ret = ts_node_child_by_field_name(node, "type", 4);
                uint32_t sig_s = ts_node_is_null(ret)
                    ? ts_node_start_byte(nm) : ts_node_start_byte(ret);
                uint32_t sig_e = ts_node_end_byte(params);
                size_t sig_len = sig_e - sig_s;
                if (sig_len >= sizeof(sig_buf)) sig_len = sizeof(sig_buf) - 1;
                memcpy(sig_buf, src + sig_s, sig_len);
                sig_buf[sig_len] = '\0';
                for (size_t j = 0; j < sig_len; j++)
                    if (sig_buf[j] == '\n' || sig_buf[j] == '\r') sig_buf[j] = ' ';
            }

            SymKind kind = in_class ? SYM_METHOD : SYM_FUNCTION;
            symbollist_push_def(out, name_buf, kind, sl, el,
                                sig_buf[0] ? sig_buf : NULL);
        }
    }

    if (strcmp(type, "method_invocation") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int line = (int)ts_node_start_point(nm).row + 1;
            symbollist_push_ref(out, name_buf, REF_CALL, line);
        }
    }

    if (strcmp(type, "object_creation_expression") == 0) {
        TSNode nm = ts_node_child_by_field_name(node, "type", 4);
        if (!ts_node_is_null(nm)) {
            extract_name(nm, src, name_buf, sizeof(name_buf));
            int line = (int)ts_node_start_point(nm).row + 1;
            symbollist_push_ref(out, name_buf, REF_TYPE_USE, line);
        }
    }

    uint32_t cc = ts_node_child_count(node);
    for (uint32_t i = 0; i < cc; i++)
        java_walk(ts_node_child(node, i), src, out, in_class);
}

static int java_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    java_walk(root, src, out, 0);
    return 0;
}

const LangDriver lang_java_driver = {
    .name            = "java",
    .extensions      = java_extensions,
    .get_language    = tree_sitter_java,
    .extract_deps    = java_extract_deps,
    .extract_symbols = java_extract_symbols,
};
