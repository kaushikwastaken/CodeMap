# CodeMap — Deep Dive

A complete architectural deep-dive into **CodeMap**: the multi-language codebase analyzer. This document explains how every component works and why each design decision was made.

---

## Table of Contents

1. [What CodeMap Is](#1-what-codemap-is)
2. [Architecture Overview](#2-architecture-overview)
3. [The C Scanner](#3-the-c-scanner)
4. [The Language Driver System](#4-the-language-driver-system)
5. [Dependency Graph & Cycle Detection](#5-dependency-graph--cycle-detection)
6. [The Call Graph](#6-the-call-graph)
7. [Git History Analysis](#7-git-history-analysis)
8. [JSON Bridge — C to Python](#8-json-bridge--c-to-python)
9. [The Python Analysis Layer](#9-the-python-analysis-layer)
10. [The Explain Engine](#10-the-explain-engine)
11. [Module Clustering](#11-module-clustering)
12. [The CLI](#12-the-cli)
13. [Performance & Caching](#13-performance--caching)
14. [Design Decisions & Trade-offs](#14-design-decisions--trade-offs)

---

## 1. What CodeMap Is

CodeMap is a **multi-language codebase architecture analyzer**. You point it at any project directory and it produces a structural graph of:

- **Every file** — path, language, line count  
- **Every dependency** — imports, includes, `require` statements (local vs system)  
- **Every symbol definition** — functions, classes, methods, structs, traits, interfaces, enums, modules  
- **Every symbol reference** — function calls, type usages, macro invocations  
- **A full call graph** — who calls whom, across files  
- **Git history** (optional) — churn, hotspots, co-change patterns, contributor maps  

It supports **C, C++, Python, Java, Rust, JavaScript, TypeScript, Go, and Ruby** via tree-sitter parsers and a pluggable language-driver layer.

---

## 2. Architecture Overview

```
┌─────────────────────────────────────────────────────────────┐
│  User: codemap analyze .   codemap explain foo.c .           │
└────────────────────────────┬────────────────────────────────┘
                             │
┌────────────────────────────▼────────────────────────────────┐
│  CodeMap CLI (Python/Click)                                  │
│  cli.py, graph_model, loader, explain, clustering, export   │
└────────────────────────────┬────────────────────────────────┘
                             │ subprocess: codemap-scan <dir>
                             │ stdout: JSON
┌────────────────────────────▼────────────────────────────────┐
│  C Scanner (codemap-scan)                                    │
│  main.c, scanner.c, lang_driver.c, lang_*.c                 │
│  graph.c, call_graph.c, git_analysis.c, json_emit.c          │
└────────────────────────────┬────────────────────────────────┘
                             │
┌────────────────────────────▼────────────────────────────────┐
│  tree-sitter + 9 language grammars  |  libgit2               │
└─────────────────────────────────────────────────────────────┘
```

- **C scanner**: Walks the filesystem, parses source with tree-sitter, extracts deps and symbols, builds dependency and call graphs, optionally runs git analysis, emits JSON.  
- **Python layer**: Parses JSON into a `CodeGraph`, builds lazy indices (dep_graph, callers_of, callees_of, def_index), and provides the ExplainEngine, clustering, export, and CLI.

---

## 3. The C Scanner

### Entry Point (`main.c`)

The binary `codemap-scan` takes a directory path and optional flags:

| Flag         | Effect |
|--------------|--------|
| `--cycles`   | Print dependency cycles to stderr |
| `--git`      | Include git history in output |
| `--git-only` | Emit only git analysis (no file scan) |

Flow: parse args → `codemap_scan()` builds in-memory `DepGraph` → build `CallGraph` from symbol references → emit JSON to stdout.

### Scanner Logic (`scanner.c`)

`codemap_scan()` resolves the path, initializes the `DepGraph`, registers language drivers, then calls `scan_dir()` recursively.

`scan_dir()`:

1. **Skips** directories: `.git`, `node_modules`, `__pycache__`, `.venv`, `.codemap`, and many others.  
2. **Matches extensions** to a `LangDriver` (e.g. `.c` → C, `.py` → Python).  
3. **Skips binaries** — reads first 8KB, skips if null bytes.  
4. **Skips oversized files** — over 10MB.  
5. **Parses** with tree-sitter into an AST.  
6. **Extracts dependencies** via the driver’s `extract_deps()`.  
7. **Extracts symbols** via the driver’s `extract_symbols()`.  
8. **Adds the file** to the graph with path, language, lines, deps, symbols.

---

## 4. The Language Driver System

### Interface (`lang_driver.h`)

Each language is a `LangDriver`:

- `name`, `extensions`  
- `get_language()` — tree-sitter language  
- `extract_deps(TSNode root, src, DepList *out)`  
- `extract_symbols(TSNode root, src, SymbolList *out)`  

Adding a language = implementing this struct; no scanner changes.

### Data Types

- **Dependencies**: `target`, `kind` (local/system), `line`.  
- **Symbol definitions**: `name`, `kind` (function, struct, class, method, …), `line`/`end_line`, `signature`.  
- **Symbol references**: `name`, `kind` (call, type_use, macro_use, var_use), `line`.

### Per-Language Behavior

| Language   | Deps from              | Symbols |
|------------|------------------------|---------|
| C          | `#include`             | functions, structs, enums, typedefs, macros, calls |
| C++        | `#include`             | classes, structs, enums, namespaces, functions, methods |
| Python     | `import`, `from...import` | classes, functions, methods, calls |
| Java       | `import`               | classes, interfaces, enums, methods |
| Rust       | `use`, `mod`, `extern crate` | structs, enums, traits, impl methods, functions, calls |
| JavaScript | ESM/CJS                | functions, classes, methods, arrows, calls |
| TypeScript | Same + interfaces/types | Same + interfaces, type aliases, enums |
| Go         | `import`               | functions, methods, type decls |
| Ruby       | `require`, `require_relative` | modules, classes, methods |

### Registry (`lang_driver.c`)

All drivers are registered in `lang_register_defaults()`. The scanner uses `lang_for_extension()` to get the driver for each file.

---

## 5. Dependency Graph & Cycle Detection

### Graph (`graph.c`)

`DepGraph` is an array of `FileNode`: path, language, line count, dependency list, symbol list (definitions + references).

### Cycle Detection

`depgraph_find_cycles()` uses **Tarjan’s SCC** to find strongly connected components (circular dependencies). Complexity O(V+E). With `--cycles`, the scanner prints these to stderr.

---

## 6. The Call Graph

### Construction (`call_graph.c`)

After all files are scanned:

1. For each `REF_CALL` reference, find the **owning function** (definition whose line range contains the call).  
2. **Resolve callee** — find a function/method with that name in the codebase.  
3. **Emit an edge**: `(caller_file, caller_name) → (callee_file, callee_name)`.

Result: an inter-file call graph (caller/callee per call site).

---

## 7. Git History Analysis

### Implementation (`git_analysis.c`)

Uses **libgit2** to:

1. Open the repo at the scan directory.  
2. Walk commits from HEAD backward.  
3. For each commit, diff against parent.  
4. Per file: commits count, churn (lines added+deleted), bug-fix commits (message patterns), last author.  
5. Per file: author list for bus factor.  
6. **Co-change**: pairs of files that often appear in the same commit.

Concepts:

- **Hotspots** — high churn + high bug-fix count.  
- **Bus factor** — number of distinct committers; 1 = single point of knowledge.  
- **Co-change** — files that usually change together.

---

## 8. JSON Bridge — C to Python

### Serialization (`json_emit.c`)

Output structure (conceptually):

- `root` — absolute project path.  
- `files[]` — each file: `path`, `language`, `lines`, `dependencies[]`, `symbols.definitions[]`, `symbols.references[]`.  
- `call_graph[]` — `caller_file`, `caller`, `callee_file`, `callee`, `line`.

### Deserialization (`loader.py`)

Reads JSON and builds Python `CodeGraph`: `FileNode`, `SymbolDef`, `SymbolRef`, `CallEdge`. Handles both “full scan” JSON and cached payloads (e.g. from `.codemap/scan_cache.json`).

---

## 9. The Python Analysis Layer

### CodeGraph (`graph_model.py`)

Central object:

- **Data**: `files: dict[str, FileNode]`, `call_edges: list[CallEdge]`.  
- **Lazy indices**:  
  - `dep_graph` — file → list of files it depends on.  
  - `reverse_dep` — file → list of files that depend on it.  
  - `callers_of` — callee name → list of `CallEdge` (who calls it).  
  - `callees_of` — caller name → list of `CallEdge` (what it calls).  
  - `def_index` — symbol name → list of `(file_path, SymbolDef)`.

**Queries**: `function_count()`, `class_count()`, `languages()`, `entry_points()`, `leaf_functions()`, `dead_code_candidates()`, `api_surface()`, `god_files()`, `high_coupling_functions()`, and more.

---

## 10. The Explain Engine

### Role (`explain.py`)

Answers “what does this do?” and “how are these connected?”:

- **explain_file(path)** — language, lines, module, includes, included-by, functions defined, entry points (called from outside), functions calling outside, git stats.  
- **explain_function(name)** — file, line range, signature, module, callers, callees, git stats.  
- **explain_includes(path)** — include chain, symbols used per include, dead includes, transitive includes.  
- **explain_why(file_a, file_b)** — symbols A uses from B, dependency path, co-change frequency.  
- **explain_path(file_a, file_b)** — forward/reverse dependency paths, coupling.  
- **explain_module(name)** — files in module, entry vs internal functions, module deps.

Path resolution: exact match → suffix match → basename; multiple matches prefer implementation file (e.g. `.c`) over header.

---

## 11. Module Clustering

### Algorithm (`clustering.py`)

1. Build undirected graph: nodes = files, edges = dependencies.  
2. Run **Louvain** community detection (networkx).  
3. Name each community (e.g. from representative file or directory).  
4. Return `file_path → module_name`.

No config: modules emerge from dependency structure.

---

## 12. The CLI

### Commands (`cli.py`)

| Command            | Purpose |
|--------------------|--------|
| `analyze`          | Full structural summary, entry points, leaf functions |
| `stats`            | One-line summary (files, lines, functions, classes, modules, edges, languages) |
| `files`            | List files with language, lines, function count, deps, calls |
| `graph`            | Dependency or call graph (--type deps|calls, optional --root) |
| `cycles`           | Dependency cycles (Tarjan) |
| `explain`          | Explain file or function |
| `explain-includes` | Include chain + symbol usage |
| `explain-module`   | Module overview |
| `explain-path`     | Paths between two files |
| `why`              | Why file A depends on file B |
| `search`           | Search files, functions, symbols |
| `hotspots`         | Churn + bug-fix ranking (git) |
| `coupling`         | High co-change pairs (git) |
| `owners`           | Contributors, bus factor (git) |
| `complexity`       | Function complexity (fan-in + fan-out + size) |
| `modules`          | Auto-detected modules |
| `export`           | Mermaid, DOT, JSON, CSV, onboarding |
| `health`           | Health score + diagnostics |
| `dead-code`        | Unreferenced functions |
| `api-surface`      | Functions called from other files |
| `smells`           | God files, high coupling, dead code, large files |
| `ui`               | Interactive TUI (Textual) |

### How the CLI Runs the Scanner

Commands that need codebase data use `_run_scanner()`:

1. Locate `codemap-scan` (next to package or in PATH).  
2. Check incremental cache (`.codemap/scan_cache.json`).  
3. If cache valid → load from cache.  
4. Else → run `codemap-scan <dir>`, parse JSON into `CodeGraph`.  
5. Git commands also call `_try_git_analysis()` when needed.

---

## 13. Performance & Caching

### Incremental Cache

- First run: scanner output saved to `<project>/.codemap/scan_cache.json`.  
- Later runs: compare file mtimes under the project to cache mtime.  
- No source changes → load from cache (fast).  
- Any source change → re-run scanner and refresh cache.

Cache is inside the project so it stays with the repo and avoids global cache dirs.

### Scanner Performance

- Typical throughput on the order of ~100K lines/second.  
- Binary skip (null in first 8KB) and 10MB file limit avoid slow or huge parses.  
- Skipping well-known dirs (`node_modules`, `.git`, etc.) keeps work small.

---

## 14. Design Decisions & Trade-offs

- **Tree-sitter vs regex**: AST is needed for correct scoping (e.g. methods vs top-level functions, nested imports). Regex cannot reliably handle nested structure.  
- **C binary vs Python bindings**: Subprocess + JSON keeps build and portability simple; no shared-library or memory-management surface in Python.  
- **JSON vs binary formats**: JSON is debuggable and tool-friendly; parse cost for large output is acceptable.  
- **Louvain for modules**: Standard, fast, no need to fix number of modules.  
- **libgit2 vs `git` CLI**: Structured, fast history and diff access without parsing `git log` output.  
- **Tarjan for cycles**: O(V+E), one pass, sufficient for large graphs.

---

*For day-to-day usage and all commands, see `MANUAL.md`.*
