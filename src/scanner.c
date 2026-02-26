#include "codemap.h"
#include <dirent.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int count_lines(const char *buf, size_t len) {
    if (len == 0) return 0;
    int count = 1;
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n') count++;
    }
    /* if file ends with newline, don't double-count */
    if (len > 0 && buf[len - 1] == '\n') count--;
    return count;
}

static const char *file_extension(const char *path) {
    const char *dot = strrchr(path, '.');
    if (!dot || dot == path) return "";
    return dot;
}

static int should_skip_dir(const char *name) {
    return (strcmp(name, ".") == 0 ||
            strcmp(name, "..") == 0 ||
            strcmp(name, ".git") == 0 ||
            strcmp(name, "node_modules") == 0 ||
            strcmp(name, "__pycache__") == 0 ||
            strcmp(name, ".build") == 0 ||
            strcmp(name, ".venv") == 0 ||
            strcmp(name, "venv") == 0 ||
            strcmp(name, ".mypy_cache") == 0 ||
            strcmp(name, ".pytest_cache") == 0 ||
            strcmp(name, ".tox") == 0 ||
            strcmp(name, "dist") == 0 ||
            strcmp(name, ".next") == 0 ||
            strcmp(name, ".nuxt") == 0 ||
            strcmp(name, ".cache") == 0 ||
            strcmp(name, "coverage") == 0 ||
            strcmp(name, ".idea") == 0 ||
            strcmp(name, ".vscode") == 0 ||
            strcmp(name, ".gradle") == 0 ||
            strcmp(name, ".eggs") == 0 ||
            strcmp(name, ".codemap") == 0);
}

static int scan_dir(const char *root_abs, const char *rel_prefix,
                    DepGraph *g) {
    char full_path[4096];
    snprintf(full_path, sizeof(full_path), "%s/%s", root_abs, rel_prefix);

    DIR *dir = opendir(full_path);
    if (!dir) {
        /* try without prefix (root case) */
        if (rel_prefix[0] == '\0') {
            dir = opendir(root_abs);
            if (!dir) return -1;
            snprintf(full_path, sizeof(full_path), "%s", root_abs);
        } else {
            return -1;
        }
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (should_skip_dir(ent->d_name)) continue;

        char rel_path[4096];
        if (rel_prefix[0] == '\0')
            snprintf(rel_path, sizeof(rel_path), "%s", ent->d_name);
        else
            snprintf(rel_path, sizeof(rel_path), "%s/%s",
                     rel_prefix, ent->d_name);

        char abs_path[4096];
        snprintf(abs_path, sizeof(abs_path), "%s/%s", root_abs, rel_path);

        struct stat st;
        if (stat(abs_path, &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            scan_dir(root_abs, rel_path, g);
            continue;
        }

        if (!S_ISREG(st.st_mode)) continue;

        const char *ext = file_extension(ent->d_name);
        const LangDriver *drv = lang_for_extension(ext);
        if (!drv) continue;

        /* read file */
        FILE *fp = fopen(abs_path, "r");
        if (!fp) continue;

        fseek(fp, 0, SEEK_END);
        long fsize = ftell(fp);
        fseek(fp, 0, SEEK_SET);

        if (fsize <= 0 || fsize > 10 * 1024 * 1024) {
            fclose(fp);
            continue;
        }

        char *src = malloc((size_t)fsize + 1);
        if (!src) { fclose(fp); continue; }
        size_t nread = fread(src, 1, (size_t)fsize, fp);
        fclose(fp);
        src[nread] = '\0';

        /* skip likely binary files (null bytes in first 8KB) */
        size_t check_len = nread < 8192 ? nread : 8192;
        int is_binary = 0;
        for (size_t b = 0; b < check_len; b++) {
            if (src[b] == '\0') { is_binary = 1; break; }
        }
        if (is_binary) { free(src); continue; }

        int lines = count_lines(src, nread);

        /* parse with tree-sitter */
        TSParser *parser = ts_parser_new();
        ts_parser_set_language(parser, drv->get_language());

        TSTree *tree = ts_parser_parse_string(parser, NULL, src, (uint32_t)nread);
        TSNode root = ts_tree_root_node(tree);

        DepList deps;
        deplist_init(&deps);
        drv->extract_deps(root, src, &deps);

        SymbolList symbols;
        symbollist_init(&symbols);
        drv->extract_symbols(root, src, &symbols);

        depgraph_add_file(g, rel_path, drv->name, lines, &deps, &symbols);

        ts_tree_delete(tree);
        ts_parser_delete(parser);
        free(src);
    }

    closedir(dir);
    return 0;
}

int codemap_scan(const char *root_path, DepGraph *out) {
    /* resolve to absolute path */
    char abs_path[4096];
    if (!realpath(root_path, abs_path)) {
        snprintf(abs_path, sizeof(abs_path), "%s", root_path);
    }

    /* strip trailing slash */
    size_t len = strlen(abs_path);
    while (len > 1 && abs_path[len - 1] == '/') abs_path[--len] = '\0';

    depgraph_init(out, abs_path);
    lang_register_defaults();

    return scan_dir(abs_path, "", out);
}
