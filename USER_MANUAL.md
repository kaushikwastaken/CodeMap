# CodeMap & DiffCoach — User Manual

A practical guide to using CodeMap (codebase analyzer) and DiffCoach (pre-push change analyzer). This manual assumes you have both projects installed.

---

## Table of Contents

1. [Installation](#1-installation)
2. [Quick Start](#2-quick-start)
3. [CodeMap Commands Reference](#3-codemap-commands-reference)
4. [DiffCoach Commands Reference](#4-diffcoach-commands-reference)
5. [Common Workflows](#5-common-workflows)
6. [Tips & Tricks](#6-tips--tricks)
7. [Troubleshooting](#7-troubleshooting)

---

## 1. Installation

### Prerequisites

- **macOS or Linux** (the C scanner compiles on both)
- **C compiler** (gcc or clang)
- **Python 3.10+**
- **libgit2** (for git history analysis)
- **tree-sitter** (vendored as git submodules — no separate install needed)

### Building CodeMap

```bash
cd codemap

# Initialize and fetch all tree-sitter grammar submodules
git submodule update --init --recursive

# Build the C scanner
make

# Install the Python package (in a virtual environment)
python3 -m venv .venv
source .venv/bin/activate
cd python
pip install -e .
```

After this, the `codemap` command is available in your terminal (while the venv is active).

### Installing DiffCoach

```bash
cd diffcoach

# Use the same venv (DiffCoach depends on CodeMap)
source ../codemap/.venv/bin/activate
pip install -e .
```

After this, the `diffcoach` command is available.

### Verify Installation

```bash
codemap --version
codemap --help
diffcoach --version
diffcoach --help
```

---

## 2. Quick Start

### Analyze any project in 10 seconds

```bash
# One-line summary
codemap stats /path/to/any/project

# Full structural analysis
codemap analyze /path/to/any/project

# Deep explanation of a specific file
codemap explain scanner.c /path/to/any/project

# Deep explanation of a specific function
codemap explain parse_config /path/to/any/project
```

### Check your code before pushing

```bash
cd /path/to/your/git/repo

# Full pre-push analysis
diffcoach check .

# Just the blast radius
diffcoach blast .

# Generate a PR description
diffcoach summary .
```

---

## 3. CodeMap Commands Reference

All commands follow the pattern: `codemap <command> [options] [directory]`

If `[directory]` is omitted, CodeMap uses the current directory (`.`).

---

### `codemap stats`

**One-line compact summary of the codebase.**

```bash
codemap stats .
```

Output:
```
597 files  |  1,418,145 lines  |  3892 functions  |  443 classes  |  230 modules
|  9896 call edges  |  188 c, 14 cpp, 26 go, 4 java, 123 javascript, 74 python,
6 ruby, 123 rust, 39 typescript
```

Best for: Quick overview, comparing projects, scripting.

---

### `codemap analyze`

**Full structural analysis with stats, entry points, and leaf functions.**

```bash
codemap analyze /path/to/project
```

Shows: file count, line count, functions, classes, language breakdown, dependency count, call graph edges, entry points (functions never called), and leaf functions (functions that call nothing).

Best for: First look at a new codebase.

---

### `codemap explain`

**Deep explanation of a file or function.**

```bash
# Explain a file (partial path match works)
codemap explain scanner.c .

# Explain a function by name
codemap explain scan_dir .
```

For files, shows:
- Language, lines, module
- What it includes/imports and what includes it
- Functions defined
- Functions called from outside (its API)
- Functions calling outside (its dependencies)
- Git data: commits, churn, bug fixes, primary contributor, bus factor

For functions, shows:
- File location, line range, signature
- Module
- All callers (who calls this function, and from where)
- All callees (what this function calls)
- Git data: commits, last author, bug fixes

Best for: Understanding what a specific file or function does and its role in the codebase.

---

### `codemap explain-includes`

**Show the full include/import chain for a file with symbol usage tracking.**

```bash
codemap explain-includes scanner.c .
```

For each dependency, shows:
- The target being imported
- Whether it's local or system
- The exact symbols used from that dependency
- Whether the import is **dead** (nothing from it is actually used)
- Transitive includes (what the included file itself includes)

Best for: Finding dead imports, understanding header dependencies in C/C++, cleaning up unused imports.

---

### `codemap explain-module`

**Overview of an auto-detected module.**

```bash
codemap explain-module Scanner .
```

Shows:
- Files in the module
- Total lines and functions
- Entry functions (called from outside the module)
- Internal functions (only used within the module)
- Module dependencies (other modules it depends on and that depend on it)

Best for: Understanding a module's boundary and its public interface.

---

### `codemap explain-path`

**Find dependency and coupling paths between two files.**

```bash
codemap explain-path scanner.c main.c .
```

Shows the shortest dependency path in both directions, plus the co-change coupling frequency from git history.

Best for: Understanding how two files are connected, tracing dependency chains.

---

### `codemap why`

**Explain why file A depends on file B with exact symbol usage.**

```bash
codemap why scanner.c lang_driver.h .
```

Shows:
- Whether there's a direct dependency
- The exact symbols A uses from B (with line numbers)
- The dependency path (if not direct)
- Co-change frequency

Best for: Understanding exactly why a dependency exists and what breaking it would require.

---

### `codemap search`

**Search for files, functions, and symbols by name.**

```bash
codemap search parse .
```

Searches file names, function names, and symbol names. Shows matching files with metadata and matching functions with their locations.

Best for: Finding where something is defined or used.

---

### `codemap files`

**List all scanned files with their statistics.**

```bash
codemap files .
```

Shows each file with: path, language, line count, number of functions, number of dependencies.

Best for: Getting a file inventory, finding the largest files.

---

### `codemap graph`

**Display dependency or call graph.**

```bash
# Dependency graph (default)
codemap graph .

# Call graph
codemap graph --type calls .
```

Shows edges as a table: source → target with line numbers.

Best for: Seeing the raw dependency or call graph data.

---

### `codemap cycles`

**Detect and display dependency cycles.**

```bash
codemap cycles .
```

Shows circular dependency chains (A → B → C → A) found via Tarjan's SCC algorithm.

Best for: Finding and breaking circular imports/includes.

---

### `codemap dead-code`

**Find functions and methods that are never called from anywhere.**

```bash
codemap dead-code .
```

Lists every function/method with zero references in the codebase, with file location, line count, and module.

Best for: Cleaning up unused code, reducing codebase size.

---

### `codemap api-surface`

**Show the public API — functions called from outside their defining file.**

```bash
codemap api-surface .
```

Groups by file: shows each function that is called from at least one other file, with the number of calling files.

Best for: Understanding a module's public interface, identifying stable vs internal APIs.

---

### `codemap smells`

**Detect architectural smells.**

```bash
codemap smells .
```

Reports four categories:
- **God Files** — files with too many functions (>15)
- **High-Coupling Functions** — functions called from many different files (>8)
- **Dead Code** — unreferenced functions
- **Large Files** — files over 300 lines

Best for: Code review, refactoring priorities, architectural health checks.

---

### `codemap complexity`

**Rank functions by structural complexity.**

```bash
codemap complexity .
```

Scores each function as: `fan-in (callers) + fan-out (callees) + size/10`. Higher scores mean higher complexity and risk.

Best for: Identifying the most complex and risky functions in the codebase.

---

### `codemap hotspots`

**Files ranked by churn and bug-fix frequency.** (Requires git repo)

```bash
codemap hotspots .
```

Shows: path, commits, total churn (lines changed), bug-fix commits, last author.

Best for: Finding the files most likely to introduce bugs.

---

### `codemap coupling`

**File pairs that frequently change together.** (Requires git repo)

```bash
codemap coupling .
```

Shows pairs of files that appear in the same commits more than 50% of the time, sorted by frequency.

Best for: Finding hidden dependencies, ensuring related files are changed together.

---

### `codemap owners`

**Contributor map and bus factor per file.** (Requires git repo)

```bash
codemap owners .
```

Shows: primary contributor, contributor share (%), bus factor (unique committers), for each file.

Best for: Identifying knowledge silos, planning code reviews, onboarding.

---

### `codemap modules`

**Auto-detected architectural modules.**

```bash
codemap modules .
```

Shows each module as a tree with its member files, line counts, and function counts.

Best for: Understanding the high-level architecture, seeing how the codebase naturally clusters.

---

### `codemap health`

**Codebase health score (0-100) with actionable diagnostics.**

```bash
codemap health .
```

Checks: dependency cycles, orphan files, god files, large files, hotspot concentration, bus factor risks. Outputs a score and a list of issues sorted by severity.

Best for: Dashboard/CI reporting, tracking codebase health over time.

---

### `codemap export`

**Export analysis in various formats.**

```bash
# Mermaid dependency diagram
codemap export --format mermaid-deps .

# Mermaid call graph (from a specific root function)
codemap export --format mermaid-calls --root main .

# DOT format (for Graphviz)
codemap export --format dot .

# Full JSON export
codemap export --format json .

# CSV export (for spreadsheets)
codemap export --format csv .

# Onboarding guide (Markdown)
codemap export --format onboarding .

# Save to a file
codemap export --format json -o analysis.json .
```

Best for: Integration with other tools, documentation, visualization.

---

### `codemap ui`

**Interactive TUI (Terminal User Interface) explorer.**

```bash
codemap ui .
```

Launches a full-screen terminal interface (powered by Textual) with:
- File tree navigation
- File details panel
- Module view
- Keyboard navigation

Best for: Exploring a codebase interactively in the terminal.

---

## 4. DiffCoach Commands Reference

All commands follow the pattern: `diffcoach <command> [options] [directory]`

DiffCoach operates on git repositories — it reads your git diff to analyze changes.

---

### `diffcoach check`

**Full pre-push analysis with all checks.**

```bash
# Analyze staged changes
diffcoach check .

# Analyze against a specific base
diffcoach check --base main .

# Analyze the last commit
diffcoach check --base HEAD~1 .
```

Runs all checks and outputs:
- **Blast radius** — changed functions, impacted functions, impacted files/modules
- **Co-change warnings** — files that usually change together but only one was modified
- **Missing test warnings** — changed functions without test coverage
- **Quality issues** — debug prints, TODOs, merge markers
- **Security warnings** — credentials, weak crypto, injection sinks, unsafe functions
- **Review score** — 0 to 100

Best for: Running before every push to catch issues early.

---

### `diffcoach blast`

**Analyze just the blast radius of your changes.**

```bash
diffcoach blast .
diffcoach blast --base main .
```

Shows which functions you changed, which functions are affected (transitively through the call graph), and which modules are impacted.

Best for: Understanding the scope of your changes before creating a PR.

---

### `diffcoach summary`

**Generate a structured PR description.**

```bash
diffcoach summary .
diffcoach summary --base main .
```

Produces a Markdown PR description with:
- Change summary (files, lines, functions)
- Blast radius overview
- Module impact
- Warnings

Best for: Quickly generating a PR description that captures the structural impact of your changes.

---

### `diffcoach hook`

**Install or uninstall the pre-push git hook.**

```bash
# Install
diffcoach hook install

# Uninstall
diffcoach hook uninstall
```

The hook runs `diffcoach check .` before every `git push`. If the review score is below 60, it prints a warning but still allows the push.

Best for: Automatic pre-push checks without manual effort.

---

## 5. Common Workflows

### Workflow 1: Onboarding to a New Codebase

```bash
# Step 1: Get a high-level overview
codemap stats /path/to/project
codemap analyze /path/to/project

# Step 2: See the architecture
codemap modules /path/to/project

# Step 3: Find the entry points
codemap search main /path/to/project

# Step 4: Understand the core files
codemap explain main.c /path/to/project
codemap explain-includes main.c /path/to/project

# Step 5: Generate an onboarding guide
codemap export --format onboarding -o ONBOARDING.md /path/to/project
```

### Workflow 2: Pre-Push Review

```bash
cd /your/git/repo

# Step 1: See what your changes affect
diffcoach blast .

# Step 2: Full check
diffcoach check .

# Step 3: Generate a PR description
diffcoach summary . > pr_description.md
```

### Workflow 3: Refactoring Investigation

```bash
# Step 1: Find the complex hotspots
codemap smells .
codemap complexity .

# Step 2: Find dead code to remove
codemap dead-code .

# Step 3: Understand a specific file's role
codemap explain target_file.py .
codemap why target_file.py other_file.py .

# Step 4: Check what uses the API
codemap api-surface .
```

### Workflow 4: Architecture Health Check

```bash
# Step 1: Health score
codemap health .

# Step 2: Find cycles
codemap cycles .

# Step 3: Find knowledge silos
codemap owners .
codemap hotspots .

# Step 4: Find coupling
codemap coupling .
```

### Workflow 5: Analyzing a GitHub Project

```bash
# Clone and analyze
git clone https://github.com/user/project.git
codemap stats project
codemap analyze project
codemap smells project
codemap modules project
```

---

## 6. Tips & Tricks

### Partial Path Matching

You don't need to type full paths. CodeMap matches by suffix and basename:

```bash
# All of these work to explain src/core/scanner.c:
codemap explain scanner.c .
codemap explain core/scanner.c .
codemap explain src/core/scanner.c .
```

### Caching

CodeMap caches scanner results in `<project>/.codemap/scan_cache.json`. If you modify source files, the cache is automatically invalidated. To force a fresh scan, delete the cache:

```bash
rm -rf /path/to/project/.codemap
```

### Piping and Scripting

Most commands work well with standard Unix tools:

```bash
# Count dead code functions
codemap dead-code . 2>&1 | grep "function" | wc -l

# Export to JSON for custom analysis
codemap export --format json -o analysis.json .
python3 -c "import json; data = json.load(open('analysis.json')); print(len(data['files']))"
```

### Ignoring Vendor Files

CodeMap automatically skips directories like `node_modules`, `vendor`, `.venv`, `__pycache__`, `.git`, `.gradle`, and many others. If results are noisy with vendored code, it means the vendor directory has an unusual name. You can work around this by analyzing a subdirectory:

```bash
# Instead of the whole project:
codemap analyze project

# Analyze just the source:
codemap analyze project/src
```

### Using with Mermaid

Export a dependency diagram and paste it into any Markdown file (GitHub, GitLab, Notion all render Mermaid):

```bash
codemap export --format mermaid-deps . > deps.md
codemap export --format mermaid-calls --root main . > calls.md
```

---

## 7. Troubleshooting

### "codemap-scan: command not found" or scanner not found

The Python CLI looks for the `codemap-scan` binary relative to the package installation. Make sure you've run `make` in the `codemap/` directory and that the binary exists:

```bash
ls codemap/codemap-scan
```

### UnicodeDecodeError

This has been fixed — the CLI handles non-UTF-8 output gracefully. If you still see it, make sure you're using the latest version of the Python package:

```bash
cd codemap/python && pip install -e .
```

### Slow first scan

The first scan of a large project (100K+ files) can take 10-30 seconds. Subsequent scans use the cache and are nearly instant. The scanner skips files over 10MB and binary files automatically.

### Git analysis returns nothing

Git analysis requires:
1. The directory must be a git repository (has a `.git` directory)
2. libgit2 must be installed on your system
3. There must be at least one commit in the repository

```bash
# Check if libgit2 is installed
brew list libgit2   # macOS
dpkg -l libgit2-dev # Debian/Ubuntu
```

### DiffCoach shows no changes

DiffCoach reads the git diff. If there are no unstaged/staged changes:

```bash
# Check what DiffCoach will analyze
git diff            # unstaged
git diff --cached   # staged

# Analyze the last commit instead
diffcoach check --base HEAD~1 .
```

### TUI doesn't render correctly

The TUI requires a terminal with 256-color support and Unicode. Try:

```bash
export TERM=xterm-256color
codemap ui .
```

---

## Supported Languages

| Language   | Extensions              | Deps Extracted             | Symbols Extracted                           |
|------------|--------------------------|----------------------------|--------------------------------------------|
| C          | `.c`, `.h`              | `#include`                 | functions, structs, enums, typedefs, macros |
| C++        | `.cpp`, `.hpp`, `.cc`, `.cxx`, `.hxx` | `#include` | classes, structs, enums, namespaces, functions, methods |
| Python     | `.py`                   | `import`, `from...import`  | classes, functions, methods                 |
| Java       | `.java`                 | `import`                   | classes, interfaces, enums, methods         |
| Rust       | `.rs`                   | `use`, `mod`, `extern crate` | structs, enums, traits, impl methods, functions |
| JavaScript | `.js`, `.jsx`, `.mjs`   | `import`/`export`, `require()` | functions, classes, methods, arrow functions |
| TypeScript | `.ts`, `.tsx`           | Same as JS                 | Same as JS + interfaces, type aliases, enums |
| Go         | `.go`                   | `import`                   | functions, methods, type decls (structs, interfaces) |
| Ruby       | `.rb`                   | `require`, `require_relative` | modules, classes, methods                  |

---

*For a deep dive into how everything works under the hood, see `DEEP_STUDY.md`.*
