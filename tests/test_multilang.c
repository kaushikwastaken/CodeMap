/*
 * Multi-language scanner tests — validates each language driver against
 * real fixture files to ensure correct extraction of deps, symbols, and refs.
 */
#include "codemap.h"
#include <stdio.h>
#include <string.h>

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

static int has_def_kind(const FileNode *f, const char *name, SymKind kind) {
    for (size_t i = 0; i < f->symbols.def_count; i++) {
        if (strcmp(f->symbols.defs[i].name, name) == 0 &&
            f->symbols.defs[i].kind == kind)
            return 1;
    }
    return 0;
}

static int has_ref_kind(const FileNode *f, const char *name, RefKind kind) {
    for (size_t i = 0; i < f->symbols.ref_count; i++) {
        if (strcmp(f->symbols.refs[i].name, name) == 0 &&
            f->symbols.refs[i].kind == kind)
            return 1;
    }
    return 0;
}

static int has_dep(const FileNode *f, const char *target) {
    for (size_t i = 0; i < f->deps.count; i++) {
        if (strcmp(f->deps.items[i].target, target) == 0)
            return 1;
    }
    return 0;
}

static void test_python_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_python_driver:\n");

    const FileNode *app = find_file(g, "src/app.py");
    ASSERT(app != NULL, "should find src/app.py");
    ASSERT(strcmp(app->language, "python") == 0, "language should be python");

    if (app) {
        ASSERT(has_dep(app, "os"), "should import os");
        ASSERT(has_dep(app, "lib.helper"), "should import from lib.helper");
        ASSERT(has_def_kind(app, "App", SYM_CLASS), "should define App class");
        ASSERT(has_def_kind(app, "__init__", SYM_METHOD), "should define __init__ method");
        ASSERT(has_def_kind(app, "run", SYM_METHOD), "should define run method");
        ASSERT(has_def_kind(app, "main", SYM_FUNCTION), "should define main function");
        ASSERT(has_ref_kind(app, "compute", REF_CALL), "should call compute");
    }

    const FileNode *helper = find_file(g, "lib/helper.py");
    ASSERT(helper != NULL, "should find lib/helper.py");
    if (helper) {
        ASSERT(has_def_kind(helper, "compute", SYM_FUNCTION), "should define compute");
        ASSERT(has_def_kind(helper, "validate", SYM_FUNCTION), "should define validate");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_javascript_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_javascript_driver:\n");

    const FileNode *server = find_file(g, "src/server.js");
    ASSERT(server != NULL, "should find src/server.js");
    ASSERT(strcmp(server->language, "javascript") == 0, "language should be javascript");

    if (server) {
        ASSERT(has_dep(server, "./handler"), "should import from ./handler");
        ASSERT(has_dep(server, "http"), "should require http");
        ASSERT(has_def_kind(server, "Server", SYM_CLASS), "should define Server class");
        ASSERT(has_def_kind(server, "createServer", SYM_FUNCTION),
               "should define createServer");
        ASSERT(has_ref_kind(server, "createHandler", REF_CALL),
               "should call createHandler");
    }

    const FileNode *handler = find_file(g, "src/handler.js");
    ASSERT(handler != NULL, "should find src/handler.js");
    if (handler) {
        ASSERT(has_def_kind(handler, "createHandler", SYM_FUNCTION),
               "should define createHandler");
        ASSERT(has_def_kind(handler, "processRequest", SYM_FUNCTION),
               "should define processRequest (arrow fn)");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_rust_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_rust_driver:\n");

    const FileNode *main_rs = find_file(g, "src/main.rs");
    ASSERT(main_rs != NULL, "should find src/main.rs");
    ASSERT(strcmp(main_rs->language, "rust") == 0, "language should be rust");

    if (main_rs) {
        ASSERT(has_dep(main_rs, "std::io"), "should use std::io");
        ASSERT(has_dep(main_rs, "config"), "should have mod config");
        ASSERT(has_def_kind(main_rs, "AppState", SYM_STRUCT),
               "should define AppState struct");
        ASSERT(has_def_kind(main_rs, "Command", SYM_ENUM),
               "should define Command enum");
        ASSERT(has_def_kind(main_rs, "Runnable", SYM_TRAIT),
               "should define Runnable trait");
        ASSERT(has_def_kind(main_rs, "run", SYM_METHOD),
               "should define run method");
        ASSERT(has_def_kind(main_rs, "main", SYM_FUNCTION),
               "should define main function");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_java_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_java_driver:\n");

    const FileNode *svc = find_file(g, "src/Service.java");
    ASSERT(svc != NULL, "should find src/Service.java");
    ASSERT(strcmp(svc->language, "java") == 0, "language should be java");

    if (svc) {
        ASSERT(has_dep(svc, "java.util.List"), "should import java.util.List");
        ASSERT(has_dep(svc, "java.util.ArrayList"),
               "should import java.util.ArrayList");
        ASSERT(has_def_kind(svc, "Service", SYM_CLASS),
               "should define Service class");
        ASSERT(has_def_kind(svc, "getName", SYM_METHOD),
               "should define getName method");
        ASSERT(has_def_kind(svc, "process", SYM_METHOD),
               "should define process method");
        ASSERT(has_def_kind(svc, "transform", SYM_METHOD),
               "should define transform method");
        ASSERT(has_def_kind(svc, "Processor", SYM_INTERFACE),
               "should define Processor interface");
        ASSERT(has_def_kind(svc, "Status", SYM_ENUM),
               "should define Status enum");
        ASSERT(has_ref_kind(svc, "transform", REF_CALL),
               "should call transform");
        ASSERT(has_ref_kind(svc, "add", REF_CALL), "should call add");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_go_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_go_driver:\n");

    const FileNode *main_go = find_file(g, "src/main.go");
    ASSERT(main_go != NULL, "should find src/main.go");
    ASSERT(strcmp(main_go->language, "go") == 0, "language should be go");

    if (main_go) {
        ASSERT(has_dep(main_go, "fmt"), "should import fmt");
        ASSERT(has_dep(main_go, "strings"), "should import strings");
        ASSERT(has_def_kind(main_go, "Config", SYM_STRUCT),
               "should define Config struct");
        ASSERT(has_def_kind(main_go, "Runner", SYM_INTERFACE),
               "should define Runner interface");
        ASSERT(has_def_kind(main_go, "NewConfig", SYM_FUNCTION),
               "should define NewConfig function");
        ASSERT(has_def_kind(main_go, "Run", SYM_METHOD),
               "should define Run method");
        ASSERT(has_def_kind(main_go, "main", SYM_FUNCTION),
               "should define main function");
        ASSERT(has_ref_kind(main_go, "NewConfig", REF_CALL),
               "should call NewConfig");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_ruby_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_ruby_driver:\n");

    const FileNode *app = find_file(g, "src/app.rb");
    ASSERT(app != NULL, "should find src/app.rb");
    ASSERT(strcmp(app->language, "ruby") == 0, "language should be ruby");

    if (app) {
        ASSERT(has_dep(app, "json"), "should require json");
        ASSERT(has_dep(app, "helper"), "should require_relative helper");
        ASSERT(has_def_kind(app, "MyApp", SYM_MODULE),
               "should define MyApp module");
        ASSERT(has_def_kind(app, "Application", SYM_CLASS),
               "should define Application class");
        ASSERT(has_def_kind(app, "initialize", SYM_METHOD),
               "should define initialize method");
        ASSERT(has_def_kind(app, "run", SYM_METHOD),
               "should define run method");
        ASSERT(has_def_kind(app, "main", SYM_FUNCTION),
               "should define main function");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_cpp_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_cpp_driver:\n");

    const FileNode *widget = find_file(g, "src/widget.cpp");
    ASSERT(widget != NULL, "should find src/widget.cpp");
    ASSERT(strcmp(widget->language, "cpp") == 0, "language should be cpp");

    if (widget) {
        ASSERT(has_dep(widget, "string"), "should include <string>");
        ASSERT(has_dep(widget, "vector"), "should include <vector>");
        ASSERT(has_dep(widget, "widget.hpp"), "should include widget.hpp");
        ASSERT(has_def_kind(widget, "Widget", SYM_CLASS),
               "should define Widget class");
        ASSERT(has_def_kind(widget, "Point", SYM_STRUCT),
               "should define Point struct");
        ASSERT(has_def_kind(widget, "Color", SYM_ENUM),
               "should define Color enum");
        ASSERT(has_def_kind(widget, "ui", SYM_NAMESPACE),
               "should define ui namespace");
        ASSERT(has_def_kind(widget, "init_widgets", SYM_FUNCTION),
               "should define init_widgets function");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_typescript_driver(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_typescript_driver:\n");

    const FileNode *types = find_file(g, "src/types.ts");
    ASSERT(types != NULL, "should find src/types.ts");
    ASSERT(strcmp(types->language, "typescript") == 0,
           "language should be typescript");

    if (types) {
        ASSERT(has_dep(types, "./config"), "should import from ./config");
        ASSERT(has_def_kind(types, "ApiResponse", SYM_INTERFACE),
               "should define ApiResponse interface");
        ASSERT(has_def_kind(types, "Handler", SYM_TYPEDEF),
               "should define Handler type alias");
        ASSERT(has_def_kind(types, "LogLevel", SYM_ENUM),
               "should define LogLevel enum");
        ASSERT(has_def_kind(types, "Logger", SYM_CLASS),
               "should define Logger class");
        ASSERT(has_def_kind(types, "createLogger", SYM_FUNCTION),
               "should define createLogger function");
    }

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

static void test_language_counts(const DepGraph *g) {
    int prev_run = tests_run, prev_pass = tests_passed;
    printf("test_language_counts:\n");

    int py = 0, js = 0, rs = 0, java = 0, go = 0, rb = 0, cpp = 0, ts = 0;
    for (size_t i = 0; i < g->file_count; i++) {
        if (strcmp(g->files[i].language, "python") == 0) py++;
        else if (strcmp(g->files[i].language, "javascript") == 0) js++;
        else if (strcmp(g->files[i].language, "rust") == 0) rs++;
        else if (strcmp(g->files[i].language, "java") == 0) java++;
        else if (strcmp(g->files[i].language, "go") == 0) go++;
        else if (strcmp(g->files[i].language, "ruby") == 0) rb++;
        else if (strcmp(g->files[i].language, "cpp") == 0) cpp++;
        else if (strcmp(g->files[i].language, "typescript") == 0) ts++;
    }

    ASSERT(py == 2, "should have 2 Python files");
    ASSERT(js == 2, "should have 2 JavaScript files");
    ASSERT(rs == 1, "should have 1 Rust file");
    ASSERT(java == 1, "should have 1 Java file");
    ASSERT(go == 1, "should have 1 Go file");
    ASSERT(rb == 1, "should have 1 Ruby file");
    ASSERT(cpp == 1, "should have 1 C++ file");
    ASSERT(ts == 1, "should have 1 TypeScript file");
    ASSERT(g->file_count == 10, "should have 10 total files");

    printf("  %d/%d assertions passed\n\n",
           tests_passed - prev_pass, tests_run - prev_run);
}

int main(void) {
    DepGraph g;
    int rc = codemap_scan("tests/fixtures/multilang", &g);
    if (rc != 0) {
        fprintf(stderr, "FATAL: scan failed\n");
        return 1;
    }

    test_language_counts(&g);
    test_python_driver(&g);
    test_javascript_driver(&g);
    test_rust_driver(&g);
    test_java_driver(&g);
    test_go_driver(&g);
    test_ruby_driver(&g);
    test_cpp_driver(&g);
    test_typescript_driver(&g);

    depgraph_free(&g);

    printf("=== Multi-language tests: %d/%d passed ===\n",
           tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
