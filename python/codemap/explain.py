"""Explain engine — contextual codebase Q&A from structural analysis."""

from __future__ import annotations
from dataclasses import dataclass, field

from .graph_model import CodeGraph, FileNode, SymbolDef, CallEdge
from .git_model import GitData
from .clustering import cluster_modules


@dataclass
class FileExplanation:
    path: str
    language: str
    lines: int
    module: str
    function_count: int
    includes: list[IncludeInfo]
    included_by: list[str]
    functions_defined: list[str]
    functions_called_from_outside: list[str]
    functions_calling_outside: list[str]
    # git data (optional)
    commits: int | None = None
    churn: int | None = None
    bug_fix_commits: int | None = None
    hotspot_rank: int | None = None
    primary_contributor: str | None = None
    contributor_share: float | None = None
    bus_factor: int | None = None


@dataclass
class IncludeInfo:
    target: str
    kind: str       # "local" or "system"
    line: int
    resolved_path: str | None = None


@dataclass
class FunctionExplanation:
    name: str
    file: str
    line: int
    end_line: int
    signature: str | None
    module: str
    callers: list[CallerInfo]
    callees: list[CalleeInfo]
    # git data (optional)
    commits: int | None = None
    last_changed: str | None = None
    bug_fix_commits: int | None = None


@dataclass
class CallerInfo:
    function: str
    file: str
    line: int


@dataclass
class CalleeInfo:
    function: str
    file: str
    line: int


class ExplainEngine:
    """Generates structural explanations for files and functions."""

    def __init__(self, graph: CodeGraph, git_data: GitData | None = None):
        self.graph = graph
        self.git = git_data
        self._clustering = cluster_modules(graph)
        self._hotspot_ranks: dict[str, int] | None = None

    def _get_hotspot_rank(self, path: str) -> int | None:
        if not self.git:
            return None
        if self._hotspot_ranks is None:
            hotspots = self.git.hotspots(limit=9999)
            self._hotspot_ranks = {
                h.path: i + 1 for i, h in enumerate(hotspots)
            }
        return self._hotspot_ranks.get(path)

    def explain_file(self, path: str) -> FileExplanation | None:
        """Generate a full explanation for a file."""
        # resolve path: allow partial match
        resolved = self._resolve_path(path)
        if not resolved:
            return None

        fnode = self.graph.files[resolved]
        module = self._clustering.get(resolved, "Unknown")

        # includes
        includes = []
        for dep in fnode.dependencies:
            res = self.graph._resolve_dep_target(resolved, dep.target)
            includes.append(IncludeInfo(
                target=dep.target,
                kind=dep.kind,
                line=dep.line,
                resolved_path=res,
            ))

        # included by (reverse deps)
        included_by = self.graph.reverse_dep.get(resolved, [])

        _CALLABLE = {"function", "method"}
        fn_defs = [d.name for d in fnode.definitions if d.kind in _CALLABLE]
        fn_count = len(fn_defs)

        # functions called from outside this file
        called_from_outside = set()
        for edge in self.graph.call_edges:
            if edge.callee_file == resolved and edge.caller_file != resolved:
                called_from_outside.add(edge.callee)

        # functions in this file calling outside
        calling_outside = set()
        for edge in self.graph.call_edges:
            if edge.caller_file == resolved and edge.callee_file != resolved:
                calling_outside.add(edge.caller)

        expl = FileExplanation(
            path=resolved,
            language=fnode.language,
            lines=fnode.lines,
            module=module,
            function_count=fn_count,
            includes=includes,
            included_by=sorted(included_by),
            functions_defined=sorted(fn_defs),
            functions_called_from_outside=sorted(called_from_outside),
            functions_calling_outside=sorted(calling_outside),
        )

        # enrich with git data
        if self.git:
            stats = self.git.file_stats.get(resolved)
            if stats:
                expl.commits = stats.commits
                expl.churn = stats.churn
                expl.bug_fix_commits = stats.bug_fix_commits
                expl.hotspot_rank = self._get_hotspot_rank(resolved)
                expl.primary_contributor = self.git.primary_contributor(resolved)
                share = self.git.contributor_share(resolved)
                if share:
                    expl.contributor_share = share[0][1]
                expl.bus_factor = self.git.bus_factor(resolved)

        return expl

    def explain_function(self, name: str) -> FunctionExplanation | None:
        """Generate a full explanation for a function."""
        # find the definition
        defs = self.graph.def_index.get(name, [])
        if not defs:
            return None

        # prefer implementation files over header/declaration files
        _IMPL_EXTS = {".c", ".cpp", ".cc", ".py", ".java", ".rs", ".go", ".rb",
                      ".js", ".ts", ".jsx", ".tsx", ".mjs"}
        best = None
        for file_path, sym_def in defs:
            if best is None:
                best = (file_path, sym_def)
            else:
                for ext in _IMPL_EXTS:
                    if file_path.endswith(ext):
                        best = (file_path, sym_def)
                        break
        if not best:
            return None

        file_path, sym_def = best
        module = self._clustering.get(file_path, "Unknown")

        # callers
        callers = []
        for edge in self.graph.call_edges:
            if edge.callee == name:
                callers.append(CallerInfo(
                    function=edge.caller,
                    file=edge.caller_file,
                    line=edge.line,
                ))

        # callees
        callees = []
        seen = set()
        for edge in self.graph.call_edges:
            if edge.caller == name and edge.callee not in seen:
                seen.add(edge.callee)
                callees.append(CalleeInfo(
                    function=edge.callee,
                    file=edge.callee_file,
                    line=edge.line,
                ))

        expl = FunctionExplanation(
            name=name,
            file=file_path,
            line=sym_def.line,
            end_line=sym_def.end_line,
            signature=sym_def.signature,
            module=module,
            callers=callers,
            callees=callees,
        )

        # enrich with git data
        if self.git:
            stats = self.git.file_stats.get(file_path)
            if stats:
                expl.commits = stats.commits
                expl.bug_fix_commits = stats.bug_fix_commits
                expl.last_changed = stats.last_author

        return expl

    def _resolve_path(self, query: str) -> str | None:
        """Resolve a partial path query to a full file path."""
        if query in self.graph.files:
            return query

        # suffix match
        matches = [p for p in self.graph.files if p.endswith(query)]
        if len(matches) == 1:
            return matches[0]

        # basename match
        import os
        basename = os.path.basename(query)
        matches = [p for p in self.graph.files
                   if os.path.basename(p) == basename]
        if len(matches) == 1:
            return matches[0]

        # if multiple matches, prefer .c over .h
        c_matches = [m for m in matches if m.endswith(".c")]
        if len(c_matches) == 1:
            return c_matches[0]

        return matches[0] if matches else None

    # --- Advanced explain methods ---

    def explain_includes(self, path: str) -> IncludeChainExplanation | None:
        """Full include chain with symbol usage tracking."""
        resolved = self._resolve_path(path)
        if not resolved:
            return None

        fnode = self.graph.files[resolved]
        chain_entries = []

        for dep in fnode.dependencies:
            if dep.kind == "system":
                chain_entries.append(IncludeChainEntry(
                    target=dep.target, kind="system", line=dep.line,
                    resolved_path=None, symbols_used=[], is_dead=False,
                    transitive_includes=[],
                ))
                continue

            dep_path = self.graph._resolve_dep_target(resolved, dep.target)
            if not dep_path:
                chain_entries.append(IncludeChainEntry(
                    target=dep.target, kind="local", line=dep.line,
                    resolved_path=None, symbols_used=[], is_dead=False,
                    transitive_includes=[],
                ))
                continue

            # find which symbols from the included file are used in this file
            symbols_used = self._find_symbols_used(resolved, dep_path)

            # find transitive includes
            transitive = self._get_transitive_includes(dep_path, set())

            chain_entries.append(IncludeChainEntry(
                target=dep.target,
                kind="local",
                line=dep.line,
                resolved_path=dep_path,
                symbols_used=symbols_used,
                is_dead=len(symbols_used) == 0,
                transitive_includes=transitive,
            ))

        return IncludeChainExplanation(
            path=resolved, entries=chain_entries,
        )

    def explain_why(self, file_a: str, file_b: str) -> WhyExplanation | None:
        """Explain why file_a depends on file_b with exact symbol usage."""
        a = self._resolve_path(file_a)
        b = self._resolve_path(file_b)
        if not a or not b:
            return None

        symbols = self._find_symbols_used(a, b)
        has_direct_dep = b in self.graph.dep_graph.get(a, [])

        # check transitive path
        dep_path = self._find_dep_path(a, b)

        # coupling data
        coupling_pct = None
        if self.git:
            for cc in self.git.co_changes:
                if (cc.file_a == a and cc.file_b == b) or \
                   (cc.file_a == b and cc.file_b == a):
                    coupling_pct = cc.frequency
                    break

        return WhyExplanation(
            file_a=a, file_b=b,
            has_direct_dep=has_direct_dep,
            symbols_used=symbols,
            dep_path=dep_path,
            coupling_frequency=coupling_pct,
        )

    def explain_path(self, file_a: str, file_b: str) -> PathExplanation | None:
        """Find dependency and coupling paths between two files."""
        a = self._resolve_path(file_a)
        b = self._resolve_path(file_b)
        if not a or not b:
            return None

        dep_path = self._find_dep_path(a, b)
        reverse_path = self._find_dep_path(b, a)

        coupling_pct = None
        if self.git:
            for cc in self.git.co_changes:
                if (cc.file_a == a and cc.file_b == b) or \
                   (cc.file_a == b and cc.file_b == a):
                    coupling_pct = cc.frequency
                    break

        return PathExplanation(
            file_a=a, file_b=b,
            forward_dep_path=dep_path,
            reverse_dep_path=reverse_path,
            coupling_frequency=coupling_pct,
        )

    def explain_module(self, module_name: str) -> ModuleExplanation | None:
        """Overview of a module with entry and internal functions."""
        from .clustering import get_module_files
        mod_files = get_module_files(self._clustering)

        # case-insensitive match
        target_mod = None
        for mod in mod_files:
            if mod.lower() == module_name.lower():
                target_mod = mod
                break
        if not target_mod:
            return None

        files = mod_files[target_mod]
        total_lines = sum(self.graph.files[f].lines for f in files)

        _CALLABLE = {"function", "method"}
        all_fns = []
        for f in files:
            for d in self.graph.files[f].definitions:
                if d.kind in _CALLABLE:
                    all_fns.append((f, d.name))

        # entry points: functions called from outside the module
        entry_fns = set()
        internal_fns = set()
        module_files = set(files)

        for fn_file, fn_name in all_fns:
            called_from_outside = False
            for edge in self.graph.call_edges:
                if edge.callee == fn_name and edge.caller_file not in module_files:
                    called_from_outside = True
                    break
            if called_from_outside:
                entry_fns.add(fn_name)
            else:
                internal_fns.add(fn_name)

        # module dependencies
        depends_on = set()
        depended_by = set()
        for f in files:
            for dep_target in self.graph.dep_graph.get(f, []):
                dep_mod = self._clustering.get(dep_target)
                if dep_mod and dep_mod != target_mod:
                    depends_on.add(dep_mod)
            for dependent in self.graph.reverse_dep.get(f, []):
                dep_mod = self._clustering.get(dependent)
                if dep_mod and dep_mod != target_mod:
                    depended_by.add(dep_mod)

        return ModuleExplanation(
            name=target_mod,
            files=files,
            total_lines=total_lines,
            total_functions=len(all_fns),
            entry_functions=sorted(entry_fns),
            internal_functions=sorted(internal_fns),
            depends_on=sorted(depends_on),
            depended_by=sorted(depended_by),
        )

    # --- helper methods ---

    def _find_symbols_used(self, user_file: str,
                            provider_file: str) -> list[SymbolUsage]:
        """Find which symbols from provider_file are used in user_file.

        Checks both direct references (call sites) and transitive symbols
        from headers that the provider includes.
        """
        user = self.graph.files.get(user_file)
        if not user:
            return []

        # collect all symbols provided by the provider file AND its
        # transitive includes (since including a header gives you
        # everything it transitively includes too)
        provided_names: dict[str, tuple[str, SymbolDef]] = {}
        self._collect_provided_symbols(provider_file, provided_names, set())

        usages = []
        seen = set()
        for ref in user.references:
            if ref.name in provided_names and ref.name not in seen:
                seen.add(ref.name)
                src_file, d = provided_names[ref.name]
                usages.append(SymbolUsage(
                    name=ref.name,
                    kind=d.kind,
                    used_at_line=ref.line,
                    defined_at_line=d.line,
                ))

        return usages

    def _collect_provided_symbols(self, path: str,
                                   out: dict[str, tuple[str, SymbolDef]],
                                   visited: set[str]) -> None:
        """Collect all symbols defined in path and its transitive includes."""
        if path in visited:
            return
        visited.add(path)

        fnode = self.graph.files.get(path)
        if not fnode:
            return

        for d in fnode.definitions:
            if d.name not in out:
                out[d.name] = (path, d)

        for dep_target in self.graph.dep_graph.get(path, []):
            self._collect_provided_symbols(dep_target, out, visited)

    def _get_transitive_includes(self, path: str,
                                  visited: set[str]) -> list[str]:
        """Get all transitive includes from a file (deduplicated)."""
        if path in visited:
            return []
        visited.add(path)

        result: list[str] = []
        seen: set[str] = set()
        for dep_target in self.graph.dep_graph.get(path, []):
            if dep_target not in seen:
                seen.add(dep_target)
                result.append(dep_target)
            for t in self._get_transitive_includes(dep_target, visited):
                if t not in seen:
                    seen.add(t)
                    result.append(t)
        return result

    def _find_dep_path(self, start: str, end: str) -> list[str] | None:
        """BFS for shortest dependency path from start to end."""
        from collections import deque

        if start == end:
            return [start]

        queue: deque[list[str]] = deque([[start]])
        visited = {start}

        while queue:
            path = queue.popleft()
            current = path[-1]

            for neighbor in self.graph.dep_graph.get(current, []):
                if neighbor == end:
                    return path + [neighbor]
                if neighbor not in visited:
                    visited.add(neighbor)
                    queue.append(path + [neighbor])

        return None


# --- Advanced explanation data classes ---

@dataclass
class SymbolUsage:
    name: str
    kind: str
    used_at_line: int
    defined_at_line: int


@dataclass
class IncludeChainEntry:
    target: str
    kind: str
    line: int
    resolved_path: str | None
    symbols_used: list[SymbolUsage]
    is_dead: bool
    transitive_includes: list[str]


@dataclass
class IncludeChainExplanation:
    path: str
    entries: list[IncludeChainEntry]


@dataclass
class WhyExplanation:
    file_a: str
    file_b: str
    has_direct_dep: bool
    symbols_used: list[SymbolUsage]
    dep_path: list[str] | None
    coupling_frequency: float | None


@dataclass
class PathExplanation:
    file_a: str
    file_b: str
    forward_dep_path: list[str] | None
    reverse_dep_path: list[str] | None
    coupling_frequency: float | None


@dataclass
class ModuleExplanation:
    name: str
    files: list[str]
    total_lines: int
    total_functions: int
    entry_functions: list[str]
    internal_functions: list[str]
    depends_on: list[str]
    depended_by: list[str]
