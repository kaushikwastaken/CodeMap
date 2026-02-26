# CodeMap & DiffCoach — Deep Study

This document is a complete architectural deep-dive into **CodeMap** (codebase analyzer) and **DiffCoach** (pre-push change analyzer). It explains how every piece was built, why each design decision was made, and how the two projects connect.

---

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [Why These Projects Exist](#2-why-these-projects-exist)
3. [Architecture Overview](#3-architecture-overview)
4. [The C Scanner — Low-Level Engine](#4-the-c-scanner--low-level-engine)
5. [The Language Driver System](#5-the-language-driver-system)
6. [The Dependency Graph & Cycle Detection](#6-the-dependency-graph--cycle-detection)
7. [The Call Graph](#7-the-call-graph)
8. [Git History Analysis](#8-git-history-analysis)
9. [JSON Bridge — C to Python](#9-json-bridge--c-to-python)
10. [The Python Analysis Layer](#10-the-python-analysis-layer)
11. [The Explain Engine](#11-the-explain-engine)
12. [Module Clustering](#12-module-clustering)
13. [The CLI — User Interface](#13-the-cli--user-interface)
14. [DiffCoach — How It Works](#14-diffcoach--how-it-works)
15. [How CodeMap and DiffCoach Connect](#15-how-codemap-and-diffcoach-connect)
16. [Testing Strategy](#16-testing-strategy)
17. [Performance & Caching](#17-performance--caching)
18. [Design Decisions & Trade-offs](#18-design-decisions--trade-offs)

---

## 1. Project Overview

**CodeMap** is a multi-language codebase architecture analyzer. You point it at any project directory — no matter the size or language mix — and it produces a structural graph of:
- Every file, its language, and line count
- Every dependency (imports, includes, require statements)
- Every symbol definition (functions, classes, methods, structs, traits, interfaces, enums, modules)
- Every symbol reference (function calls, type usages, macro invocations)
- A full call graph (who calls whom, across files)
- Git history (churn, hotspots, co-change patterns, contributor maps)

**DiffCoach** is a standalone pre-push code change analyzer that uses CodeMap as its analysis engine. Before you push code, DiffCoach:
- Parses your `git diff`
- Traces the **blast radius** of your changes through the call graph
- Checks for co-change violations, missing tests, code quality issues, and security vulnerabilities
- Gives you a **review readiness score** out of 100
- Generates a structured PR description

---

## 2. Why These Projects Exist

### The Problem
When working on large or unfamiliar codebases, developers face three recurring problems:

1. **"What does this file do?"** — There's no quick way to understand a file's role, its connections, and its importance without reading it top to bottom.
2. **"What will my change break?"** — Modifying one function can ripple through the call graph and affect files you never touched.
3. **"Is my diff ready to push?"** — Code reviews catch issues too late. By the time a reviewer spots a missing test or a hardcoded secret, the context is stale.

### Why Two Projects?
CodeMap is the **analysis engine** — it's reusable by anything that wants to understand code structure. DiffCoach is a **specialized consumer** that applies CodeMap's structural data to a specific workflow (pre-push analysis). Separating them means:
- CodeMap can power other tools (IDE plugins, CI bots, documentation generators)
- DiffCoach can be used independently as a git hook
- Each project has focused responsibilities and its own test suite

### Why C + Python?
The scanner is written in C because **tree-sitter** (the parser library) is a C library, and parsing millions of lines of code needs raw speed. The analysis, visualization, and CLI are written in Python because that's where the ergonomics matter — data science, graph algorithms, rich terminal output.

---

## 3. Architecture Overview

```
┌──────────────────────────────────────────────────────────────┐
│                       USER (terminal)                        │
│                                                              │
│   codemap analyze .     codemap explain scan_dir .           │
│   codemap smells .      diffcoach check .                    │
└───────────────┬──────────────────────────┬───────────────────┘
                │                          │
        ┌───────▼──────────┐       ┌───────▼──────────┐
        │   CodeMap CLI    │       │  DiffCoach CLI   │
        │   (Python/Click) │       │  (Python/Click)  │
        └───────┬──────────┘       └───────┬──────────┘
                │                          │
                │   imports codemap pkg    │
                │◄─────────────────────────┘
                │
        ┌───────▼──────────────────────────────────────┐
        │            Python Analysis Layer              │
        │                                               │
        │  graph_model.py  — CodeGraph, FileNode, etc. │
        │  loader.py       — JSON → CodeGraph          │
        │  explain.py      — ExplainEngine             │
        │  clustering.py   — Louvain module detection   │
        │  export.py       — Mermaid, DOT, CSV, JSON   │
        │  git_model.py    — GitData, hotspots, churn  │
        │  tui.py          — Textual TUI               │
        └───────┬──────────────────────────────────────┘
                │
                │ subprocess: codemap-scan <dir>
                │ output: JSON on stdout
                │
        ┌───────▼──────────────────────────────────────┐
        │              C Scanner (codemap-scan)         │
        │                                               │
        │  main.c       — entry point, arg parsing     │
        │  scanner.c    — recursive dir traversal      │
        │  lang_driver  — pluggable language registry   │
        │  lang_c.c     — C driver                     │
        │  lang_cpp.c   — C++ driver                   │
        │  lang_python.c— Python driver                │
        │  lang_java.c  — Java driver                  │
        │  lang_rust.c  — Rust driver                  │
        │  lang_js.c    — JavaScript/TypeScript driver  │
        │  lang_go.c    — Go driver                    │
        │  lang_ruby.c  — Ruby driver                  │
        │  graph.c      — dep graph + cycle detection  │
        │  call_graph.c — call graph construction      │
        │  git_analysis.c — libgit2 history analysis   │
        │  json_emit.c  — JSON serialization           │
        └───────┬──────────────────────────────────────┘
                │
                │ links against
                │
        ┌───────▼──────────────────────────────────────┐
        │  tree-sitter (parser library)                │
        │  + 9 language grammars (C, C++, Python,      │
        │    Java, Rust, JavaScript, TypeScript,        │
        │    Go, Ruby)                                  │
        │  libgit2 (git history access)                │
        └──────────────────────────────────────────────┘
```

---

## 4. The C Scanner — Low-Level Engine

### Entry Point (`main.c`)

The binary `codemap-scan` accepts a directory path and optional flags:

| Flag        | Effect                                     |
|-------------|---------------------------------------------|
| `--cycles`  | Print dependency cycles to stderr           |
| `--git`     | Include git history analysis in output      |
| `--git-only`| Only emit git analysis (skip file scanning) |

The main flow is:
1. Parse arguments
2. Call `codemap_scan()` to build a `DepGraph` in memory
3. Build a `CallGraph` from the symbol references
4. Emit everything as JSON to stdout

### Scanner (`scanner.c`)

`codemap_scan()` resolves the input path to an absolute path, initializes the `DepGraph`, registers all language drivers, then calls `scan_dir()` recursively.

`scan_dir()` walks the directory tree:
1. **Skip unwanted directories** — `.git`, `node_modules`, `__pycache__`, `.venv`, `.gradle`, `.next`, `.codemap`, and 15+ others
2. **Match file extensions** — for each file, look up a `LangDriver` by its extension (`.c` → C driver, `.py` → Python driver, `.rs` → Rust driver, etc.)
3. **Skip binary files** — reads the first 8KB and checks for null bytes. This prevents tree-sitter from choking on compiled objects or images.
4. **Skip oversized files** — anything over 10MB is ignored
5. **Parse with tree-sitter** — create a parser, set the language, parse the source into an AST
6. **Extract dependencies** — call the driver's `extract_deps()` on the AST root
7. **Extract symbols** — call the driver's `extract_symbols()` on the AST root
8. **Add to graph** — `depgraph_add_file()` stores the file with its path, language, line count, dependencies, and symbols

---

## 5. The Language Driver System

### The Interface (`lang_driver.h`)

Every language is a `LangDriver` struct with five fields:

```c
typedef struct LangDriver {
    const char          *name;          // "c", "python", "rust"
    const char * const  *extensions;    // {".c", ".h", NULL}
    const TSLanguage *(*get_language)(void);
    int (*extract_deps)(TSNode root, const char *src, DepList *out);
    int (*extract_symbols)(TSNode root, const char *src, SymbolList *out);
} LangDriver;
```

This is a **plugin architecture** — adding a new language means implementing these five fields. No changes to the scanner itself.

### Data Types

**Dependencies** (`DepList`):
- `target` — the imported/included path (e.g., `"stdio.h"`, `"./utils"`, `"os"`)
- `kind` — `DEP_LOCAL` or `DEP_SYSTEM`
- `line` — source line number

**Symbol Definitions** (`SymDef`):
- `name` — the symbol name
- `kind` — one of: `SYM_FUNCTION`, `SYM_STRUCT`, `SYM_ENUM`, `SYM_TYPEDEF`, `SYM_MACRO`, `SYM_VARIABLE`, `SYM_CLASS`, `SYM_INTERFACE`, `SYM_TRAIT`, `SYM_METHOD`, `SYM_MODULE`, `SYM_NAMESPACE`
- `line` / `end_line` — span of the definition
- `signature` — function/method signature string (or NULL)

**Symbol References** (`SymRef`):
- `name` — the referenced symbol
- `kind` — `REF_CALL`, `REF_TYPE_USE`, `REF_MACRO_USE`, `REF_VAR_USE`
- `line` — where the reference occurs

### How Each Driver Works

Every driver follows the same pattern:
1. Walk the AST children of the root node
2. Match node types (e.g., `"function_definition"`, `"class_declaration"`)
3. Extract the name from the appropriate child node using `ts_node_child_by_field_name()`
4. Push to the `DepList` or `SymbolList`

| Language   | Deps Extracted From                              | Symbols Extracted                                      |
|------------|--------------------------------------------------|--------------------------------------------------------|
| C          | `#include` directives                            | functions, structs, enums, typedefs, macros, calls     |
| C++        | `#include` directives                            | classes, structs, enums, namespaces, functions, methods |
| Python     | `import`, `from...import`                        | classes, functions, methods, calls                      |
| Java       | `import` declarations                            | classes, interfaces, enums, methods, constructors       |
| Rust       | `use`, `mod`, `extern crate`                     | structs, enums, traits, impl methods, functions, calls  |
| JavaScript | `import/export` (ESM), `require()` (CJS)         | functions, classes, methods, arrows, calls              |
| TypeScript | Same as JS + `interface`, `type_alias`, `enum`   | Same as JS + interfaces, type aliases, enums            |
| Go         | `import` declarations (single + grouped)         | functions, methods, type decls (structs, interfaces)    |
| Ruby       | `require`, `require_relative`                    | modules, classes, methods, functions                    |

### The Registry (`lang_driver.c`)

All 9 drivers are registered in `lang_register_defaults()`. The scanner calls `lang_for_extension()` to look up a driver by file extension. The registry is a simple static array — no dynamic allocation, no configuration files.

---

## 6. The Dependency Graph & Cycle Detection

### Graph Construction (`graph.c`)

The `DepGraph` is an array of `FileNode` structs. Each `FileNode` stores:
- The file's relative path
- Its language name
- Line count
- A `DepList` (what it imports/includes)
- A `SymbolList` (what it defines and references)

### Cycle Detection

`depgraph_find_cycles()` implements **Tarjan's Strongly Connected Component (SCC)** algorithm. This finds all groups of files that have circular dependencies (A → B → C → A). The C scanner prints these to stderr when `--cycles` is used.

Why Tarjan's? It runs in O(V+E) time — one pass through all files and edges. For a codebase with thousands of files, this takes milliseconds.

---

## 7. The Call Graph

### Construction (`call_graph.c`)

The call graph is built after all files are scanned. For each `REF_CALL` reference in every file:
1. **Find the owning function** — scan the file's definitions to find which function/method's `[line, end_line]` range contains the call's line number
2. **Find the callee definition** — search all files for a function/method with the matching name
3. **Create an edge** — `(caller_file, caller_def) → (callee_file, callee_def)`

This produces a precise inter-file call graph that maps every function call to its definition across the entire codebase.

---

## 8. Git History Analysis

### How It Works (`git_analysis.c`)

Uses **libgit2** (a C library for git operations) to walk the commit history:

1. Open the git repository at the scanned directory
2. Walk all commits from HEAD backward
3. For each commit, diff against its parent
4. Record per-file statistics:
   - **Commits**: total number of commits touching the file
   - **Churn**: total lines added + deleted across all commits
   - **Bug fix commits**: commits whose message matches patterns like "fix", "bug", "patch"
   - **Last author**: who last modified the file
5. Record per-author statistics per file (for bus factor and contributor maps)
6. Detect **co-change patterns**: pairs of files that frequently appear in the same commit

### Why This Matters

- **Hotspots** = files with high churn AND high bug-fix frequency → these are the files most likely to introduce bugs
- **Bus factor** = how many people have committed to a file → a bus factor of 1 means only one person understands the file
- **Co-change patterns** = files that always change together → if you change one but not the other, you might be forgetting something

---

## 9. JSON Bridge — C to Python

### Serialization (`json_emit.c`)

The C scanner produces JSON on stdout. The structure:

```json
{
  "root": "/absolute/path/to/project",
  "files": [
    {
      "path": "src/main.c",
      "language": "c",
      "lines": 115,
      "dependencies": [
        {"target": "codemap.h", "kind": "local", "line": 1}
      ],
      "symbols": {
        "definitions": [
          {"name": "main", "kind": "function", "line": 16,
           "end_line": 114, "signature": "int main(int argc, char *argv[])"}
        ],
        "references": [
          {"name": "codemap_scan", "kind": "call", "line": 65}
        ]
      }
    }
  ],
  "call_graph": [
    {"caller_file": "src/main.c", "caller": "main",
     "callee_file": "src/scanner.c", "callee": "codemap_scan", "line": 65}
  ]
}
```

### Deserialization (`loader.py`)

The Python `loader.py` parses this JSON and constructs a `CodeGraph` object with `FileNode`, `SymbolDef`, `SymbolRef`, and `CallEdge` instances. This is the bridge between the two worlds.

---

## 10. The Python Analysis Layer

### `CodeGraph` (`graph_model.py`)

The central data structure. Everything in the Python layer revolves around this object.

**Core data:**
- `files: dict[str, FileNode]` — every file with its deps, defs, and refs
- `call_edges: list[CallEdge]` — the full call graph

**Lazy indices (built on first access):**
- `dep_graph` — forward dependency adjacency (`file → [files it imports]`)
- `reverse_dep` — reverse dependency (`file → [files that import it]`)
- `callers_of` — map of `function_name → [CallEdges where it's called]`
- `callees_of` — map of `function_name → [CallEdges it makes]`
- `def_index` — map of `symbol_name → [(file_path, SymbolDef)]`

**Queries:**
- `function_count()` — unique functions and methods
- `class_count()` — unique classes, structs, interfaces, traits
- `languages()` — language distribution (e.g., `{"c": 188, "python": 74, "rust": 123}`)
- `entry_points()` — functions that are defined but never called (potential entry points)
- `leaf_functions()` — functions that don't call anything else (leaves of the call tree)
- `dead_code_candidates()` — functions/methods that are never referenced anywhere
- `api_surface()` — functions defined in one file and called from other files
- `god_files(threshold)` — files with too many function/method definitions
- `high_coupling_functions(threshold)` — functions called from many different files

---

## 11. The Explain Engine

### What It Does (`explain.py`)

The `ExplainEngine` answers structural questions about the codebase:

- **`explain_file(path)`** — "What does this file do?" Returns: language, line count, module, includes, included-by, functions defined, functions called from outside, functions calling outside, git stats.
- **`explain_function(name)`** — "What does this function do?" Returns: file, line range, signature, module, callers, callees, git stats.
- **`explain_includes(path)`** — "What does this file include, and why?" Returns: each include with the exact symbols used from it, whether the include is dead (unused), and transitive includes.
- **`explain_why(file_a, file_b)`** — "Why does A depend on B?" Returns: the exact symbols A uses from B, the dependency path, and co-change frequency.
- **`explain_path(file_a, file_b)`** — "How are A and B connected?" Returns: forward and reverse dependency paths, coupling frequency.
- **`explain_module(name)`** — "What is this module?" Returns: files in the module, entry functions, internal functions, module dependencies.

### How It Resolves Paths

When you ask about `"scanner.c"`, the engine:
1. Tries an exact match in the file index
2. Tries a suffix match (finds `src/scanner.c`)
3. Tries a basename match
4. If multiple matches, prefers `.c` over `.h` (implementation over declaration)

---

## 12. Module Clustering

### How It Works (`clustering.py`)

Module detection uses the **Louvain community detection algorithm** from networkx:

1. Build a weighted graph where files are nodes and edges are dependencies
2. Run Louvain to partition files into communities
3. Name each community after its most-connected file (the "hub")
4. Return a mapping of `file_path → module_name`

This automatically discovers architectural modules without any configuration. Files that are tightly connected through imports end up in the same module.

---

## 13. The CLI — User Interface

### Commands (`cli.py`)

CodeMap provides **22 commands** through a Click-based CLI:

| Command           | What It Does                                                    |
|-------------------|-----------------------------------------------------------------|
| `analyze`         | Full structural summary with stats and entry points             |
| `stats`           | One-line compact summary                                        |
| `files`           | List all files with language and line counts                     |
| `graph`           | Display dependency or call graph (table format)                 |
| `cycles`          | Detect and display dependency cycles                            |
| `explain`         | Deep explanation of a file or function                          |
| `explain-includes`| Show include chain with symbol usage tracking                   |
| `explain-module`  | Module overview with entry points and internals                 |
| `explain-path`    | Find dependency/coupling paths between two files                |
| `why`             | Explain why file A depends on file B with exact symbols         |
| `search`          | Search for files, functions, symbols by name                    |
| `hotspots`        | Files ranked by churn and bug-fix frequency                     |
| `coupling`        | File pairs with high co-change frequency                        |
| `owners`          | Contributor map and bus factor per file                          |
| `complexity`      | Functions ranked by structural complexity (fan-in + fan-out)    |
| `modules`         | Auto-detected architectural modules                             |
| `export`          | Export to Mermaid, DOT, JSON, CSV, or onboarding guide          |
| `health`          | Codebase health score with actionable insights                  |
| `dead-code`       | Unreferenced functions and methods                              |
| `api-surface`     | Public API — functions called from outside their defining file  |
| `smells`          | Architectural smells: god files, high coupling, dead code       |
| `ui`              | Interactive TUI explorer (Textual)                              |

### How the CLI Runs the Scanner

Every command that needs codebase data calls `_run_scanner()`:
1. Locate the `codemap-scan` binary (looks relative to the package location)
2. Check the **incremental cache** (see section 17)
3. If cache is stale or missing, run `codemap-scan <dir>` via subprocess
4. Parse JSON output into a `CodeGraph`
5. Optionally, run git analysis via `_try_git_analysis()`

---

## 14. DiffCoach — How It Works

### Diff Parsing (`diff_parser.py`)

Parses standard unified diff output (`git diff`) into structured objects:
- `ChangedFile` — path, status (modified/added/deleted/renamed), hunks
- `ChangedHunk` — old/new line ranges

Can fetch diffs from three sources:
- `get_staged_diff()` — staged changes (`git diff --cached`)
- `get_head_diff()` — committed changes vs a base (`git diff HEAD~1 HEAD`)
- `get_working_diff()` — unstaged working directory changes

### Blast Radius Analysis (`blast_radius.py`)

This is the core insight of DiffCoach. It answers: "If I changed function X, what else might break?"

1. **Find changed functions** — match diff hunks against function line ranges in the CodeGraph
2. **BFS upward through callers** — for each changed function, traverse the call graph backward to find all functions that directly or transitively call it
3. **Collect impacted files and modules** — group the impacted functions by their file and auto-detected module

The result tells you: "You changed `parse_config()` in `config.c`. This affects `init_server()` in `server.c` (1 hop), `main()` in `main.c` (2 hops), and touches 3 modules."

### Quality Checks (`checks.py`)

DiffCoach runs four categories of checks:

**1. Co-Change Warnings**
Uses git history to find files that usually change together. If you changed `parser.c` but not `parser.h`, and they've been changed together in 80% of past commits, you get a warning.

**2. Missing Test Detection**
For each changed function, checks if there's a corresponding `test_<function>` definition or a reference to the function from a test file. If not, it flags it.

**3. Diff Quality Issues**
Scans the diff text for:
- Debug prints (`printf("debug`, `console.log()`)
- TODO/FIXME/HACK comments
- Merge conflict markers (`<<<<<<<`)

**4. Security Analysis**
Scans added lines for:
- **Critical**: Hardcoded credentials, API keys, private keys
- **High**: Weak cryptography (MD5, SHA1, DES, RC4, ECB), unsafe C functions (`strcpy`, `gets`, `sprintf`), SQL injection patterns, shell injection (`shell=True`), disabled SSL verification, world-writable permissions
- **Medium**: Non-cryptographic RNG usage, XSS sinks, permissive access controls

### Review Score

All findings are aggregated into a **review readiness score** (0-100):
- Start at 100
- Subtract for blast radius (up to -20)
- Subtract for co-change violations (up to -15)
- Subtract for missing tests (up to -20)
- Subtract for merge markers (-15 each)
- Subtract for debug prints (-3 each)
- Subtract for TODOs (-2 each)
- Subtract for security findings: critical (-25), high (-10), medium (-3)
- Subtract for large diffs (>500 lines: -10, >200 lines: -5)

### PR Summary Generation (`summary.py`)

Generates a structured PR description from the analysis:
- Change summary (files, lines, functions)
- Blast radius summary
- Module impact
- Warnings and recommendations

### Git Hook (`hook.py`)

DiffCoach can install itself as a **pre-push git hook**:
- `diffcoach hook install` — writes a `.git/hooks/pre-push` script that runs `diffcoach check` before every push
- `diffcoach hook uninstall` — removes the hook
- The hook warns if the review score is below 60 but doesn't block the push

---

## 15. How CodeMap and DiffCoach Connect

DiffCoach depends on CodeMap as a Python package. The connection points:

```python
from codemap import run_scanner, try_git_analysis
from codemap.graph_model import CodeGraph
from codemap.git_model import GitData
from codemap.clustering import cluster_modules
from codemap.loader import load_from_file
```

When you run `diffcoach check .`:
1. DiffCoach calls `codemap.run_scanner(".")` → this invokes the C scanner and returns a `CodeGraph`
2. DiffCoach calls `codemap.try_git_analysis(".")` → returns `GitData` (or `None`)
3. DiffCoach parses the git diff
4. DiffCoach uses the `CodeGraph` to find changed functions, trace blast radius, and run checks
5. Results are displayed with Rich tables and a color-coded score

---

## 16. Testing Strategy

### C Tests (129 assertions)

| Test Suite       | What It Tests                                        | Assertions |
|------------------|------------------------------------------------------|------------|
| `test_scanner`   | File discovery, dependency extraction, symbol extraction on C fixtures | 28 |
| `test_graph`     | Cycle detection (Tarjan SCC), JSON output correctness | 12 |
| `test_multilang` | All 9 language drivers against a multilang fixture    | 89 |

The multilang test fixture (`tests/fixtures/multilang/`) contains source files in every supported language with deliberate import/class/function patterns that the tests assert against.

### Python Tests — CodeMap (22 tests)

| Test Module       | What It Tests                                   |
|-------------------|-------------------------------------------------|
| `test_loader`     | JSON parsing, FileNode construction, dep/call graph indices |
| `test_explain`    | ExplainEngine for files, functions, entry points |
| `test_clustering` | Louvain module detection, file-to-module mapping |

### Python Tests — DiffCoach (16 tests)

| Test Class         | What It Tests                                    |
|--------------------|--------------------------------------------------|
| `TestDiffParser`   | Unified diff parsing into ChangedFile objects    |
| `TestDiffQuality`  | TODO detection, false positive avoidance          |
| `TestReviewScore`  | Score computation with various penalty combos     |
| `TestSummary`      | PR summary generation                            |
| `TestHook`         | Git hook install/uninstall                        |
| `TestSecurityCheck`| Credential/crypto/injection/SSL detection         |

---

## 17. Performance & Caching

### Incremental Caching

The Python CLI implements a file-modification-time-based cache:

1. On first run, the C scanner output is saved to `<project>/.codemap/scan_cache.json`
2. On subsequent runs, the CLI checks if any source file has been modified since the cache was written
3. If no files changed → load from cache (instant, ~10ms)
4. If files changed → re-run the C scanner and update the cache

The cache lives inside the project directory (not in `~/.cache`) to avoid permission issues and keep project data self-contained.

### Scanner Performance

- The C scanner processes ~100K lines/second on typical hardware
- Binary file detection (null byte check in first 8KB) prevents slow parsing of non-text files
- The 10MB file size limit prevents memory issues with enormous generated files (like tree-sitter's own parser.c files)
- Directory skipping eliminates `node_modules`, `.git`, `venv`, and other irrelevant directories early

---

## 18. Design Decisions & Trade-offs

### Why tree-sitter instead of regex?
Regex can match `#include` lines, but it can't handle nested structures (functions inside classes, methods inside impl blocks). Tree-sitter produces a full AST, which means we can correctly identify that a function definition inside a class is a method, or that a `use` statement inside a function is scoped differently than one at the top level.

### Why a separate C binary instead of Python bindings?
Running the C scanner as a subprocess simplifies the build. Python ctypes/cffi bindings would require careful memory management and platform-specific shared libraries. A subprocess just needs a single compiled binary and communicates via JSON — universal and debuggable.

### Why JSON instead of Protocol Buffers or MessagePack?
JSON is human-readable and debuggable. When something goes wrong, you can pipe `codemap-scan . | python -m json.tool` and inspect the output. The performance cost is negligible — JSON parsing of even 50MB of output takes under a second in Python.

### Why Louvain for module clustering?
Louvain is the standard community detection algorithm for weighted graphs. It's fast (O(n log n)), deterministic enough for our purposes, and available in networkx. More importantly, it requires zero configuration — you don't need to tell it how many modules exist.

### Why libgit2 instead of calling `git log`?
libgit2 gives structured access to commits, diffs, and authors without spawning subprocesses. It's faster for walking large histories and gives precise per-file change statistics that would require complex parsing of `git log` output.

### Why BFS for blast radius instead of full transitive closure?
BFS with a depth limit (default 10) prevents explosion on deeply nested call chains. A function called by `main()` at depth 1 shouldn't have the same weight as one at depth 8. The `distance` field in `ImpactedFunction` lets users prioritize nearby impacts.

---

*This document covers the complete architecture of both projects as of v0.1.0. For usage instructions, see `USER_MANUAL.md`.*
