#include "codemap.h"
#include "git_analysis.h"
#include <stdio.h>
#include <string.h>

static void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s <directory> [options]\n", prog);
    fprintf(stderr, "\nScans a codebase and emits structural analysis as JSON.\n");
    fprintf(stderr, "\nOptions:\n");
    fprintf(stderr, "  --cycles    Print detected dependency cycles to stderr\n");
    fprintf(stderr, "  --git       Include git history analysis in output\n");
    fprintf(stderr, "  --git-only  Only emit git history analysis (no scan)\n");
    fprintf(stderr, "  --help      Show this help message\n");
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    const char *dir = NULL;
    int show_cycles = 0;
    int include_git = 0;
    int git_only = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--cycles") == 0) {
            show_cycles = 1;
        } else if (strcmp(argv[i], "--git") == 0) {
            include_git = 1;
        } else if (strcmp(argv[i], "--git-only") == 0) {
            git_only = 1;
        } else if (!dir) {
            dir = argv[i];
        } else {
            fprintf(stderr, "Error: unexpected argument '%s'\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!dir) {
        fprintf(stderr, "Error: no directory specified\n");
        print_usage(argv[0]);
        return 1;
    }

    if (git_only) {
        GitAnalysis ga;
        if (git_analyze(dir, &ga, 0, NULL) != 0) {
            fprintf(stderr, "Error: failed to analyze git history for '%s'\n", dir);
            return 1;
        }
        git_analysis_emit_json(stdout, &ga);
        git_analysis_free(&ga);
        return 0;
    }

    DepGraph graph;
    if (codemap_scan(dir, &graph) != 0) {
        fprintf(stderr, "Error: failed to scan '%s'\n", dir);
        return 1;
    }

    if (show_cycles) {
        SCCList cycles = depgraph_find_cycles(&graph);
        if (cycles.count > 0) {
            fprintf(stderr, "Detected %zu dependency cycle(s):\n", cycles.count);
            for (size_t i = 0; i < cycles.count; i++) {
                fprintf(stderr, "  Cycle %zu: ", i + 1);
                for (size_t j = 0; j < cycles.components[i].count; j++) {
                    int idx = cycles.components[i].members[j];
                    fprintf(stderr, "%s%s", graph.files[idx].path,
                            j + 1 < cycles.components[i].count ? " <-> " : "");
                }
                fprintf(stderr, "\n");
            }
        } else {
            fprintf(stderr, "No dependency cycles detected.\n");
        }
        scclist_free(&cycles);
    }

    CallGraph cg;
    callgraph_init(&cg);
    callgraph_build(&cg, &graph);

    if (include_git) {
        GitAnalysis ga;
        if (git_analyze(dir, &ga, 0, NULL) == 0) {
            /* emit combined: scan + git on separate streams */
            /* for now: emit scan JSON, then git JSON to stderr */
            json_emit_full(stdout, &graph, &cg);
            fprintf(stderr, "---GIT_JSON_START---\n");
            git_analysis_emit_json(stderr, &ga);
            fprintf(stderr, "---GIT_JSON_END---\n");
            git_analysis_free(&ga);
        } else {
            fprintf(stderr, "Warning: git analysis failed, emitting scan only\n");
            json_emit_full(stdout, &graph, &cg);
        }
    } else {
        json_emit_full(stdout, &graph, &cg);
    }

    callgraph_free(&cg);
    depgraph_free(&graph);
    return 0;
}
