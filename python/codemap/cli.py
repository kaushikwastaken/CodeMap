"""CodeMap CLI — codebase architecture analyzer."""

from __future__ import annotations
import json
import os
import subprocess
import sys
from pathlib import Path

import click
from rich.console import Console
from rich.table import Table
from rich.tree import Tree

from .loader import load_from_json
from .graph_model import CodeGraph
from .git_model import load_git_data, GitData
from .clustering import cluster_modules, get_module_files
from .explain import ExplainEngine
from . import export as export_mod

console = Console()


def _find_scanner() -> str:
    """Locate the codemap-scan binary."""
    # check next to the python package (project root)
    pkg_dir = Path(__file__).resolve().parent.parent.parent
    candidate = pkg_dir / "codemap-scan"
    if candidate.is_file():
        return str(candidate)

    # check PATH
    for d in os.environ.get("PATH", "").split(os.pathsep):
        p = Path(d) / "codemap-scan"
        if p.is_file():
            return str(p)

    console.print("[red]Error:[/red] codemap-scan binary not found.")
    console.print("Build it first: cd <project-root> && make")
    sys.exit(1)


def _cache_path(directory: str) -> Path:
    """Get the cache file path — stored in the project's .codemap dir."""
    abs_dir = Path(directory).resolve()
    cache_dir = abs_dir / ".codemap"
    try:
        cache_dir.mkdir(parents=True, exist_ok=True)
    except OSError:
        return Path("/dev/null")
    return cache_dir / "scan_cache.json"


def _should_use_cache(directory: str) -> dict | None:
    """Check if cached analysis is still valid by comparing mtimes."""
    cp = _cache_path(directory)
    if not cp.exists():
        return None

    try:
        with open(cp, "r") as f:
            cached = json.load(f)
    except (json.JSONDecodeError, OSError):
        return None

    cache_time = cp.stat().st_mtime

    dir_path = Path(directory).resolve()
    for root, dirs, files in os.walk(dir_path):
        dirs[:] = [d for d in dirs if d not in {
            ".git", "node_modules", "__pycache__", ".venv", "venv",
            ".build", ".mypy_cache", ".cache", "dist", ".next",
        }]
        for f in files:
            try:
                fpath = Path(root) / f
                if fpath.stat().st_mtime > cache_time:
                    return None
            except OSError:
                continue

    return cached


def _run_scanner(directory: str) -> CodeGraph:
    """Run the C scanner on a directory and return a CodeGraph."""
    cached = _should_use_cache(directory)
    if cached:
        return load_from_json(cached)

    scanner = _find_scanner()
    result = subprocess.run(
        [scanner, directory],
        capture_output=True, timeout=300,
    )
    if result.returncode != 0:
        stderr = result.stderr.decode("utf-8", errors="replace").strip()
        console.print(f"[red]Scanner error:[/red] {stderr}")
        sys.exit(1)

    stdout = result.stdout.decode("utf-8", errors="replace")
    data = json.loads(stdout)

    try:
        cp = _cache_path(directory)
        with open(cp, "w") as f:
            json.dump(data, f)
    except OSError:
        pass

    return load_from_json(data)


@click.group()
@click.version_option(version="0.1.0")
def cli():
    """CodeMap — Codebase architecture analyzer and visualizer."""


@cli.command()
@click.argument("directory", default=".")
def analyze(directory: str):
    """Analyze a codebase and print a structural summary."""
    graph = _run_scanner(directory)

    console.print()
    console.print(f"[bold]CodeMap Analysis:[/bold] {graph.root}")
    console.print()

    table = Table(show_header=False, box=None, padding=(0, 2))
    table.add_column(style="dim")
    table.add_column(style="bold")
    table.add_row("Files", str(graph.file_count()))
    table.add_row("Total lines", f"{graph.total_lines():,}")
    table.add_row("Functions/Methods", str(graph.function_count()))
    table.add_row("Classes/Structs/Traits", str(graph.class_count()))
    table.add_row("Local dependencies", str(graph.local_dep_count()))
    table.add_row("Call graph edges", str(len(graph.call_edges)))

    langs = graph.languages()
    lang_str = ", ".join(f"{lang} ({cnt})" for lang, cnt in sorted(langs.items()))
    table.add_row("Languages", lang_str)

    console.print(table)

    # entry points and leaf functions
    entries = graph.entry_points()
    leaves = graph.leaf_functions()
    if entries:
        console.print(f"\n[dim]Entry points ({len(entries)}):[/dim] {', '.join(sorted(entries))}")
    if leaves:
        console.print(f"[dim]Leaf functions ({len(leaves)}):[/dim] {', '.join(sorted(leaves))}")
    console.print()


@cli.command()
@click.argument("directory", default=".")
@click.option("--type", "graph_type", type=click.Choice(["deps", "calls"]),
              default="deps", help="Graph type to display")
@click.option("--root", "root_fn", default=None,
              help="Root function for call graph (e.g. 'main')")
def graph(directory: str, graph_type: str, root_fn: str | None):
    """Display dependency or call graph."""
    cg = _run_scanner(directory)

    if graph_type == "deps":
        _show_dep_graph(cg)
    else:
        _show_call_graph(cg, root_fn)


def _show_dep_graph(cg: CodeGraph):
    """Show the file dependency graph as a tree."""
    console.print("\n[bold]Dependency Graph[/bold]\n")

    # find root files (files not depended on by others)
    all_files = set(cg.files.keys())
    depended_on = set()
    for targets in cg.dep_graph.values():
        depended_on.update(targets)

    roots = sorted(all_files - depended_on)
    if not roots:
        roots = sorted(all_files)

    for root_file in roots:
        tree = Tree(f"[bold]{root_file}[/bold]")
        _add_dep_children(cg, root_file, tree, visited=set())
        console.print(tree)
    console.print()


def _add_dep_children(cg: CodeGraph, path: str, tree: Tree,
                      visited: set[str]):
    if path in visited:
        return
    visited.add(path)
    for dep in cg.dep_graph.get(path, []):
        child = tree.add(dep)
        _add_dep_children(cg, dep, child, visited)


def _show_call_graph(cg: CodeGraph, root_fn: str | None):
    """Show the call graph from a root function."""
    if not root_fn:
        root_fn = "main"

    console.print(f"\n[bold]Call Graph from {root_fn}()[/bold]\n")

    tree = Tree(f"[bold]{root_fn}()[/bold]")
    _add_call_children(cg, root_fn, tree, visited=set(), depth=0)
    console.print(tree)
    console.print()


def _add_call_children(cg: CodeGraph, fn_name: str, tree: Tree,
                       visited: set[str], depth: int):
    if depth > 10:
        tree.add("[dim]...[/dim]")
        return
    if fn_name in visited:
        tree.add(f"[dim]{fn_name}() (recursive)[/dim]")
        return
    visited.add(fn_name)

    edges = cg.callees_of.get(fn_name, [])
    seen_callees = set()
    for e in edges:
        if e.callee in seen_callees:
            continue
        seen_callees.add(e.callee)
        label = f"{e.callee}()  [dim]{e.callee_file}:{e.line}[/dim]"
        child = tree.add(label)
        _add_call_children(cg, e.callee, child, visited.copy(), depth + 1)


@cli.command()
@click.argument("directory", default=".")
def files(directory: str):
    """List all files with their statistics."""
    cg = _run_scanner(directory)

    table = Table(title="Files")
    table.add_column("File", style="bold")
    table.add_column("Language", style="dim")
    table.add_column("Lines", justify="right")
    table.add_column("Functions", justify="right")
    table.add_column("Deps (local)", justify="right")
    table.add_column("Calls out", justify="right")

    for path in sorted(cg.files.keys()):
        f = cg.files[path]
        fn_count = sum(1 for d in f.definitions
                       if d.kind in ("function", "method"))
        local_deps = sum(1 for d in f.dependencies if d.kind == "local")
        calls_out = sum(1 for r in f.references if r.kind == "call")
        table.add_row(path, f.language, str(f.lines), str(fn_count),
                      str(local_deps), str(calls_out))

    console.print()
    console.print(table)
    console.print()


def _run_git_analysis(directory: str) -> GitData:
    """Run the C scanner in git-only mode and return GitData."""
    scanner = _find_scanner()
    result = subprocess.run(
        [scanner, directory, "--git-only"],
        capture_output=True, text=True, timeout=120,
    )
    if result.returncode != 0:
        console.print(f"[red]Git analysis error:[/red] {result.stderr.strip()}")
        console.print("[dim]Is this directory inside a git repository?[/dim]")
        sys.exit(1)

    data = json.loads(result.stdout)
    return load_git_data(data)


@cli.command()
@click.argument("directory", default=".")
@click.option("--limit", default=20, help="Number of results to show")
def hotspots(directory: str, limit: int):
    """Show files ranked by churn and bug-fix frequency."""
    gd = _run_git_analysis(directory)

    console.print("\n[bold]Hotspots[/bold] (ranked by churn)\n")

    table = Table()
    table.add_column("Rank", justify="right", style="dim")
    table.add_column("File", style="bold")
    table.add_column("Commits", justify="right")
    table.add_column("Churn", justify="right")
    table.add_column("Bug Fixes", justify="right")
    table.add_column("Last Author", style="dim")

    for i, fs in enumerate(gd.hotspots(limit), 1):
        table.add_row(
            str(i), fs.path, str(fs.commits), str(fs.churn),
            str(fs.bug_fix_commits), fs.last_author or "—",
        )

    console.print(table)
    console.print()


@cli.command()
@click.argument("directory", default=".")
@click.option("--min-freq", default=0.5, type=float,
              help="Minimum co-change frequency (0.0 to 1.0)")
@click.option("--min-changes", default=2, type=int,
              help="Minimum number of co-changes")
def coupling(directory: str, min_freq: float, min_changes: int):
    """Show file pairs with high co-change frequency."""
    gd = _run_git_analysis(directory)

    pairs = gd.coupling_pairs(min_frequency=min_freq, min_co_changes=min_changes)

    console.print(f"\n[bold]Coupling Analysis[/bold] (freq >= {min_freq:.0%}, "
                  f"min {min_changes} co-changes)\n")

    if not pairs:
        console.print("[dim]No significant coupling pairs found.[/dim]\n")
        return

    table = Table()
    table.add_column("File A", style="bold")
    table.add_column("File B", style="bold")
    table.add_column("Co-changes", justify="right")
    table.add_column("Frequency", justify="right")

    for p in pairs[:30]:
        table.add_row(
            p.file_a, p.file_b, str(p.co_changes),
            f"{p.frequency:.0%}",
        )

    console.print(table)
    console.print()


@cli.command()
@click.argument("directory", default=".")
def owners(directory: str):
    """Show contributor map and bus factor per file."""
    gd = _run_git_analysis(directory)

    console.print("\n[bold]Ownership & Bus Factor[/bold]\n")

    table = Table()
    table.add_column("File", style="bold")
    table.add_column("Primary Author")
    table.add_column("Share", justify="right")
    table.add_column("Bus Factor", justify="right")
    table.add_column("Contributors", style="dim")

    for path in sorted(gd.file_authors.keys()):
        fa = gd.file_authors[path]
        primary = gd.primary_contributor(path)
        share = gd.contributor_share(path)
        primary_share = f"{share[0][1]:.0%}" if share else "—"
        bf = gd.bus_factor(path)
        contribs = ", ".join(a.name for a in fa.authors)
        table.add_row(path, primary or "—", primary_share, str(bf), contribs)

    console.print(table)
    console.print()


@cli.command()
@click.argument("directory", default=".")
def modules(directory: str):
    """Auto-detect architectural modules from dependency structure."""
    cg = _run_scanner(directory)
    clustering = cluster_modules(cg)
    mod_files = get_module_files(clustering)

    console.print(f"\n[bold]Detected {len(mod_files)} Module(s)[/bold]\n")

    for mod_name in sorted(mod_files.keys()):
        files = mod_files[mod_name]
        tree = Tree(f"[bold]{mod_name}[/bold] ({len(files)} files)")
        for f in files:
            fn_count = sum(1 for d in cg.files[f].definitions
                          if d.kind in ("function", "method"))
            tree.add(f"[dim]{f}[/dim]  ({cg.files[f].lines} lines, "
                     f"{fn_count} functions)")
        console.print(tree)
        console.print()
    console.print()


def _try_git_analysis(directory: str) -> GitData | None:
    """Attempt git analysis; return None silently if not a git repo."""
    scanner = _find_scanner()
    result = subprocess.run(
        [scanner, directory, "--git-only"],
        capture_output=True, text=True, timeout=120,
    )
    if result.returncode != 0:
        return None
    try:
        data = json.loads(result.stdout)
        return load_git_data(data)
    except (json.JSONDecodeError, KeyError):
        return None


def _build_engine(directory: str) -> ExplainEngine:
    """Build a full ExplainEngine with scan data and optional git data."""
    cg = _run_scanner(directory)
    git_data = _try_git_analysis(directory)
    return ExplainEngine(cg, git_data)


@cli.command()
@click.argument("target")
@click.argument("directory", default=".")
def explain(target: str, directory: str):
    """Explain a file or function in the codebase.

    TARGET is a filename (e.g. sensor.c) or function name (e.g. sensor_read).
    """
    engine = _build_engine(directory)

    # try file first, then function
    file_expl = engine.explain_file(target)
    if file_expl:
        _render_file_explanation(file_expl)
        return

    fn_expl = engine.explain_function(target)
    if fn_expl:
        _render_function_explanation(fn_expl)
        return

    console.print(f"[red]Not found:[/red] '{target}' is not a recognized "
                  f"file or function in this codebase.")


def _render_file_explanation(expl):
    """Render a file explanation with rich formatting."""
    from .explain import FileExplanation
    console.print()
    console.print(f"[bold]{expl.path}[/bold]")
    console.print(f"  Module: [cyan]{expl.module}[/cyan]  |  "
                  f"Language: {expl.language}  |  "
                  f"{expl.lines} lines  |  "
                  f"{expl.function_count} functions")
    console.print()

    # includes
    if expl.includes:
        console.print("  [bold]Includes:[/bold]")
        for inc in expl.includes:
            kind_label = "local" if inc.kind == "local" else "system"
            resolved = f" → {inc.resolved_path}" if inc.resolved_path else ""
            console.print(f"    [dim]line {inc.line}:[/dim]  "
                          f"{'\"' if inc.kind == 'local' else '<'}"
                          f"{inc.target}"
                          f"{'\"' if inc.kind == 'local' else '>'}"
                          f"  [dim]({kind_label}{resolved})[/dim]")
        console.print()

    # included by
    if expl.included_by:
        console.print(f"  [bold]Included by ({len(expl.included_by)}):[/bold]  "
                      + ", ".join(expl.included_by))
        console.print()

    # functions
    if expl.functions_defined:
        console.print(f"  [bold]Functions defined ({len(expl.functions_defined)}):[/bold]  "
                      + ", ".join(expl.functions_defined))

    if expl.functions_called_from_outside:
        console.print(f"  [bold]Entry points (called from outside):[/bold]  "
                      + ", ".join(expl.functions_called_from_outside))

    if expl.functions_calling_outside:
        console.print(f"  [bold]Calls outside this file:[/bold]  "
                      + ", ".join(expl.functions_calling_outside))

    # git stats
    if expl.commits is not None:
        console.print()
        console.print("  [bold]Git history:[/bold]")
        console.print(f"    Commits: {expl.commits}  |  "
                      f"Churn: {expl.churn}  |  "
                      f"Bug fixes: {expl.bug_fix_commits}")
        if expl.hotspot_rank:
            console.print(f"    Hotspot rank: #{expl.hotspot_rank}")
        if expl.primary_contributor:
            share_str = (f" ({expl.contributor_share:.0%})"
                        if expl.contributor_share else "")
            console.print(f"    Primary contributor: "
                          f"{expl.primary_contributor}{share_str}  |  "
                          f"Bus factor: {expl.bus_factor}")
    console.print()


def _render_function_explanation(expl):
    """Render a function explanation with rich formatting."""
    console.print()
    console.print(f"[bold]{expl.name}()[/bold]")
    if expl.signature:
        console.print(f"  [dim]{expl.signature}[/dim]")
    console.print(f"  Defined in [cyan]{expl.file}[/cyan] at "
                  f"lines {expl.line}–{expl.end_line}")
    console.print(f"  Module: [cyan]{expl.module}[/cyan]")
    console.print()

    # callers
    if expl.callers:
        console.print(f"  [bold]Called by ({len(expl.callers)}):[/bold]")
        for c in expl.callers:
            console.print(f"    {c.function}()  [dim]{c.file}:{c.line}[/dim]")
    else:
        console.print("  [bold]Called by:[/bold]  [dim]nobody (entry point)[/dim]")
    console.print()

    # callees
    if expl.callees:
        console.print(f"  [bold]Calls ({len(expl.callees)}):[/bold]")
        for c in expl.callees:
            console.print(f"    {c.function}()  [dim]{c.file}:{c.line}[/dim]")
    else:
        console.print("  [bold]Calls:[/bold]  [dim]nothing (leaf function)[/dim]")

    # git stats
    if expl.commits is not None:
        console.print()
        console.print(f"  [bold]Git:[/bold]  {expl.commits} commits  |  "
                      f"{expl.bug_fix_commits} bug fixes  |  "
                      f"Last by: {expl.last_changed}")
    console.print()


@cli.command("explain-includes")
@click.argument("target")
@click.argument("directory", default=".")
def explain_includes(target: str, directory: str):
    """Show the full include chain for a file with symbol usage analysis."""
    engine = _build_engine(directory)
    expl = engine.explain_includes(target)
    if not expl:
        console.print(f"[red]Not found:[/red] '{target}'")
        return

    console.print(f"\n[bold]Include chain for {expl.path}[/bold]\n")

    for entry in expl.entries:
        kind_tag = "[dim]system[/dim]" if entry.kind == "system" else "local"
        dead_tag = "  [red]DEAD INCLUDE[/red]" if entry.is_dead else ""
        resolved = f" → {entry.resolved_path}" if entry.resolved_path else ""

        console.print(f"  [dim]line {entry.line}:[/dim]  {entry.target}  "
                      f"({kind_tag}{resolved}){dead_tag}")

        if entry.symbols_used:
            for sym in entry.symbols_used:
                console.print(f"    uses [cyan]{sym.name}[/cyan] ({sym.kind}) "
                              f"at line {sym.used_at_line}")

        if entry.transitive_includes:
            console.print(f"    [dim]also pulls in: "
                          f"{', '.join(entry.transitive_includes)}[/dim]")

    dead_count = sum(1 for e in expl.entries
                     if e.is_dead and e.kind == "local")
    if dead_count > 0:
        console.print(f"\n  [yellow]Warning: {dead_count} dead include(s) "
                      f"detected (included but no symbols used)[/yellow]")
    console.print()


@cli.command("why")
@click.argument("file_a")
@click.argument("file_b")
@click.argument("directory", default=".")
def why_command(file_a: str, file_b: str, directory: str):
    """Explain why FILE_A depends on FILE_B with exact symbol usage."""
    engine = _build_engine(directory)
    expl = engine.explain_why(file_a, file_b)
    if not expl:
        console.print(f"[red]Could not resolve files.[/red]")
        return

    console.print(f"\n[bold]Why does {expl.file_a} depend on {expl.file_b}?[/bold]\n")

    if expl.has_direct_dep:
        console.print("  [green]Direct dependency:[/green] yes (via #include)")
    else:
        console.print("  [dim]Direct dependency:[/dim] no")

    if expl.dep_path and not expl.has_direct_dep:
        path_str = " → ".join(expl.dep_path)
        console.print(f"  [yellow]Indirect path:[/yellow] {path_str}")

    if expl.symbols_used:
        console.print(f"\n  [bold]Symbols used from {expl.file_b}:[/bold]")
        for sym in expl.symbols_used:
            console.print(f"    [cyan]{sym.name}[/cyan] ({sym.kind}) "
                          f"— used at line {sym.used_at_line}, "
                          f"defined at line {sym.defined_at_line}")
        console.print(f"\n  If you remove this dependency, "
                      f"[red]{len(expl.symbols_used)} usage(s) would break.[/red]")
    else:
        console.print(f"\n  [dim]No direct symbol usage found from "
                      f"{expl.file_b} in {expl.file_a}.[/dim]")

    if expl.coupling_frequency is not None:
        console.print(f"\n  [bold]Coupling:[/bold] these files change together "
                      f"in {expl.coupling_frequency:.0%} of commits.")
    console.print()


@cli.command("explain-path")
@click.argument("file_a")
@click.argument("file_b")
@click.argument("directory", default=".")
def explain_path(file_a: str, file_b: str, directory: str):
    """Find dependency and coupling paths between two files."""
    engine = _build_engine(directory)
    expl = engine.explain_path(file_a, file_b)
    if not expl:
        console.print(f"[red]Could not resolve files.[/red]")
        return

    console.print(f"\n[bold]Paths between {expl.file_a} and {expl.file_b}[/bold]\n")

    if expl.forward_dep_path:
        path_str = " → ".join(expl.forward_dep_path)
        console.print(f"  [green]Dependency path ({expl.file_a} → {expl.file_b}):[/green]")
        console.print(f"    {path_str}")
    else:
        console.print(f"  [dim]{expl.file_a} does not depend on {expl.file_b}[/dim]")

    if expl.reverse_dep_path:
        path_str = " → ".join(expl.reverse_dep_path)
        console.print(f"  [green]Reverse path ({expl.file_b} → {expl.file_a}):[/green]")
        console.print(f"    {path_str}")

    if expl.coupling_frequency is not None:
        console.print(f"\n  [bold]Coupling:[/bold] co-change frequency "
                      f"{expl.coupling_frequency:.0%}")
    console.print()


@cli.command("explain-module")
@click.argument("module_name")
@click.argument("directory", default=".")
def explain_module(module_name: str, directory: str):
    """Show module overview with entry points and internal functions."""
    engine = _build_engine(directory)
    expl = engine.explain_module(module_name)
    if not expl:
        console.print(f"[red]Module not found:[/red] '{module_name}'")
        console.print("[dim]Run 'codemap modules' to see available modules.[/dim]")
        return

    console.print(f"\n[bold]Module: {expl.name}[/bold]")
    console.print(f"  {len(expl.files)} files  |  "
                  f"{expl.total_lines:,} lines  |  "
                  f"{expl.total_functions} functions\n")

    console.print("  [bold]Files:[/bold]")
    for f in expl.files:
        console.print(f"    {f}")

    if expl.depends_on:
        console.print(f"\n  [bold]Depends on:[/bold]  {', '.join(expl.depends_on)}")
    if expl.depended_by:
        console.print(f"  [bold]Depended by:[/bold]  {', '.join(expl.depended_by)}")

    if expl.entry_functions:
        console.print(f"\n  [bold]Entry points (called from outside):[/bold]  "
                      f"{', '.join(expl.entry_functions)}")
    if expl.internal_functions:
        console.print(f"  [bold]Internal only:[/bold]  "
                      f"{', '.join(expl.internal_functions)}")
    console.print()


@cli.command("stats")
@click.argument("directory", default=".")
def stats_cmd(directory: str):
    """Print a compact one-line codebase summary."""
    cg = _run_scanner(directory)
    clustering = cluster_modules(cg)
    mod_files = get_module_files(clustering)

    langs = cg.languages()
    lang_str = ", ".join(f"{v} {k}" for k, v in sorted(langs.items()))

    console.print(
        f"[bold]{cg.file_count()}[/bold] files  |  "
        f"[bold]{cg.total_lines():,}[/bold] lines  |  "
        f"[bold]{cg.function_count()}[/bold] functions  |  "
        f"[bold]{cg.class_count()}[/bold] classes  |  "
        f"[bold]{len(mod_files)}[/bold] modules  |  "
        f"[bold]{len(cg.call_edges)}[/bold] call edges  |  "
        f"{lang_str}"
    )


@cli.command("health")
@click.argument("directory", default=".")
def health_cmd(directory: str):
    """Compute a codebase health score with actionable diagnostics."""
    cg = _run_scanner(directory)
    git_data = _try_git_analysis(directory)
    clustering = cluster_modules(cg)
    mod_files = get_module_files(clustering)

    score = 100
    issues: list[tuple[str, str, int]] = []  # (severity, message, penalty)

    # check 1: dependency cycles (run scanner with --cycles)
    scanner = _find_scanner()
    import subprocess as sp
    res = sp.run([scanner, directory, "--cycles"],
                 capture_output=True, timeout=120)
    if res.returncode == 0:
        stderr_text = res.stderr.decode("utf-8", errors="replace")
        cycle_count = stderr_text.count("Cycle ")
        if cycle_count > 0:
            penalty = min(20, cycle_count * 5)
            score -= penalty
            issues.append(("error",
                           f"{cycle_count} dependency cycle(s) detected",
                           penalty))

    # check 2: orphan files (files with no deps and not depended on)
    all_in_deps = set()
    all_depended = set()
    for path, targets in cg.dep_graph.items():
        if targets:
            all_in_deps.add(path)
        all_depended.update(targets)
    orphans = [p for p in cg.files
               if p not in all_in_deps and p not in all_depended]
    if orphans:
        penalty = min(10, len(orphans) * 2)
        score -= penalty
        issues.append(("warning",
                       f"{len(orphans)} orphan file(s) with no dependencies",
                       penalty))

    # check 3: god files (files with too many functions)
    god_files = [(p, sum(1 for d in f.definitions if d.kind in ("function", "method")))
                 for p, f in cg.files.items()
                 if sum(1 for d in f.definitions if d.kind in ("function", "method")) > 15]
    if god_files:
        penalty = min(15, len(god_files) * 5)
        score -= penalty
        for path, fn_count in god_files:
            issues.append(("warning",
                           f"{path} has {fn_count} functions (consider splitting)",
                           0))

    # check 4: large files (> 300 lines)
    large_files = [(p, f.lines) for p, f in cg.files.items()
                   if f.lines > 300]
    if large_files:
        penalty = min(10, len(large_files) * 3)
        score -= penalty
        for path, lines in large_files:
            issues.append(("warning",
                           f"{path} has {lines} lines (consider refactoring)",
                           0))

    # check 5: high fan-in functions (called from many places)
    for fn_name, edges in cg.callers_of.items():
        unique_callers = len({e.caller for e in edges})
        if unique_callers > 10:
            issues.append(("info",
                           f"{fn_name}() has {unique_callers} callers "
                           f"(high coupling risk)", 0))

    # check 6: module balance
    if mod_files:
        sizes = [len(files) for files in mod_files.values()]
        max_size = max(sizes)
        min_size = min(sizes)
        if max_size > 3 * min_size and max_size > 5:
            penalty = 5
            score -= penalty
            issues.append(("info",
                           f"Module size imbalance: largest has {max_size} "
                           f"files, smallest has {min_size}", penalty))

    # check 7: git health (if available)
    if git_data:
        hotspots = git_data.hotspots(5)
        for hs in hotspots:
            if hs.bug_fix_commits > 3:
                issues.append(("warning",
                               f"{hs.path} has {hs.bug_fix_commits} bug-fix "
                               f"commits (reliability risk)", 0))

        # bus factor (only warn if most files have >1 contributors)
        bf1_count = sum(1 for path in git_data.file_authors
                        if git_data.bus_factor(path) == 1)
        total_fa = len(git_data.file_authors)
        if total_fa > 0 and bf1_count < total_fa * 0.8:
            for path in git_data.file_authors:
                if git_data.bus_factor(path) == 1:
                    issues.append(("info",
                                   f"{path} has bus factor 1 "
                                   f"(single contributor)", 0))

    score = max(0, min(100, score))

    # render
    if score >= 80:
        score_color = "green"
        verdict = "Healthy"
    elif score >= 60:
        score_color = "yellow"
        verdict = "Needs Attention"
    else:
        score_color = "red"
        verdict = "At Risk"

    console.print(f"\n[bold]Codebase Health: "
                  f"[{score_color}]{score}/100 — {verdict}"
                  f"[/{score_color}][/bold]\n")

    errors = [i for i in issues if i[0] == "error"]
    warnings = [i for i in issues if i[0] == "warning"]
    infos = [i for i in issues if i[0] == "info"]

    if errors:
        for _, msg, _ in errors:
            console.print(f"  [red]✗[/red] {msg}")
    if warnings:
        for _, msg, _ in warnings:
            console.print(f"  [yellow]⚠[/yellow] {msg}")
    if infos:
        for _, msg, _ in infos:
            console.print(f"  [dim]ℹ[/dim] {msg}")

    if not issues:
        console.print("  [green]✓ No issues detected[/green]")
    console.print()


@cli.command("search")
@click.argument("query")
@click.argument("directory", default=".")
def search_cmd(query: str, directory: str):
    """Search for files, functions, and symbols by name."""
    cg = _run_scanner(directory)
    clustering = cluster_modules(cg)
    q = query.lower()

    console.print(f"\n[bold]Search results for '{query}'[/bold]\n")
    found = False

    # files
    matching_files = [(p, f) for p, f in cg.files.items()
                      if q in p.lower()]
    if matching_files:
        found = True
        console.print(f"  [bold]Files ({len(matching_files)}):[/bold]")
        for path, fnode in matching_files:
            mod = clustering.get(path, "")
            fn_count = sum(1 for d in fnode.definitions
                           if d.kind in ("function", "method"))
            console.print(f"    [cyan]{path}[/cyan]  ({fnode.lines}L, "
                          f"{fn_count}fn, module: {mod})")
        console.print()

    # functions (deduplicate: prefer .c definition over .h declaration)
    matching_fns = [(name, defs) for name, defs in cg.def_index.items()
                    if q in name.lower() and
                    any(d[1].kind == "function" for d in defs)]
    if matching_fns:
        found = True
        console.print(f"  [bold]Functions ({len(matching_fns)}):[/bold]")
        for name, defs in sorted(matching_fns):
            fn_defs = [(fp, d) for fp, d in defs if d.kind in ("function", "method")]
            # prefer .c file over .h file for display
            c_defs = [x for x in fn_defs if x[0].endswith(".c")]
            best = c_defs[0] if c_defs else fn_defs[0]
            fp, d = best
            sig = f"  {d.signature}" if d.signature else ""
            console.print(f"    [green]{name}()[/green]  "
                          f"[dim]{fp}:{d.line}{sig}[/dim]")
        console.print()

    # structs/enums
    matching_types = [(name, defs) for name, defs in cg.def_index.items()
                      if q in name.lower() and
                      any(d[1].kind in ("struct", "enum") for d in defs)]
    if matching_types:
        found = True
        console.print(f"  [bold]Types ({len(matching_types)}):[/bold]")
        for name, defs in sorted(matching_types):
            type_defs = [(fp, d) for fp, d in defs
                         if d.kind in ("struct", "enum")]
            for fp, d in type_defs:
                console.print(f"    [magenta]{d.kind} {name}[/magenta]  "
                              f"[dim]{fp}:{d.line}[/dim]")
        console.print()

    if not found:
        console.print(f"  [dim]No results for '{query}'[/dim]\n")


@cli.command("cycles")
@click.argument("directory", default=".")
def cycles_cmd(directory: str):
    """Detect and display dependency cycles."""
    scanner = _find_scanner()
    result = subprocess.run(
        [scanner, directory, "--cycles"],
        capture_output=True, text=True, timeout=120,
    )
    if result.returncode != 0:
        console.print(f"[red]Scanner error:[/red] {result.stderr.strip()}")
        return

    data = json.loads(result.stdout)
    cycles = data.get("cycles", [])

    if not cycles:
        console.print("\n[green]No dependency cycles detected.[/green]\n")
        return

    console.print(f"\n[bold red]{len(cycles)} dependency cycle(s) "
                  f"detected:[/bold red]\n")

    for i, cycle in enumerate(cycles, 1):
        files = cycle.get("files", [])
        cycle_str = " ↔ ".join(files)
        console.print(f"  [yellow]Cycle {i}:[/yellow] {cycle_str}")

    console.print(f"\n[dim]Dependency cycles increase coupling and make "
                  f"the codebase harder to maintain.[/dim]\n")


@cli.command("complexity")
@click.argument("directory", default=".")
@click.option("--limit", default=20, help="Number of functions to show")
def complexity_cmd(directory: str, limit: int):
    """Rank functions by structural complexity (fan-in + fan-out + size)."""
    cg = _run_scanner(directory)
    clustering = cluster_modules(cg)

    fn_scores: list[tuple[str, str, int, int, int, int, str]] = []

    seen: set[str] = set()
    for fn_name, defs in cg.def_index.items():
        fn_defs = [(fp, d) for fp, d in defs if d.kind in ("function", "method")]
        if not fn_defs:
            continue
        # prefer .c definition for accurate line counts
        c_defs = [x for x in fn_defs if x[0].endswith(".c")]
        best_path, best_def = c_defs[0] if c_defs else fn_defs[0]

        callers = len({e.caller
                      for e in cg.callers_of.get(fn_name, [])})
        callees = len({e.callee
                      for e in cg.callees_of.get(fn_name, [])})
        size = max(1, best_def.end_line - best_def.line + 1)
        complexity = callers + callees + (size // 10)
        mod = clustering.get(best_path, "")

        fn_scores.append((fn_name, best_path, callers, callees,
                          size, complexity, mod))

    fn_scores.sort(key=lambda x: x[5], reverse=True)

    console.print(f"\n[bold]Function Complexity Ranking[/bold] "
                  f"(fan-in + fan-out + size/10)\n")

    table = Table()
    table.add_column("Rank", justify="right", style="dim")
    table.add_column("Function", style="bold")
    table.add_column("File", style="dim")
    table.add_column("Callers", justify="right")
    table.add_column("Callees", justify="right")
    table.add_column("Lines", justify="right")
    table.add_column("Score", justify="right", style="bold")
    table.add_column("Module", style="dim")

    for i, (name, path, callers, callees, size, score, mod) in \
            enumerate(fn_scores[:limit], 1):
        table.add_row(str(i), f"{name}()", path,
                      str(callers), str(callees), str(size),
                      str(score), mod)

    console.print(table)
    console.print()


@cli.command("ui")
@click.argument("directory", default=".")
def ui_cmd(directory: str):
    """Launch the interactive TUI explorer."""
    cg = _run_scanner(directory)
    git_data = _try_git_analysis(directory)

    from .tui import CodeMapTUI
    app = CodeMapTUI(cg, git_data)
    app.run()


@cli.command("export")
@click.argument("directory", default=".")
@click.option("--format", "fmt",
              type=click.Choice(["mermaid-deps", "mermaid-calls", "dot",
                                "json", "csv", "onboarding"]),
              default="onboarding", help="Export format")
@click.option("--output", "-o", "output_path", default=None,
              help="Output file path (default: stdout)")
@click.option("--root", "root_fn", default="main",
              help="Root function for call graph exports")
def export_cmd(directory: str, fmt: str, output_path: str | None,
               root_fn: str):
    """Export analysis in various formats."""
    cg = _run_scanner(directory)
    git_data = _try_git_analysis(directory)

    if fmt == "mermaid-deps":
        content = export_mod.export_mermaid_deps(cg)
    elif fmt == "mermaid-calls":
        content = export_mod.export_mermaid_calls(cg, root_fn)
    elif fmt == "dot":
        content = export_mod.export_dot_deps(cg)
    elif fmt == "json":
        content = export_mod.export_json_analysis(cg, git_data)
    elif fmt == "csv":
        content = export_mod.export_csv_files(cg, git_data)
    elif fmt == "onboarding":
        content = export_mod.export_onboarding_guide(cg, git_data)
    else:
        console.print(f"[red]Unknown format: {fmt}[/red]")
        return

    if output_path:
        with open(output_path, "w") as f:
            f.write(content)
        console.print(f"[green]Written to {output_path}[/green]")
    else:
        console.print(content)


@cli.command("dead-code")
@click.argument("directory", default=".")
@click.option("--limit", default=50, help="Maximum results to show")
def dead_code_cmd(directory: str, limit: int):
    """Find functions and methods that are never called (dead code candidates)."""
    cg = _run_scanner(directory)
    clustering = cluster_modules(cg)

    dead = cg.dead_code_candidates()

    console.print(f"\n[bold]Dead Code Candidates[/bold] "
                  f"({len(dead)} unreferenced functions/methods)\n")

    if not dead:
        console.print("  [green]No dead code candidates found.[/green]\n")
        return

    table = Table()
    table.add_column("Function", style="bold")
    table.add_column("File", style="dim")
    table.add_column("Lines", justify="right")
    table.add_column("Kind")
    table.add_column("Module", style="dim")

    for path, sym in dead[:limit]:
        size = max(1, sym.end_line - sym.line + 1)
        mod = clustering.get(path, "")
        table.add_row(f"{sym.name}()", path, str(size), sym.kind, mod)

    console.print(table)
    if len(dead) > limit:
        console.print(f"\n  [dim]... and {len(dead) - limit} more[/dim]")
    console.print()


@cli.command("api-surface")
@click.argument("directory", default=".")
def api_surface_cmd(directory: str):
    """Show the public API surface — functions called from other files."""
    cg = _run_scanner(directory)
    clustering = cluster_modules(cg)

    surface = cg.api_surface()

    total = sum(len(v) for v in surface.values())
    console.print(f"\n[bold]API Surface[/bold] "
                  f"({total} public functions across {len(surface)} files)\n")

    if not surface:
        console.print("  [dim]No cross-file function calls found.[/dim]\n")
        return

    for path in sorted(surface.keys()):
        syms = surface[path]
        mod = clustering.get(path, "")
        console.print(f"  [bold]{path}[/bold]  [dim]({mod})[/dim]")
        for sym in sorted(syms, key=lambda s: s.line):
            callers = cg.callers_of.get(sym.name, [])
            external = {c.caller_file for c in callers if c.caller_file != path}
            console.print(f"    [green]{sym.name}()[/green]  "
                          f"[dim]called from {len(external)} file(s)[/dim]")
        console.print()
    console.print()


@cli.command("smells")
@click.argument("directory", default=".")
def smells_cmd(directory: str):
    """Detect architectural smells: god files, high coupling, etc."""
    cg = _run_scanner(directory)
    clustering = cluster_modules(cg)
    git_data = _try_git_analysis(directory)

    console.print("\n[bold]Architectural Smells[/bold]\n")
    found = False

    # god files
    gods = cg.god_files(threshold=15)
    if gods:
        found = True
        console.print(f"  [yellow bold]God Files ({len(gods)}):[/yellow bold]")
        for path, count in gods[:10]:
            console.print(f"    {path} — {count} functions/methods")
        console.print()

    # high fan-in
    high_fan = cg.high_coupling_functions(threshold=8)
    if high_fan:
        found = True
        console.print(f"  [yellow bold]High-Coupling Functions "
                      f"({len(high_fan)}):[/yellow bold]")
        for fn_name, file_count in high_fan[:10]:
            console.print(f"    {fn_name}() — called from {file_count} files")
        console.print()

    # dead code
    dead = cg.dead_code_candidates()
    if dead:
        found = True
        console.print(f"  [yellow bold]Dead Code "
                      f"({len(dead)} unreferenced):[/yellow bold]")
        for path, sym in dead[:10]:
            console.print(f"    {sym.name}() in {path}")
        if len(dead) > 10:
            console.print(f"    [dim]... and {len(dead) - 10} more[/dim]")
        console.print()

    # large files
    large = [(p, f.lines) for p, f in cg.files.items() if f.lines > 500]
    large.sort(key=lambda x: x[1], reverse=True)
    if large:
        found = True
        console.print(f"  [yellow bold]Large Files ({len(large)}):[/yellow bold]")
        for path, lines in large[:10]:
            console.print(f"    {path} — {lines:,} lines")
        console.print()

    # change risk (from git)
    if git_data:
        hotspots = git_data.hotspots(10)
        risky = [(h.path, h.churn, h.bug_fix_commits)
                 for h in hotspots
                 if h.bug_fix_commits > 2 or h.churn > 500]
        if risky:
            found = True
            console.print(f"  [yellow bold]Change Risk "
                          f"({len(risky)} high-risk files):[/yellow bold]")
            for path, churn, bugs in risky:
                console.print(f"    {path} — churn: {churn}, "
                              f"bug fixes: {bugs}")
            console.print()

    if not found:
        console.print("  [green]No architectural smells detected.[/green]\n")
