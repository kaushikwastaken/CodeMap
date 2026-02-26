# CodeMap — User Manual

A practical guide to installing and using CodeMap (codebase analyzer). CodeMap works on any directory of source code; no git required except for git-based commands.

---

## Table of Contents

1. [Installation](#1-installation)
2. [Quick Start](#2-quick-start)
3. [Commands Reference](#3-commands-reference)
4. [Common Workflows](#4-common-workflows)
5. [Tips & Troubleshooting](#5-tips--troubleshooting)
6. [Supported Languages](#6-supported-languages)

---

## 1. Installation

### Prerequisites

- **macOS or Linux**
- **C compiler** (gcc or clang)
- **Python 3.10+**
- **libgit2** (for git history; optional but recommended)
- **tree-sitter** (vendored via git submodules)

### Build and install

```bash
cd codemap

git submodule update --init --recursive
make

python3 -m venv .venv
source .venv/bin/activate
cd python
pip install -e .
```

### Verify

```bash
codemap --version
codemap --help
```

---

## 2. Quick Start

```bash
# One-line summary
codemap stats /path/to/project

# Full analysis
codemap analyze /path/to/project

# Explain a file
codemap explain scanner.c /path/to/project

# Explain a function
codemap explain main /path/to/project
```

If `[directory]` is omitted, the current directory (`.`) is used.

---

## 3. Commands Reference

All commands: `codemap <command> [options] [directory]`

---

### `codemap stats`

One-line summary: files, lines, functions, classes, modules, call edges, language breakdown.

```bash
codemap stats .
```

---

### `codemap analyze`

Full structural analysis: file count, lines, functions, classes, deps, call edges, entry points, leaf functions.

```bash
codemap analyze .
```

---

### `codemap explain` *target* [directory]

Explain a **file** or **function**. Target can be a path (e.g. `scanner.c`) or a function name (e.g. `scan_dir`).

- **File**: language, lines, module, includes, included-by, functions defined, entry points, functions calling outside, git stats.
- **Function**: file and line range, signature, module, callers, callees, git stats.

```bash
codemap explain scanner.c .
codemap explain parse_config .
```

---

### `codemap explain-includes` *target* [directory]

Include/import chain for a file with symbol usage and dead-include detection.

```bash
codemap explain-includes scanner.c .
```

---

### `codemap explain-module` *name* [directory]

Overview of an auto-detected module: files, lines, functions, entry points, internal functions, module dependencies.

```bash
codemap explain-module Scanner .
```

---

### `codemap explain-path` *file_a* *file_b* [directory]

Dependency and coupling paths between two files.

```bash
codemap explain-path scanner.c main.c .
```

---

### `codemap why` *file_a* *file_b* [directory]

Why file A depends on file B: direct/indirect dependency, symbols used, co-change frequency.

```bash
codemap why scanner.c lang_driver.h .
```

---

### `codemap search` *query* [directory]

Search file names, function names, and symbol names.

```bash
codemap search parse .
```

---

### `codemap files` [directory]

List all scanned files with language, lines, function count, dependency count.

```bash
codemap files .
```

---

### `codemap graph` [directory]

Dependency or call graph.

```bash
codemap graph .
codemap graph --type calls .
codemap graph --type calls --root main .
```

---

### `codemap cycles` [directory]

List dependency cycles (Tarjan SCC).

```bash
codemap cycles .
```

---

### `codemap dead-code` [directory]

Functions and methods never called.

```bash
codemap dead-code .
```

---

### `codemap api-surface` [directory]

Functions that are called from other files (public API).

```bash
codemap api-surface .
```

---

### `codemap smells` [directory]

Architectural smells: god files, high-coupling functions, dead code, large files.

```bash
codemap smells .
```

---

### `codemap complexity` [directory]

Functions ranked by structural complexity (fan-in + fan-out + size).

```bash
codemap complexity .
codemap complexity --limit 30 .
```

---

### `codemap hotspots` [directory] *(requires git)*

Files ranked by churn and bug-fix frequency.

```bash
codemap hotspots .
codemap hotspots --limit 20 .
```

---

### `codemap coupling` [directory] *(requires git)*

File pairs with high co-change frequency.

```bash
codemap coupling .
codemap coupling --min-freq 0.6 --min-changes 3 .
```

---

### `codemap owners` [directory] *(requires git)*

Per-file primary contributor, share, bus factor, contributor list.

```bash
codemap owners .
```

---

### `codemap modules` [directory]

Auto-detected modules (Louvain clustering).

```bash
codemap modules .
```

---

### `codemap health` [directory]

Health score 0–100 and diagnostics (cycles, orphans, god files, large files, hotspots, bus factor).

```bash
codemap health .
```

---

### `codemap export` [directory]

Export analysis.

```bash
codemap export --format mermaid-deps .
codemap export --format mermaid-calls --root main .
codemap export --format dot .
codemap export --format json -o analysis.json .
codemap export --format csv -o files.csv .
codemap export --format onboarding -o ONBOARDING.md .
```

Formats: `mermaid-deps`, `mermaid-calls`, `dot`, `json`, `csv`, `onboarding`.

---

### `codemap ui` [directory]

Interactive TUI (Textual).

```bash
codemap ui .
```

---

## 4. Common Workflows

### Onboarding to a codebase

```bash
codemap stats /path/to/project
codemap analyze /path/to/project
codemap modules /path/to/project
codemap search main /path/to/project
codemap explain main.c /path/to/project
codemap export --format onboarding -o ONBOARDING.md /path/to/project
```

### Refactoring and cleanup

```bash
codemap smells .
codemap complexity .
codemap dead-code .
codemap explain target_file.py .
codemap why target_file.py other_file.py
codemap api-surface .
```

### Architecture and health

```bash
codemap health .
codemap cycles .
codemap owners .
codemap hotspots .
codemap coupling .
```

---

## 5. Tips & Troubleshooting

### Path matching

You can use short paths; CodeMap matches by suffix/basename:

```bash
codemap explain scanner.c .
codemap explain src/core/scanner.c .
```

### Caching

Results are cached in `<project>/.codemap/scan_cache.json`. Cache is invalidated when any source file changes. To force a full rescan:

```bash
rm -rf /path/to/project/.codemap
```

### Scanner not found

Ensure the C scanner is built and on the path the Python package expects:

```bash
cd codemap && make
ls codemap-scan
```

The CLI looks for `codemap-scan` next to the package or in `PATH`.

### Git commands return nothing

- Directory must be a git repo (`.git` present).
- libgit2 must be installed (`brew list libgit2` or equivalent).
- Repo must have at least one commit.

### Slow first run

First scan of a large tree can take tens of seconds. Subsequent runs use the cache. The scanner skips binaries and files over 10MB.

### TUI display

For best TUI behavior use a terminal with 256 colors and Unicode, e.g.:

```bash
export TERM=xterm-256color
codemap ui .
```

---

## 6. Supported Languages

| Language   | Extensions        | Deps              | Symbols |
|------------|-------------------|-------------------|---------|
| C          | `.c`, `.h`        | `#include`        | functions, structs, enums, typedefs, macros |
| C++        | `.cpp`, `.hpp`, … | `#include`       | classes, structs, enums, namespaces, functions, methods |
| Python     | `.py`             | `import`, `from`  | classes, functions, methods |
| Java       | `.java`           | `import`          | classes, interfaces, enums, methods |
| Rust       | `.rs`             | `use`, `mod`      | structs, enums, traits, impl, functions |
| JavaScript | `.js`, `.jsx`, `.mjs` | ESM/CJS     | functions, classes, methods |
| TypeScript | `.ts`, `.tsx`     | same as JS        | same + interfaces, type aliases, enums |
| Go         | `.go`             | `import`          | functions, methods, type decls |
| Ruby       | `.rb`             | `require`         | modules, classes, methods |

---

*For architecture and implementation details, see `DEEP_DIVE.md`.*
