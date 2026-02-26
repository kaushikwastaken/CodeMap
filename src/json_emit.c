#include "json_emit.h"
#include <string.h>

static void emit_escaped(FILE *out, const char *s) {
    fputc('"', out);
    for (; *s; s++) {
        switch (*s) {
        case '"':  fputs("\\\"", out); break;
        case '\\': fputs("\\\\", out); break;
        case '\n': fputs("\\n", out);  break;
        case '\r': fputs("\\r", out);  break;
        case '\t': fputs("\\t", out);  break;
        default:   fputc(*s, out);     break;
        }
    }
    fputc('"', out);
}

static const char *depkind_str(DepKind k) {
    return k == DEP_LOCAL ? "local" : "system";
}

static const char *symkind_str(SymKind k) {
    switch (k) {
    case SYM_FUNCTION:  return "function";
    case SYM_STRUCT:    return "struct";
    case SYM_ENUM:      return "enum";
    case SYM_TYPEDEF:   return "typedef";
    case SYM_MACRO:     return "macro";
    case SYM_VARIABLE:  return "variable";
    case SYM_CLASS:     return "class";
    case SYM_INTERFACE: return "interface";
    case SYM_TRAIT:     return "trait";
    case SYM_METHOD:    return "method";
    case SYM_MODULE:    return "module";
    case SYM_NAMESPACE: return "namespace";
    }
    return "unknown";
}

static const char *refkind_str(RefKind k) {
    switch (k) {
    case REF_CALL:      return "call";
    case REF_TYPE_USE:  return "type_use";
    case REF_MACRO_USE: return "macro_use";
    case REF_VAR_USE:   return "var_use";
    }
    return "unknown";
}

int json_emit_graph(FILE *out, const DepGraph *g) {
    fprintf(out, "{\n");
    fprintf(out, "  \"version\": 1,\n");
    fprintf(out, "  \"root\": ");
    emit_escaped(out, g->root_path);
    fprintf(out, ",\n");
    fprintf(out, "  \"files\": [\n");

    for (size_t i = 0; i < g->file_count; i++) {
        const FileNode *f = &g->files[i];
        fprintf(out, "    {\n");
        fprintf(out, "      \"path\": ");
        emit_escaped(out, f->path);
        fprintf(out, ",\n");
        fprintf(out, "      \"language\": ");
        emit_escaped(out, f->language);
        fprintf(out, ",\n");
        fprintf(out, "      \"lines\": %d,\n", f->line_count);

        /* dependencies */
        fprintf(out, "      \"dependencies\": [");
        for (size_t d = 0; d < f->deps.count; d++) {
            if (d > 0) fprintf(out, ",");
            fprintf(out, "\n        {\"target\": ");
            emit_escaped(out, f->deps.items[d].target);
            fprintf(out, ", \"kind\": \"%s\", \"line\": %d}",
                    depkind_str(f->deps.items[d].kind),
                    f->deps.items[d].line);
        }
        if (f->deps.count > 0) fprintf(out, "\n      ");
        fprintf(out, "],\n");

        /* symbols */
        fprintf(out, "      \"symbols\": {\n");

        /* definitions */
        fprintf(out, "        \"definitions\": [");
        for (size_t s = 0; s < f->symbols.def_count; s++) {
            const SymDef *sd = &f->symbols.defs[s];
            if (s > 0) fprintf(out, ",");
            fprintf(out, "\n          {\"name\": ");
            emit_escaped(out, sd->name);
            fprintf(out, ", \"kind\": \"%s\", \"line\": %d, \"end_line\": %d",
                    symkind_str(sd->kind), sd->line, sd->end_line);
            if (sd->signature) {
                fprintf(out, ", \"signature\": ");
                emit_escaped(out, sd->signature);
            }
            fprintf(out, "}");
        }
        if (f->symbols.def_count > 0) fprintf(out, "\n        ");
        fprintf(out, "],\n");

        /* references */
        fprintf(out, "        \"references\": [");
        for (size_t r = 0; r < f->symbols.ref_count; r++) {
            const SymRef *sr = &f->symbols.refs[r];
            if (r > 0) fprintf(out, ",");
            fprintf(out, "\n          {\"name\": ");
            emit_escaped(out, sr->name);
            fprintf(out, ", \"kind\": \"%s\", \"line\": %d}",
                    refkind_str(sr->kind), sr->line);
        }
        if (f->symbols.ref_count > 0) fprintf(out, "\n        ");
        fprintf(out, "]\n");

        fprintf(out, "      }\n");
        fprintf(out, "    }%s\n", (i + 1 < g->file_count) ? "," : "");
    }

    fprintf(out, "  ]\n");
    fprintf(out, "}\n");
    return 0;
}

int json_emit_full(FILE *out, const DepGraph *g, const CallGraph *cg) {
    fprintf(out, "{\n");
    fprintf(out, "  \"version\": 1,\n");
    fprintf(out, "  \"root\": ");
    emit_escaped(out, g->root_path);
    fprintf(out, ",\n");
    fprintf(out, "  \"files\": [\n");

    for (size_t i = 0; i < g->file_count; i++) {
        const FileNode *f = &g->files[i];
        fprintf(out, "    {\n");
        fprintf(out, "      \"path\": ");
        emit_escaped(out, f->path);
        fprintf(out, ",\n");
        fprintf(out, "      \"language\": ");
        emit_escaped(out, f->language);
        fprintf(out, ",\n");
        fprintf(out, "      \"lines\": %d,\n", f->line_count);

        fprintf(out, "      \"dependencies\": [");
        for (size_t d = 0; d < f->deps.count; d++) {
            if (d > 0) fprintf(out, ",");
            fprintf(out, "\n        {\"target\": ");
            emit_escaped(out, f->deps.items[d].target);
            fprintf(out, ", \"kind\": \"%s\", \"line\": %d}",
                    depkind_str(f->deps.items[d].kind),
                    f->deps.items[d].line);
        }
        if (f->deps.count > 0) fprintf(out, "\n      ");
        fprintf(out, "],\n");

        fprintf(out, "      \"symbols\": {\n");

        fprintf(out, "        \"definitions\": [");
        for (size_t s = 0; s < f->symbols.def_count; s++) {
            const SymDef *sd = &f->symbols.defs[s];
            if (s > 0) fprintf(out, ",");
            fprintf(out, "\n          {\"name\": ");
            emit_escaped(out, sd->name);
            fprintf(out, ", \"kind\": \"%s\", \"line\": %d, \"end_line\": %d",
                    symkind_str(sd->kind), sd->line, sd->end_line);
            if (sd->signature) {
                fprintf(out, ", \"signature\": ");
                emit_escaped(out, sd->signature);
            }
            fprintf(out, "}");
        }
        if (f->symbols.def_count > 0) fprintf(out, "\n        ");
        fprintf(out, "],\n");

        fprintf(out, "        \"references\": [");
        for (size_t r = 0; r < f->symbols.ref_count; r++) {
            const SymRef *sr = &f->symbols.refs[r];
            if (r > 0) fprintf(out, ",");
            fprintf(out, "\n          {\"name\": ");
            emit_escaped(out, sr->name);
            fprintf(out, ", \"kind\": \"%s\", \"line\": %d}",
                    refkind_str(sr->kind), sr->line);
        }
        if (f->symbols.ref_count > 0) fprintf(out, "\n        ");
        fprintf(out, "]\n");

        fprintf(out, "      }\n");
        fprintf(out, "    }%s\n", (i + 1 < g->file_count) ? "," : "");
    }

    fprintf(out, "  ],\n");

    /* call graph */
    callgraph_emit_json(out, cg, g);
    fprintf(out, "\n}\n");
    return 0;
}
