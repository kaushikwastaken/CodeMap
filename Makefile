CC       := cc
CFLAGS   := -Wall -Wextra -O2 -std=c11 \
            -Iinclude \
            -Ivendor/tree-sitter/lib/include \
            -Ivendor/tree-sitter/lib/src \
            $(shell pkg-config --cflags libgit2 2>/dev/null)
LDFLAGS  := $(shell pkg-config --libs libgit2 2>/dev/null)

# tree-sitter sources (compiled as a single translation unit via lib.c)
TS_SRC   := vendor/tree-sitter/lib/src/lib.c
TS_LANG  := vendor/tree-sitter-c/src/parser.c

# project sources
SRCS     := src/lang_driver.c src/lang_c.c src/graph.c src/call_graph.c \
            src/git_analysis.c src/json_emit.c src/scanner.c src/main.c

OBJS     := $(SRCS:.c=.o) $(TS_SRC:.c=.o) $(TS_LANG:.c=.o)

TARGET   := codemap-scan

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

vendor/tree-sitter/lib/src/lib.o: vendor/tree-sitter/lib/src/lib.c
	$(CC) -std=c11 -O2 -Ivendor/tree-sitter/lib/include \
	      -Ivendor/tree-sitter/lib/src -c -o $@ $<

vendor/tree-sitter-c/src/parser.o: vendor/tree-sitter-c/src/parser.c
	$(CC) -std=c11 -O2 -Ivendor/tree-sitter/lib/include -c -o $@ $<

# --- Tests ---

TEST_COMMON := src/lang_driver.o src/lang_c.o src/graph.o src/call_graph.o \
               src/git_analysis.o src/json_emit.o src/scanner.o \
               vendor/tree-sitter/lib/src/lib.o vendor/tree-sitter-c/src/parser.o

tests/test_scanner: tests/test_scanner.c $(TEST_COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

tests/test_graph: tests/test_graph.c $(TEST_COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test: tests/test_scanner tests/test_graph
	@echo "=== Running test_scanner ==="
	./tests/test_scanner
	@echo ""
	@echo "=== Running test_graph ==="
	./tests/test_graph
	@echo ""
	@echo "All tests passed."

clean:
	rm -f $(OBJS) $(TARGET) tests/test_scanner tests/test_graph
	rm -f src/*.o vendor/tree-sitter/lib/src/*.o vendor/tree-sitter-c/src/*.o
