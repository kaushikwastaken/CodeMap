"""In-memory graph model for codebase structure."""

from __future__ import annotations
from dataclasses import dataclass, field
from collections import defaultdict


@dataclass
class Dependency:
    target: str
    kind: str       # "local" or "system"
    line: int


@dataclass
class SymbolDef:
    name: str
    kind: str       # "function", "struct", "enum", etc.
    line: int
    end_line: int
    signature: str | None = None


@dataclass
class SymbolRef:
    name: str
    kind: str       # "call", "type_use", "macro_use", "var_use"
    line: int


@dataclass
class FileNode:
    path: str
    language: str
    lines: int
    dependencies: list[Dependency] = field(default_factory=list)
    definitions: list[SymbolDef] = field(default_factory=list)
    references: list[SymbolRef] = field(default_factory=list)


@dataclass
class CallEdge:
    caller_file: str
    caller: str
    callee_file: str
    callee: str
    line: int


class CodeGraph:
    """Central graph model holding all codebase structure data."""

    def __init__(self, root: str):
        self.root = root
        self.files: dict[str, FileNode] = {}
        self.call_edges: list[CallEdge] = []

        # lazily built indices
        self._dep_graph: dict[str, list[str]] | None = None
        self._reverse_dep: dict[str, list[str]] | None = None
        self._callers: dict[str, list[CallEdge]] | None = None
        self._callees: dict[str, list[CallEdge]] | None = None
        self._def_index: dict[str, list[tuple[str, SymbolDef]]] | None = None

    def add_file(self, node: FileNode) -> None:
        self.files[node.path] = node
        self._invalidate()

    def add_call_edge(self, edge: CallEdge) -> None:
        self.call_edges.append(edge)
        self._invalidate()

    def _invalidate(self) -> None:
        self._dep_graph = None
        self._reverse_dep = None
        self._callers = None
        self._callees = None
        self._def_index = None

    # --- Dependency graph ---

    @property
    def dep_graph(self) -> dict[str, list[str]]:
        """Forward dependency adjacency: file -> [files it depends on]."""
        if self._dep_graph is None:
            self._build_dep_graph()
        return self._dep_graph  # type: ignore

    @property
    def reverse_dep(self) -> dict[str, list[str]]:
        """Reverse dependency: file -> [files that depend on it]."""
        if self._reverse_dep is None:
            self._build_dep_graph()
        return self._reverse_dep  # type: ignore

    def _resolve_dep_target(self, referrer: str, target: str) -> str | None:
        """Resolve a dependency target to a file path in the graph."""
        if target in self.files:
            return target

        # try prefixing with referrer's directory
        import os
        ref_dir = os.path.dirname(referrer)
        if ref_dir:
            candidate = os.path.join(ref_dir, target)
            if candidate in self.files:
                return candidate

        # suffix match
        for path in self.files:
            if path.endswith(target) and (
                path == target or path[-(len(target) + 1)] == "/"
            ):
                return path

        return None

    def _build_dep_graph(self) -> None:
        self._dep_graph = defaultdict(list)
        self._reverse_dep = defaultdict(list)
        for path, fnode in self.files.items():
            for dep in fnode.dependencies:
                if dep.kind == "system":
                    continue
                resolved = self._resolve_dep_target(path, dep.target)
                if resolved:
                    self._dep_graph[path].append(resolved)
                    self._reverse_dep[resolved].append(path)

    # --- Call graph ---

    @property
    def callers_of(self) -> dict[str, list[CallEdge]]:
        """Map of 'callee_name' -> list of edges where it is called."""
        if self._callers is None:
            self._build_call_indices()
        return self._callers  # type: ignore

    @property
    def callees_of(self) -> dict[str, list[CallEdge]]:
        """Map of 'caller_name' -> list of edges of functions it calls."""
        if self._callees is None:
            self._build_call_indices()
        return self._callees  # type: ignore

    def _build_call_indices(self) -> None:
        self._callers = defaultdict(list)
        self._callees = defaultdict(list)
        for e in self.call_edges:
            self._callers[e.callee].append(e)
            self._callees[e.caller].append(e)

    # --- Definition index ---

    @property
    def def_index(self) -> dict[str, list[tuple[str, SymbolDef]]]:
        """Map of symbol name -> [(file_path, SymbolDef), ...]."""
        if self._def_index is None:
            self._def_index = defaultdict(list)
            for path, fnode in self.files.items():
                for d in fnode.definitions:
                    self._def_index[d.name].append((path, d))
        return self._def_index

    # --- Queries ---

    def file_count(self) -> int:
        return len(self.files)

    def total_lines(self) -> int:
        return sum(f.lines for f in self.files.values())

    _CALLABLE_KINDS = {"function", "method"}

    def function_count(self) -> int:
        fns: set[str] = set()
        for f in self.files.values():
            for d in f.definitions:
                if d.kind in self._CALLABLE_KINDS:
                    fns.add(d.name)
        return len(fns)

    def class_count(self) -> int:
        classes: set[str] = set()
        for f in self.files.values():
            for d in f.definitions:
                if d.kind in ("class", "struct", "interface", "trait"):
                    classes.add(d.name)
        return len(classes)

    def local_dep_count(self) -> int:
        return sum(
            1 for f in self.files.values()
            for d in f.dependencies if d.kind == "local"
        )

    def entry_points(self) -> list[str]:
        """Functions/methods that are defined but never called."""
        called = {e.callee for e in self.call_edges}
        all_fns: set[str] = set()
        for f in self.files.values():
            for d in f.definitions:
                if d.kind in self._CALLABLE_KINDS:
                    all_fns.add(d.name)
        return sorted(all_fns - called)

    def leaf_functions(self) -> list[str]:
        """Functions/methods that call no other project-defined functions."""
        callers = {e.caller for e in self.call_edges}
        all_fns: set[str] = set()
        for f in self.files.values():
            for d in f.definitions:
                if d.kind in self._CALLABLE_KINDS:
                    all_fns.add(d.name)
        return sorted(all_fns - callers)

    def languages(self) -> dict[str, int]:
        """Map of language -> file count."""
        langs: dict[str, int] = {}
        for f in self.files.values():
            langs[f.language] = langs.get(f.language, 0) + 1
        return langs

    def dead_code_candidates(self) -> list[tuple[str, SymbolDef]]:
        """Functions/methods defined but never referenced anywhere."""
        all_refs: set[str] = set()
        for f in self.files.values():
            for r in f.references:
                all_refs.add(r.name)
        for e in self.call_edges:
            all_refs.add(e.callee)

        dead: list[tuple[str, SymbolDef]] = []
        for path, fnode in self.files.items():
            for d in fnode.definitions:
                if d.kind in self._CALLABLE_KINDS and d.name not in all_refs:
                    if d.name != "main":
                        dead.append((path, d))
        return dead

    def api_surface(self) -> dict[str, list[SymbolDef]]:
        """Public API: symbols defined in a file and called from other files."""
        surface: dict[str, list[SymbolDef]] = {}
        for path, fnode in self.files.items():
            public_syms = []
            for d in fnode.definitions:
                if d.kind not in self._CALLABLE_KINDS:
                    continue
                callers = self.callers_of.get(d.name, [])
                external = [c for c in callers if c.caller_file != path]
                if external:
                    public_syms.append(d)
            if public_syms:
                surface[path] = public_syms
        return surface

    def god_files(self, threshold: int = 15) -> list[tuple[str, int]]:
        """Files with too many function/method definitions."""
        result = []
        for path, fnode in self.files.items():
            fn_count = sum(1 for d in fnode.definitions
                          if d.kind in self._CALLABLE_KINDS)
            if fn_count > threshold:
                result.append((path, fn_count))
        return sorted(result, key=lambda x: x[1], reverse=True)

    def high_coupling_functions(self, threshold: int = 8) -> list[tuple[str, int]]:
        """Functions called from many different files (high fan-in)."""
        result = []
        for fn_name, edges in self.callers_of.items():
            unique_files = len({e.caller_file for e in edges})
            if unique_files >= threshold:
                result.append((fn_name, unique_files))
        return sorted(result, key=lambda x: x[1], reverse=True)
