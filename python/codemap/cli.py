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


def _run_scanner(directory: str) -> CodeGraph:
    """Run the C scanner on a directory and return a CodeGraph."""
    scanner = _find_scanner()
    result = subprocess.run(
        [scanner, directory],
        capture_output=True, text=True, timeout=120,
    )
    if result.returncode != 0:
        console.print(f"[red]Scanner error:[/red] {result.stderr.strip()}")
        sys.exit(1)

    data = json.loads(result.stdout)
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
    table.add_row("Functions", str(graph.function_count()))
    table.add_row("Local dependencies", str(graph.local_dep_count()))
    table.add_row("Call graph edges", str(len(graph.call_edges)))

    langs = {}
    for f in graph.files.values():
        langs[f.language] = langs.get(f.language, 0) + 1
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
        fn_count = sum(1 for d in f.definitions if d.kind == "function")
        local_deps = sum(1 for d in f.dependencies if d.kind == "local")
        calls_out = sum(1 for r in f.references if r.kind == "call")
        table.add_row(path, f.language, str(f.lines), str(fn_count),
                      str(local_deps), str(calls_out))

    console.print()
    console.print(table)
    console.print()
