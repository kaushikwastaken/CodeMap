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

static void test_cycle_detection(void) {
    printf("test_cycle_detection:\n");

    DepGraph g;
    codemap_scan("tests/fixtures/simple_project", &g);

    SCCList cycles = depgraph_find_cycles(&g);

    /*
     * Expected cycle: parser.c -> utils.h (via #include "utils.h")
     *                 utils.h  -> parser.h (via #include "parser.h")
     *                 parser.h -> types.h  (via #include "types.h")
     * But also: parser.c -> parser.h (via #include "parser.h")
     *
     * The actual SCC should include files that form mutual dependencies.
     * utils.h includes parser.h, and parser.c includes utils.h.
     * So the cycle is: parser.c <-> utils.h (through parser.h)
     */

    ASSERT(cycles.count >= 1, "should detect at least one cycle");

    if (cycles.count > 0) {
        /* print cycles for inspection */
        for (size_t i = 0; i < cycles.count; i++) {
            printf("  Cycle %zu (%zu files): ", i + 1,
                   cycles.components[i].count);
            for (size_t j = 0; j < cycles.components[i].count; j++) {
                int idx = cycles.components[i].members[j];
                printf("%s%s", g.files[idx].path,
                       j + 1 < cycles.components[i].count ? " <-> " : "");
            }
            printf("\n");
        }

        /* the largest cycle should contain the parser/utils files */
        int found_cycle_with_parser = 0;
        for (size_t i = 0; i < cycles.count; i++) {
            for (size_t j = 0; j < cycles.components[i].count; j++) {
                int idx = cycles.components[i].members[j];
                const char *p = g.files[idx].path;
                if (strstr(p, "parser") || strstr(p, "utils")) {
                    found_cycle_with_parser = 1;
                    break;
                }
            }
            if (found_cycle_with_parser) break;
        }
        ASSERT(found_cycle_with_parser,
               "cycle should involve parser or utils files");
    }

    scclist_free(&cycles);
    depgraph_free(&g);
    printf("  %d/%d assertions passed\n\n", tests_passed, tests_run);
}

static void test_no_false_cycles(void) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_no_false_cycles:\n");

    /*
     * main.c includes parser.h but nothing includes main.c.
     * So main.c should NOT be in any cycle.
     */
    DepGraph g;
    codemap_scan("tests/fixtures/simple_project", &g);

    SCCList cycles = depgraph_find_cycles(&g);

    /* find main.c index */
    int main_idx = -1;
    for (size_t i = 0; i < g.file_count; i++) {
        if (strstr(g.files[i].path, "main.c")) {
            main_idx = (int)i;
            break;
        }
    }
    ASSERT(main_idx >= 0, "should find main.c");

    int main_in_cycle = 0;
    for (size_t i = 0; i < cycles.count; i++) {
        for (size_t j = 0; j < cycles.components[i].count; j++) {
            if (cycles.components[i].members[j] == main_idx) {
                main_in_cycle = 1;
                break;
            }
        }
    }
    ASSERT(!main_in_cycle, "main.c should NOT be in any cycle");

    scclist_free(&cycles);
    depgraph_free(&g);
    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_json_output(void) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_json_output:\n");

    DepGraph g;
    codemap_scan("tests/fixtures/simple_project", &g);

    /* emit JSON to a temp file and verify it's valid-ish */
    FILE *tmp = tmpfile();
    ASSERT(tmp != NULL, "tmpfile should succeed");
    if (tmp) {
        int rc = json_emit_graph(tmp, &g);
        ASSERT(rc == 0, "json_emit_graph should succeed");

        fseek(tmp, 0, SEEK_END);
        long sz = ftell(tmp);
        ASSERT(sz > 100, "JSON output should be non-trivial in size");

        /* read back and check for key fields */
        fseek(tmp, 0, SEEK_SET);
        char *buf = malloc((size_t)sz + 1);
        if (buf) {
            fread(buf, 1, (size_t)sz, tmp);
            buf[sz] = '\0';
            ASSERT(strstr(buf, "\"version\": 1") != NULL,
                   "JSON should contain version field");
            ASSERT(strstr(buf, "\"files\"") != NULL,
                   "JSON should contain files array");
            ASSERT(strstr(buf, "\"dependencies\"") != NULL,
                   "JSON should contain dependencies");
            ASSERT(strstr(buf, "\"definitions\"") != NULL,
                   "JSON should contain symbol definitions");
            ASSERT(strstr(buf, "\"references\"") != NULL,
                   "JSON should contain symbol references");
            free(buf);
        }
        fclose(tmp);
    }

    depgraph_free(&g);
    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

int main(void) {
    test_cycle_detection();
    test_no_false_cycles();
    test_json_output();

    printf("=== Graph tests: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
