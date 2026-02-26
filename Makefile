CC       := cc
CFLAGS   := -Wall -Wextra -O2 -std=c11 \
            -Iinclude \
            -Ivendor/tree-sitter/lib/include \
            -Ivendor/tree-sitter/lib/src \
            $(shell pkg-config --cflags libgit2 2>/dev/null)
LDFLAGS  := $(shell pkg-config --libs libgit2 2>/dev/null)

# tree-sitter core
TS_SRC   := vendor/tree-sitter/lib/src/lib.c

# language grammars — parser.c (all) + scanner.c (some)
TS_LANGS := vendor/tree-sitter-c/src/parser.c \
            vendor/tree-sitter-cpp/src/parser.c \
            vendor/tree-sitter-cpp/src/scanner.c \
            vendor/tree-sitter-java/src/parser.c \
            vendor/tree-sitter-python/src/parser.c \
            vendor/tree-sitter-python/src/scanner.c \
            vendor/tree-sitter-javascript/src/parser.c \
            vendor/tree-sitter-javascript/src/scanner.c \
            vendor/tree-sitter-rust/src/parser.c \
            vendor/tree-sitter-rust/src/scanner.c \
            vendor/tree-sitter-go/src/parser.c \
            vendor/tree-sitter-ruby/src/parser.c \
            vendor/tree-sitter-ruby/src/scanner.c \
            vendor/tree-sitter-typescript/typescript/src/parser.c \
            vendor/tree-sitter-typescript/typescript/src/scanner.c

# project sources
SRCS     := src/lang_driver.c src/lang_c.c src/lang_cpp.c \
            src/lang_python.c src/lang_java.c src/lang_rust.c \
            src/lang_js.c src/lang_go.c src/lang_ruby.c \
            src/graph.c src/call_graph.c \
            src/git_analysis.c src/json_emit.c src/scanner.c src/main.c

OBJS     := $(SRCS:.c=.o) $(TS_SRC:.c=.o) $(TS_LANGS:.c=.o)

TARGET   := codemap-scan

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

# tree-sitter core
vendor/tree-sitter/lib/src/lib.o: vendor/tree-sitter/lib/src/lib.c
	$(CC) -std=c11 -O2 -Ivendor/tree-sitter/lib/include \
	      -Ivendor/tree-sitter/lib/src -c -o $@ $<

# generic rule for grammar parser.c and scanner.c files
vendor/tree-sitter-%/src/parser.o: vendor/tree-sitter-%/src/parser.c
	$(CC) -std=c11 -O2 -Ivendor/tree-sitter/lib/include -c -o $@ $<

vendor/tree-sitter-%/src/scanner.o: vendor/tree-sitter-%/src/scanner.c
	$(CC) -std=c11 -O2 -Ivendor/tree-sitter/lib/include \
	      -Ivendor/tree-sitter-$*/src -c -o $@ $<

# TypeScript grammar lives in a subdirectory
vendor/tree-sitter-typescript/typescript/src/parser.o: vendor/tree-sitter-typescript/typescript/src/parser.c
	$(CC) -std=c11 -O2 -Ivendor/tree-sitter/lib/include -c -o $@ $<

vendor/tree-sitter-typescript/typescript/src/scanner.o: vendor/tree-sitter-typescript/typescript/src/scanner.c
	$(CC) -std=c11 -O2 -Ivendor/tree-sitter/lib/include \
	      -Ivendor/tree-sitter-typescript/typescript/src -c -o $@ $<

# --- Tests ---

TEST_COMMON := src/lang_driver.o src/lang_c.o src/lang_cpp.o \
               src/lang_python.o src/lang_java.o src/lang_rust.o \
               src/lang_js.o src/lang_go.o src/lang_ruby.o \
               src/graph.o src/call_graph.o \
               src/git_analysis.o src/json_emit.o src/scanner.o \
               vendor/tree-sitter/lib/src/lib.o \
               $(TS_LANGS:.c=.o)

tests/test_scanner: tests/test_scanner.c $(TEST_COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

tests/test_graph: tests/test_graph.c $(TEST_COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

tests/test_multilang: tests/test_multilang.c $(TEST_COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test: tests/test_scanner tests/test_graph tests/test_multilang
	@echo "=== Running test_scanner ==="
	./tests/test_scanner
	@echo ""
	@echo "=== Running test_graph ==="
	./tests/test_graph
	@echo ""
	@echo "=== Running test_multilang ==="
	./tests/test_multilang
	@echo ""
	@echo "All tests passed."

clean:
	rm -f $(OBJS) $(TARGET) tests/test_scanner tests/test_graph tests/test_multilang
	rm -f src/*.o
	find vendor -name '*.o' -delete
