#include "codemap.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(cond, msg) do { \
    tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "  FAIL: %s (line %d)\n", msg, __LINE__); \
    } else { \
        tests_passed++; \
    } \
} while (0)

static const FileNode *find_file(const DepGraph *g, const char *suffix) {
    for (size_t i = 0; i < g->file_count; i++) {
        size_t plen = strlen(g->files[i].path);
        size_t slen = strlen(suffix);
        if (plen >= slen &&
            strcmp(g->files[i].path + plen - slen, suffix) == 0)
            return &g->files[i];
    }
    return NULL;
}

static int has_dep(const FileNode *f, const char *target, DepKind kind) {
    for (size_t i = 0; i < f->deps.count; i++) {
        if (strcmp(f->deps.items[i].target, target) == 0 &&
            f->deps.items[i].kind == kind)
            return 1;
    }
    return 0;
}

static void test_fixture_scan(void) {
    printf("test_fixture_scan:\n");

    DepGraph g;
    int rc = codemap_scan("tests/fixtures/simple_project", &g);
    ASSERT(rc == 0, "scan should succeed");
    ASSERT(g.file_count == 6, "should find 6 files (3 .c + 3 .h)");

    /* check main.c deps */
    const FileNode *main_f = find_file(&g, "src/main.c");
    ASSERT(main_f != NULL, "should find src/main.c");
    if (main_f) {
        ASSERT(has_dep(main_f, "parser.h", DEP_LOCAL),
               "main.c should include parser.h");
        ASSERT(has_dep(main_f, "stdio.h", DEP_SYSTEM),
               "main.c should include <stdio.h>");
        ASSERT(has_dep(main_f, "stdlib.h", DEP_SYSTEM),
               "main.c should include <stdlib.h>");
    }

    /* check parser.c deps */
    const FileNode *parser_f = find_file(&g, "src/parser.c");
    ASSERT(parser_f != NULL, "should find src/parser.c");
    if (parser_f) {
        ASSERT(has_dep(parser_f, "parser.h", DEP_LOCAL),
               "parser.c should include parser.h");
        ASSERT(has_dep(parser_f, "utils.h", DEP_LOCAL),
               "parser.c should include utils.h");
    }

    /* check that all files have language == "c" */
    for (size_t i = 0; i < g.file_count; i++) {
        ASSERT(strcmp(g.files[i].language, "c") == 0,
               "all files should be language 'c'");
    }

    /* check line counts are positive */
    for (size_t i = 0; i < g.file_count; i++) {
        ASSERT(g.files[i].line_count > 0, "line count should be positive");
    }

    depgraph_free(&g);
    printf("  %d/%d assertions passed\n\n", tests_passed, tests_run);
}

static void test_symbol_extraction(void) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_symbol_extraction:\n");

    DepGraph g;
    codemap_scan("tests/fixtures/simple_project", &g);

    const FileNode *parser_f = find_file(&g, "src/parser.c");
    ASSERT(parser_f != NULL, "should find parser.c");
    if (parser_f) {
        ASSERT(parser_f->symbols.def_count >= 3,
               "parser.c should define at least 3 functions");

        /* check for known function definitions */
        int found_create = 0, found_destroy = 0, found_run = 0;
        for (size_t i = 0; i < parser_f->symbols.def_count; i++) {
            if (strcmp(parser_f->symbols.defs[i].name, "parser_create") == 0)
                found_create = 1;
            if (strcmp(parser_f->symbols.defs[i].name, "parser_destroy") == 0)
                found_destroy = 1;
            if (strcmp(parser_f->symbols.defs[i].name, "parser_run") == 0)
                found_run = 1;
        }
        ASSERT(found_create, "should find parser_create definition");
        ASSERT(found_destroy, "should find parser_destroy definition");
        ASSERT(found_run, "should find parser_run definition");

        /* check for call references */
        int found_malloc_call = 0, found_utils_clamp = 0;
        for (size_t i = 0; i < parser_f->symbols.ref_count; i++) {
            if (strcmp(parser_f->symbols.refs[i].name, "malloc") == 0)
                found_malloc_call = 1;
            if (strcmp(parser_f->symbols.refs[i].name, "utils_clamp") == 0)
                found_utils_clamp = 1;
        }
        ASSERT(found_malloc_call, "should find malloc call reference");
        ASSERT(found_utils_clamp, "should find utils_clamp call reference");
    }

    depgraph_free(&g);
    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

int main(void) {
    test_fixture_scan();
    test_symbol_extraction();

    printf("=== Scanner tests: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
