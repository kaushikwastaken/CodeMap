"""CodeMap Interactive TUI — browse codebase architecture visually."""

from __future__ import annotations

from textual.app import App, ComposeResult
from textual.binding import Binding
from textual.containers import Horizontal, Vertical
from textual.widgets import (
    Header, Footer, Static, Tree, Input, ListView, ListItem,
    Label, TabbedContent, TabPane, RichLog,
)
from textual.reactive import reactive
from rich.text import Text
from rich.table import Table

from .graph_model import CodeGraph
from .git_model import GitData
from .clustering import cluster_modules, get_module_files
from .explain import ExplainEngine


class DetailPanel(RichLog):
    """Right panel showing details about the selected item."""


class SearchInput(Input):
    """Search/query bar at the top."""


class ModuleTree(Tree):
    """Tree widget showing module structure."""


class CodeMapTUI(App):
    """Interactive codebase explorer."""

    TITLE = "CodeMap Explorer"
    CSS = """
    Screen {
        layout: grid;
        grid-size: 2 2;
        grid-columns: 1fr 2fr;
        grid-rows: auto 1fr;
    }

    #search-bar {
        column-span: 2;
        height: 3;
        padding: 0 1;
    }

    #left-panel {
        height: 100%;
        border-right: solid $accent;
    }

    #detail-panel {
        height: 100%;
        padding: 1;
    }

    ModuleTree {
        height: 100%;
    }

    DetailPanel {
        height: 100%;
    }

    TabbedContent {
        height: 100%;
    }

    TabPane {
        height: 100%;
        padding: 0;
    }
    """

    BINDINGS = [
        Binding("q", "quit", "Quit"),
        Binding("/", "focus_search", "Search"),
        Binding("escape", "clear_search", "Clear"),
        Binding("m", "show_modules", "Modules"),
        Binding("f", "show_files", "Files"),
        Binding("c", "show_calls", "Calls"),
        Binding("s", "show_stats", "Stats"),
    ]

    selected_item: reactive[str] = reactive("")

    def __init__(self, graph: CodeGraph, git_data: GitData | None = None):
        super().__init__()
        self.graph = graph
        self.git_data = git_data
        self.engine = ExplainEngine(graph, git_data)
        self.clustering = cluster_modules(graph)
        self.mod_files = get_module_files(self.clustering)

    def compose(self) -> ComposeResult:
        yield Header()
        yield SearchInput(placeholder="Search files, functions, modules...",
                          id="search-bar")
        with Horizontal():
            with Vertical(id="left-panel"):
                with TabbedContent():
                    with TabPane("Modules", id="tab-modules"):
                        yield self._build_module_tree()
                    with TabPane("Files", id="tab-files"):
                        yield self._build_file_list()
                    with TabPane("Calls", id="tab-calls"):
                        yield self._build_call_tree()
            yield DetailPanel(id="detail-panel", wrap=True, markup=True)
        yield Footer()

    def _build_module_tree(self) -> ModuleTree:
        tree = ModuleTree("Codebase", id="module-tree")
        tree.root.expand()

        for mod_name in sorted(self.mod_files.keys()):
            mod_node = tree.root.add(f"[bold]{mod_name}[/bold]",
                                     data=("module", mod_name))
            mod_node.expand()
            for fpath in sorted(self.mod_files[mod_name]):
                fnode = self.graph.files.get(fpath)
                if not fnode:
                    continue
                fn_count = sum(1 for d in fnode.definitions
                               if d.kind in ("function", "method"))
                label = f"{fpath}  [dim]({fnode.lines}L, {fn_count}fn)[/dim]"
                file_node = mod_node.add(label, data=("file", fpath))

                for defn in sorted(fnode.definitions,
                                    key=lambda d: d.name):
                    if defn.kind == "function":
                        file_node.add(
                            f"  {defn.name}()",
                            data=("function", defn.name),
                        )
        return tree

    def _build_file_list(self) -> ListView:
        items = []
        for path in sorted(self.graph.files.keys()):
            f = self.graph.files[path]
            fn_count = sum(1 for d in f.definitions if d.kind in ("function", "method"))
            items.append(
                ListItem(Label(f"{path}  ({f.lines}L, {fn_count}fn)"),
                         name=path)
            )
        return ListView(*items, id="file-list")

    def _build_call_tree(self) -> Tree:
        tree = Tree("Call Graph", id="call-tree")
        tree.root.expand()

        entries = sorted(self.graph.entry_points())
        if not entries:
            entries = ["main"]

        for entry in entries:
            node = tree.root.add(f"[bold]{entry}()[/bold]",
                                 data=("function", entry))
            self._add_callees(node, entry, visited=set(), depth=0)
        return tree

    def _add_callees(self, parent, fn_name: str, visited: set, depth: int):
        if depth > 6 or fn_name in visited:
            return
        visited.add(fn_name)

        edges = self.graph.callees_of.get(fn_name, [])
        seen = set()
        for e in edges:
            if e.callee in seen:
                continue
            seen.add(e.callee)
            label = f"{e.callee}()  [dim]{e.callee_file}[/dim]"
            child = parent.add(label, data=("function", e.callee))
            self._add_callees(child, e.callee, visited.copy(), depth + 1)

    def on_tree_node_selected(self, event: Tree.NodeSelected) -> None:
        if event.node.data:
            kind, name = event.node.data
            self._show_detail(kind, name)

    def on_list_view_selected(self, event: ListView.Selected) -> None:
        if event.item.name:
            self._show_detail("file", event.item.name)

    def on_input_submitted(self, event: Input.Submitted) -> None:
        query = event.value.strip()
        if not query:
            return
        self._search(query)

    def _search(self, query: str):
        detail = self.query_one("#detail-panel", DetailPanel)
        detail.clear()

        results_found = False

        # search files
        matching_files = [p for p in self.graph.files
                          if query.lower() in p.lower()]
        if matching_files:
            results_found = True
            detail.write(Text(f"\nFiles matching '{query}':\n", style="bold"))
            for f in matching_files[:15]:
                detail.write(Text(f"  {f}", style="cyan"))

        # search functions
        matching_fns = [name for name in self.graph.def_index
                        if query.lower() in name.lower()]
        if matching_fns:
            results_found = True
            detail.write(Text(f"\nFunctions matching '{query}':\n",
                              style="bold"))
            for fn in sorted(matching_fns)[:20]:
                defs = self.graph.def_index[fn]
                files = ", ".join(d[0] for d in defs)
                detail.write(Text(f"  {fn}()  in {files}", style="green"))

        # search modules
        matching_mods = [m for m in self.mod_files
                         if query.lower() in m.lower()]
        if matching_mods:
            results_found = True
            detail.write(Text(f"\nModules matching '{query}':\n",
                              style="bold"))
            for m in matching_mods:
                detail.write(
                    Text(f"  {m} ({len(self.mod_files[m])} files)",
                         style="magenta")
                )

        if not results_found:
            detail.write(Text(f"\nNo results for '{query}'", style="red"))

    def _show_detail(self, kind: str, name: str):
        detail = self.query_one("#detail-panel", DetailPanel)
        detail.clear()

        if kind == "file":
            self._show_file_detail(detail, name)
        elif kind == "function":
            self._show_function_detail(detail, name)
        elif kind == "module":
            self._show_module_detail(detail, name)

    def _show_file_detail(self, panel: DetailPanel, path: str):
        expl = self.engine.explain_file(path)
        if not expl:
            panel.write(Text(f"File not found: {path}", style="red"))
            return

        panel.write(Text(f"\n{expl.path}", style="bold"))
        panel.write(Text(f"Module: {expl.module}  |  "
                         f"{expl.language}  |  "
                         f"{expl.lines} lines  |  "
                         f"{expl.function_count} functions\n"))

        if expl.includes:
            panel.write(Text("Includes:", style="bold"))
            for inc in expl.includes:
                resolved = f" → {inc.resolved_path}" if inc.resolved_path else ""
                panel.write(Text(f"  line {inc.line}: {inc.target}{resolved}",
                                 style="dim"))
            panel.write("")

        if expl.included_by:
            panel.write(Text(f"Included by: {', '.join(expl.included_by)}\n"))

        if expl.functions_defined:
            panel.write(Text("Functions defined:", style="bold"))
            for fn in expl.functions_defined:
                panel.write(Text(f"  {fn}()", style="green"))
            panel.write("")

        if expl.functions_called_from_outside:
            panel.write(Text("Entry points (called from outside):",
                              style="bold"))
            for fn in expl.functions_called_from_outside:
                panel.write(Text(f"  {fn}()", style="cyan"))
            panel.write("")

        if expl.commits is not None:
            panel.write(Text("Git history:", style="bold"))
            panel.write(Text(f"  Commits: {expl.commits}  |  "
                             f"Churn: {expl.churn}  |  "
                             f"Bug fixes: {expl.bug_fix_commits}"))
            if expl.hotspot_rank:
                panel.write(Text(f"  Hotspot rank: #{expl.hotspot_rank}"))
            if expl.primary_contributor:
                share = (f" ({expl.contributor_share:.0%})"
                         if expl.contributor_share else "")
                panel.write(Text(f"  Primary: {expl.primary_contributor}"
                                 f"{share}  |  Bus factor: {expl.bus_factor}"))
            panel.write("")

    def _show_function_detail(self, panel: DetailPanel, name: str):
        expl = self.engine.explain_function(name)
        if not expl:
            panel.write(Text(f"Function not found: {name}", style="red"))
            return

        panel.write(Text(f"\n{expl.name}()", style="bold"))
        if expl.signature:
            panel.write(Text(f"  {expl.signature}", style="dim"))
        panel.write(Text(f"  Defined in {expl.file} at "
                         f"lines {expl.line}–{expl.end_line}"))
        panel.write(Text(f"  Module: {expl.module}\n"))

        if expl.callers:
            panel.write(Text(f"Called by ({len(expl.callers)}):", style="bold"))
            for c in expl.callers:
                panel.write(Text(f"  {c.function}()  {c.file}:{c.line}",
                                 style="dim"))
        else:
            panel.write(Text("Called by: nobody (entry point)", style="dim"))

        panel.write("")

        if expl.callees:
            panel.write(Text(f"Calls ({len(expl.callees)}):", style="bold"))
            for c in expl.callees:
                panel.write(Text(f"  {c.function}()  {c.file}:{c.line}",
                                 style="dim"))
        else:
            panel.write(Text("Calls: nothing (leaf function)", style="dim"))

        if expl.commits is not None:
            panel.write(Text(f"\nGit: {expl.commits} commits  |  "
                             f"{expl.bug_fix_commits} bug fixes  |  "
                             f"Last by: {expl.last_changed}"))

    def _show_module_detail(self, panel: DetailPanel, name: str):
        expl = self.engine.explain_module(name)
        if not expl:
            panel.write(Text(f"Module not found: {name}", style="red"))
            return

        panel.write(Text(f"\nModule: {expl.name}", style="bold"))
        panel.write(Text(f"  {len(expl.files)} files  |  "
                         f"{expl.total_lines:,} lines  |  "
                         f"{expl.total_functions} functions\n"))

        panel.write(Text("Files:", style="bold"))
        for f in expl.files:
            panel.write(Text(f"  {f}", style="cyan"))

        if expl.depends_on:
            panel.write(Text(f"\nDepends on: {', '.join(expl.depends_on)}"))
        if expl.depended_by:
            panel.write(Text(f"Depended by: {', '.join(expl.depended_by)}"))

        if expl.entry_functions:
            panel.write(Text(f"\nEntry points: "
                              f"{', '.join(expl.entry_functions)}",
                              style="green"))
        if expl.internal_functions:
            panel.write(Text(f"Internal: "
                              f"{', '.join(expl.internal_functions)}",
                              style="dim"))

    def action_focus_search(self) -> None:
        self.query_one("#search-bar", SearchInput).focus()

    def action_clear_search(self) -> None:
        search = self.query_one("#search-bar", SearchInput)
        search.value = ""
        self.query_one("#detail-panel", DetailPanel).clear()

    def action_show_modules(self) -> None:
        tabs = self.query_one(TabbedContent)
        tabs.active = "tab-modules"

    def action_show_files(self) -> None:
        tabs = self.query_one(TabbedContent)
        tabs.active = "tab-files"

    def action_show_calls(self) -> None:
        tabs = self.query_one(TabbedContent)
        tabs.active = "tab-calls"

    def action_show_stats(self) -> None:
        detail = self.query_one("#detail-panel", DetailPanel)
        detail.clear()
        self._show_overview(detail)

    def _show_overview(self, panel: DetailPanel):
        g = self.graph
        panel.write(Text(f"\nCodeMap Overview: {g.root}\n", style="bold"))

        panel.write(Text(f"  Files:          {g.file_count()}"))
        panel.write(Text(f"  Total lines:    {g.total_lines():,}"))
        panel.write(Text(f"  Functions:      {g.function_count()}"))
        panel.write(Text(f"  Dependencies:   {g.local_dep_count()}"))
        panel.write(Text(f"  Call edges:     {len(g.call_edges)}"))
        panel.write(Text(f"  Modules:        {len(self.mod_files)}"))

        langs = {}
        for f in g.files.values():
            langs[f.language] = langs.get(f.language, 0) + 1
        lang_str = ", ".join(f"{lang} ({cnt})"
                             for lang, cnt in sorted(langs.items()))
        panel.write(Text(f"  Languages:      {lang_str}"))

        entries = sorted(g.entry_points())
        if entries:
            panel.write(Text(f"\n  Entry points:   {', '.join(entries)}",
                              style="green"))

        leaves = sorted(g.leaf_functions())
        if leaves:
            panel.write(Text(f"  Leaf functions: {', '.join(leaves)}",
                              style="dim"))

    def on_mount(self) -> None:
        detail = self.query_one("#detail-panel", DetailPanel)
        self._show_overview(detail)
