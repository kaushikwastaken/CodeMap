"""Export codebase analysis as Mermaid, DOT, JSON, CSV, and onboarding guide."""

from __future__ import annotations
import csv
import io
import json
import os
from collections import defaultdict

from .graph_model import CodeGraph
from .clustering import cluster_modules, get_module_files
from .explain import ExplainEngine
from .git_model import GitData


def export_mermaid_deps(graph: CodeGraph) -> str:
    """Generate a Mermaid dependency diagram."""
    lines = ["graph LR"]

    # sanitize node ID: replace path separators and dots
    def node_id(path: str) -> str:
        return path.replace("/", "_").replace(".", "_").replace("-", "_")

    # group by module
    clustering = cluster_modules(graph)
    modules = get_module_files(clustering)

    for mod_name, files in sorted(modules.items()):
        lines.append(f"    subgraph {node_id(mod_name)}[\"{mod_name}\"]")
        for f in files:
            lines.append(f"        {node_id(f)}[\"{f}\"]")
        lines.append("    end")

    # edges
    for path in graph.files:
        for dep in graph.dep_graph.get(path, []):
            lines.append(f"    {node_id(path)} --> {node_id(dep)}")

    return "\n".join(lines) + "\n"


def export_mermaid_calls(graph: CodeGraph, root_fn: str = "main",
                          max_depth: int = 8) -> str:
    """Generate a Mermaid call graph from a root function."""
    lines = ["graph TD"]
    visited: set[str] = set()

    def add_edges(fn: str, depth: int) -> None:
        if fn in visited or depth > max_depth:
            return
        visited.add(fn)
        for edge in graph.callees_of.get(fn, []):
            if edge.callee not in visited or depth < max_depth:
                lines.append(f"    {fn} --> {edge.callee}")
                add_edges(edge.callee, depth + 1)

    add_edges(root_fn, 0)
    return "\n".join(lines) + "\n"


def export_dot_deps(graph: CodeGraph) -> str:
    """Generate a DOT (Graphviz) dependency graph."""
    lines = ["digraph dependencies {", "    rankdir=LR;",
             '    node [shape=box, style="rounded,filled", fillcolor="#e8f4fd"];']

    clustering = cluster_modules(graph)
    modules = get_module_files(clustering)

    def dot_id(path: str) -> str:
        return '"' + path + '"'

    for mod_name, files in sorted(modules.items()):
        lines.append(f'    subgraph "cluster_{mod_name}" {{')
        lines.append(f'        label="{mod_name}";')
        lines.append('        style="rounded";')
        for f in files:
            fn_count = sum(1 for d in graph.files[f].definitions
                          if d.kind in ("function", "method"))
            lines.append(f'        {dot_id(f)} [label="{os.path.basename(f)}\\n'
                         f'{graph.files[f].lines}L, {fn_count}fn"];')
        lines.append("    }")

    for path in graph.files:
        for dep in graph.dep_graph.get(path, []):
            lines.append(f"    {dot_id(path)} -> {dot_id(dep)};")

    lines.append("}")
    return "\n".join(lines) + "\n"


def export_json_analysis(graph: CodeGraph,
                          git_data: GitData | None = None) -> str:
    """Export full analysis as structured JSON."""
    clustering = cluster_modules(graph)
    modules = get_module_files(clustering)

    result = {
        "summary": {
            "files": graph.file_count(),
            "total_lines": graph.total_lines(),
            "functions": graph.function_count(),
            "local_dependencies": graph.local_dep_count(),
            "call_edges": len(graph.call_edges),
            "modules": len(modules),
        },
        "modules": {
            name: files for name, files in sorted(modules.items())
        },
        "files": {},
        "call_graph": [
            {
                "caller": e.caller,
                "caller_file": e.caller_file,
                "callee": e.callee,
                "callee_file": e.callee_file,
                "line": e.line,
            }
            for e in graph.call_edges
        ],
        "entry_points": graph.entry_points(),
        "leaf_functions": graph.leaf_functions(),
    }

    for path, fnode in sorted(graph.files.items()):
        file_info = {
            "language": fnode.language,
            "lines": fnode.lines,
            "module": clustering.get(path, "Unknown"),
            "local_deps": [d.target for d in fnode.dependencies
                          if d.kind == "local"],
            "functions": [d.name for d in fnode.definitions
                         if d.kind in ("function", "method")],
        }
        if git_data and path in git_data.file_stats:
            gs = git_data.file_stats[path]
            file_info["git"] = {
                "commits": gs.commits,
                "churn": gs.churn,
                "bug_fixes": gs.bug_fix_commits,
                "bus_factor": git_data.bus_factor(path),
            }
        result["files"][path] = file_info

    return json.dumps(result, indent=2) + "\n"


def export_csv_files(graph: CodeGraph,
                      git_data: GitData | None = None) -> str:
    """Export file statistics as CSV."""
    output = io.StringIO()
    writer = csv.writer(output)

    headers = ["file", "language", "lines", "functions", "local_deps",
               "module"]
    if git_data:
        headers.extend(["commits", "churn", "bug_fixes", "bus_factor",
                        "primary_author"])
    writer.writerow(headers)

    clustering = cluster_modules(graph)

    for path in sorted(graph.files.keys()):
        fnode = graph.files[path]
        fn_count = sum(1 for d in fnode.definitions if d.kind in ("function", "method"))
        local_deps = sum(1 for d in fnode.dependencies if d.kind == "local")
        row = [path, fnode.language, fnode.lines, fn_count, local_deps,
               clustering.get(path, "Unknown")]
        if git_data:
            gs = git_data.file_stats.get(path)
            if gs:
                row.extend([gs.commits, gs.churn, gs.bug_fix_commits,
                           git_data.bus_factor(path),
                           git_data.primary_contributor(path) or ""])
            else:
                row.extend(["", "", "", "", ""])
        writer.writerow(row)

    return output.getvalue()


def export_onboarding_guide(graph: CodeGraph,
                             git_data: GitData | None = None) -> str:
    """Generate a markdown onboarding guide for the codebase."""
    engine = ExplainEngine(graph, git_data)
    clustering = cluster_modules(graph)
    modules = get_module_files(clustering)

    lines = []
    lines.append(f"# Codebase Onboarding Guide\n")
    lines.append(f"**Root:** `{graph.root}`\n")
    lines.append(f"## Overview\n")
    lines.append(f"| Metric | Value |")
    lines.append(f"|--------|-------|")
    lines.append(f"| Files | {graph.file_count()} |")
    lines.append(f"| Total Lines | {graph.total_lines():,} |")
    lines.append(f"| Functions | {graph.function_count()} |")
    lines.append(f"| Modules | {len(modules)} |")
    lines.append(f"| Call Graph Edges | {len(graph.call_edges)} |")
    lines.append("")

    # entry points
    entries = graph.entry_points()
    if entries:
        lines.append(f"## Entry Points\n")
        lines.append("Start reading the code from these functions:\n")
        for ep in sorted(entries):
            defs = graph.def_index.get(ep, [])
            if defs:
                fp, sd = defs[0]
                lines.append(f"- **`{ep}()`** in `{fp}` (line {sd.line})")
        lines.append("")

    # modules
    lines.append("## Architecture\n")
    lines.append("The codebase is organized into these modules:\n")

    for mod_name in sorted(modules.keys()):
        mod_expl = engine.explain_module(mod_name)
        if not mod_expl:
            continue

        lines.append(f"### {mod_name}\n")
        lines.append(f"**{len(mod_expl.files)} files, "
                     f"{mod_expl.total_lines:,} lines, "
                     f"{mod_expl.total_functions} functions**\n")

        lines.append("Files:")
        for f in mod_expl.files:
            fn_count = sum(1 for d in graph.files[f].definitions
                          if d.kind in ("function", "method"))
            lines.append(f"- `{f}` ({graph.files[f].lines} lines, "
                        f"{fn_count} functions)")

        if mod_expl.depends_on:
            lines.append(f"\nDepends on: {', '.join(mod_expl.depends_on)}")
        if mod_expl.depended_by:
            lines.append(f"Depended by: {', '.join(mod_expl.depended_by)}")

        if mod_expl.entry_functions:
            lines.append(f"\nEntry points: `{'`, `'.join(mod_expl.entry_functions)}`")
        lines.append("")

    # dependency diagram
    lines.append("## Dependency Diagram\n")
    lines.append("```mermaid")
    lines.append(export_mermaid_deps(graph).rstrip())
    lines.append("```\n")

    return "\n".join(lines) + "\n"
