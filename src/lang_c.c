#include "lang_driver.h"
#include <string.h>
#include <stdio.h>

extern const TSLanguage *tree_sitter_c(void);

static const char *const c_extensions[] = {".c", ".h", NULL};

/*
 * Extract #include dependencies from a C/C++ file.
 *
 * Walks the tree-sitter AST looking for preproc_include nodes, which have
 * the form:  #include "path" | #include <path>
 *
 * tree-sitter-c represents these as:
 *   (preproc_include path: (string_literal))      for "local.h"
 *   (preproc_include path: (system_lib_string))    for <system.h>
 */
static int c_extract_deps(TSNode root, const char *src, DepList *out) {
    uint32_t child_count = ts_node_child_count(root);

    for (uint32_t i = 0; i < child_count; i++) {
        TSNode child = ts_node_child(root, i);
        const char *type = ts_node_type(child);

        if (strcmp(type, "preproc_include") == 0) {
            TSNode path_node = ts_node_child_by_field_name(child, "path", 4);
            if (ts_node_is_null(path_node)) continue;

            const char *path_type = ts_node_type(path_node);
            uint32_t start = ts_node_start_byte(path_node);
            uint32_t end   = ts_node_end_byte(path_node);
            int line = (int)ts_node_start_point(path_node).row + 1;

            DepKind kind;
            uint32_t trim_start, trim_end;

            if (strcmp(path_type, "string_literal") == 0) {
                kind = DEP_LOCAL;
                trim_start = start + 1;  /* skip opening " */
                trim_end   = end - 1;    /* skip closing " */
            } else if (strcmp(path_type, "system_lib_string") == 0) {
                kind = DEP_SYSTEM;
                trim_start = start + 1;  /* skip opening < */
                trim_end   = end - 1;    /* skip closing > */
            } else {
                continue;
            }

            size_t len = trim_end - trim_start;
            char buf[512];
            if (len >= sizeof(buf)) len = sizeof(buf) - 1;
            memcpy(buf, src + trim_start, len);
            buf[len] = '\0';

            deplist_push(out, buf, kind, line);
        }

        /* recurse into children for nested preprocessor blocks */
        if (ts_node_child_count(child) > 0 &&
            strcmp(type, "preproc_include") != 0) {
            c_extract_deps(child, src, out);
        }
    }

    return 0;
}

/*
 * Extract function definitions and call-site references.
 *
 * Definitions: function_definition nodes
 * References:  call_expression nodes (the function being called)
 */
static void c_walk_symbols(TSNode node, const char *src, SymbolList *out) {
    const char *type = ts_node_type(node);

    if (strcmp(type, "function_definition") == 0) {
        /* find the declarator to get function name and signature */
        TSNode declarator = ts_node_child_by_field_name(node, "declarator", 10);
        if (!ts_node_is_null(declarator)) {
            /* drill into function_declarator -> declarator for the name */
            TSNode name_node = ts_node_child_by_field_name(declarator, "declarator", 10);
            if (ts_node_is_null(name_node))
                name_node = declarator;

            /* for pointer_declarator, drill further */
            while (!ts_node_is_null(name_node) &&
                   strcmp(ts_node_type(name_node), "identifier") != 0 &&
                   strcmp(ts_node_type(name_node), "field_identifier") != 0) {
                TSNode inner = ts_node_child_by_field_name(name_node, "declarator", 10);
                if (ts_node_is_null(inner)) break;
                name_node = inner;
            }

            if (!ts_node_is_null(name_node)) {
                uint32_t ns = ts_node_start_byte(name_node);
                uint32_t ne = ts_node_end_byte(name_node);
                size_t nlen = ne - ns;
                char name_buf[256];
                if (nlen >= sizeof(name_buf)) nlen = sizeof(name_buf) - 1;
                memcpy(name_buf, src + ns, nlen);
                name_buf[nlen] = '\0';

                /* build signature from the full declarator + return type */
                TSNode ret_type = ts_node_child_by_field_name(node, "type", 4);
                uint32_t sig_start = ts_node_is_null(ret_type)
                    ? ts_node_start_byte(declarator)
                    : ts_node_start_byte(ret_type);
                uint32_t sig_end = ts_node_end_byte(declarator);
                size_t sig_len = sig_end - sig_start;
                char sig_buf[1024];
                if (sig_len >= sizeof(sig_buf)) sig_len = sizeof(sig_buf) - 1;
                memcpy(sig_buf, src + sig_start, sig_len);
                sig_buf[sig_len] = '\0';
                /* collapse whitespace in signature */
                for (size_t j = 0; j < sig_len; j++) {
                    if (sig_buf[j] == '\n' || sig_buf[j] == '\r')
                        sig_buf[j] = ' ';
                }

                int start_line = (int)ts_node_start_point(node).row + 1;
                int end_line   = (int)ts_node_end_point(node).row + 1;

                symbollist_push_def(out, name_buf, SYM_FUNCTION,
                                    start_line, end_line, sig_buf);
            }
        }
    }

    /* Also extract function declarations (forward decls in headers) */
    if (strcmp(type, "declaration") == 0) {
        TSNode declarator = ts_node_child_by_field_name(node, "declarator", 10);
        if (!ts_node_is_null(declarator) &&
            strcmp(ts_node_type(declarator), "function_declarator") == 0) {
            TSNode name_node = ts_node_child_by_field_name(declarator, "declarator", 10);
            if (ts_node_is_null(name_node))
                name_node = declarator;

            while (!ts_node_is_null(name_node) &&
                   strcmp(ts_node_type(name_node), "identifier") != 0) {
                TSNode inner = ts_node_child_by_field_name(name_node, "declarator", 10);
                if (ts_node_is_null(inner)) break;
                name_node = inner;
            }

            if (!ts_node_is_null(name_node) &&
                strcmp(ts_node_type(name_node), "identifier") == 0) {
                uint32_t ns = ts_node_start_byte(name_node);
                uint32_t ne = ts_node_end_byte(name_node);
                size_t nlen = ne - ns;
                char name_buf[256];
                if (nlen >= sizeof(name_buf)) nlen = sizeof(name_buf) - 1;
                memcpy(name_buf, src + ns, nlen);
                name_buf[nlen] = '\0';

                TSNode ret_type = ts_node_child_by_field_name(node, "type", 4);
                uint32_t sig_start = ts_node_is_null(ret_type)
                    ? ts_node_start_byte(declarator)
                    : ts_node_start_byte(ret_type);
                uint32_t sig_end = ts_node_end_byte(declarator);
                size_t sig_len = sig_end - sig_start;
                char sig_buf[1024];
                if (sig_len >= sizeof(sig_buf)) sig_len = sizeof(sig_buf) - 1;
                memcpy(sig_buf, src + sig_start, sig_len);
                sig_buf[sig_len] = '\0';

                int line = (int)ts_node_start_point(node).row + 1;
                symbollist_push_def(out, name_buf, SYM_FUNCTION,
                                    line, line, sig_buf);
            }
        }
    }

    /* Also extract struct/typedef definitions */
    if (strcmp(type, "struct_specifier") == 0) {
        TSNode name_node = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(name_node)) {
            uint32_t ns = ts_node_start_byte(name_node);
            uint32_t ne = ts_node_end_byte(name_node);
            size_t nlen = ne - ns;
            char name_buf[256];
            if (nlen >= sizeof(name_buf)) nlen = sizeof(name_buf) - 1;
            memcpy(name_buf, src + ns, nlen);
            name_buf[nlen] = '\0';

            int line = (int)ts_node_start_point(node).row + 1;
            int end_line = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_STRUCT, line, end_line, NULL);
        }
    }

    if (strcmp(type, "enum_specifier") == 0) {
        TSNode name_node = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(name_node)) {
            uint32_t ns = ts_node_start_byte(name_node);
            uint32_t ne = ts_node_end_byte(name_node);
            size_t nlen = ne - ns;
            char name_buf[256];
            if (nlen >= sizeof(name_buf)) nlen = sizeof(name_buf) - 1;
            memcpy(name_buf, src + ns, nlen);
            name_buf[nlen] = '\0';

            int line = (int)ts_node_start_point(node).row + 1;
            int end_line = (int)ts_node_end_point(node).row + 1;
            symbollist_push_def(out, name_buf, SYM_ENUM, line, end_line, NULL);
        }
    }

    if (strcmp(type, "call_expression") == 0) {
        TSNode fn = ts_node_child_by_field_name(node, "function", 8);
        if (!ts_node_is_null(fn)) {
            uint32_t fs = ts_node_start_byte(fn);
            uint32_t fe = ts_node_end_byte(fn);
            size_t flen = fe - fs;
            char fn_buf[256];
            if (flen >= sizeof(fn_buf)) flen = sizeof(fn_buf) - 1;
            memcpy(fn_buf, src + fs, flen);
            fn_buf[flen] = '\0';

            int line = (int)ts_node_start_point(fn).row + 1;
            symbollist_push_ref(out, fn_buf, REF_CALL, line);
        }
    }

    /* recurse */
    uint32_t cc = ts_node_child_count(node);
    for (uint32_t i = 0; i < cc; i++) {
        c_walk_symbols(ts_node_child(node, i), src, out);
    }
}

static int c_extract_symbols(TSNode root, const char *src, SymbolList *out) {
    c_walk_symbols(root, src, out);
    return 0;
}

const LangDriver lang_c_driver = {
    .name            = "c",
    .extensions      = c_extensions,
    .get_language    = tree_sitter_c,
    .extract_deps    = c_extract_deps,
    .extract_symbols = c_extract_symbols,
};
