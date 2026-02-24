"""Load JSON output from the C scanner into the Python graph model."""

from __future__ import annotations
import json
from pathlib import Path

from .graph_model import (
    CodeGraph, FileNode, Dependency, SymbolDef, SymbolRef, CallEdge,
)


def load_from_json(data: dict) -> CodeGraph:
    """Build a CodeGraph from parsed JSON (dict)."""
    graph = CodeGraph(root=data["root"])

    for f in data.get("files", []):
        deps = [
            Dependency(target=d["target"], kind=d["kind"], line=d["line"])
            for d in f.get("dependencies", [])
        ]

        symbols = f.get("symbols", {})
        defs = [
            SymbolDef(
                name=s["name"],
                kind=s["kind"],
                line=s["line"],
                end_line=s["end_line"],
                signature=s.get("signature"),
            )
            for s in symbols.get("definitions", [])
        ]

        refs = [
            SymbolRef(name=r["name"], kind=r["kind"], line=r["line"])
            for r in symbols.get("references", [])
        ]

        node = FileNode(
            path=f["path"],
            language=f["language"],
            lines=f["lines"],
            dependencies=deps,
            definitions=defs,
            references=refs,
        )
        graph.add_file(node)

    for e in data.get("call_graph", []):
        edge = CallEdge(
            caller_file=e["caller_file"],
            caller=e["caller"],
            callee_file=e["callee_file"],
            callee=e["callee"],
            line=e["line"],
        )
        graph.add_call_edge(edge)

    return graph


def load_from_file(path: str | Path) -> CodeGraph:
    """Load a CodeGraph from a JSON file on disk."""
    with open(path) as f:
        data = json.load(f)
    return load_from_json(data)


def load_from_string(s: str) -> CodeGraph:
    """Load a CodeGraph from a JSON string."""
    data = json.loads(s)
    return load_from_json(data)
