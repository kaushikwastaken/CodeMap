"""Tests for the JSON loader and graph model."""

from pathlib import Path
from codemap.loader import load_from_file
from codemap.graph_model import CodeGraph

FIXTURE = Path(__file__).parent / "fixtures" / "simple_project.json"


def test_load_fixture():
    graph = load_from_file(FIXTURE)
    assert isinstance(graph, CodeGraph)
    assert graph.file_count() == 6


def test_file_nodes():
    graph = load_from_file(FIXTURE)
    paths = set(graph.files.keys())
    assert any("main.c" in p for p in paths)
    assert any("parser.c" in p for p in paths)
    assert any("utils.c" in p for p in paths)


def test_dependencies():
    graph = load_from_file(FIXTURE)
    main_file = [f for p, f in graph.files.items() if "main.c" in p][0]
    local_deps = [d.target for d in main_file.dependencies if d.kind == "local"]
    assert "parser.h" in local_deps


def test_symbols():
    graph = load_from_file(FIXTURE)
    parser_file = [f for p, f in graph.files.items() if "parser.c" in p][0]
    fn_names = [d.name for d in parser_file.definitions if d.kind == "function"]
    assert "parser_create" in fn_names
    assert "parser_destroy" in fn_names
    assert "parser_run" in fn_names


def test_call_graph():
    graph = load_from_file(FIXTURE)
    assert len(graph.call_edges) > 0
    caller_names = {e.caller for e in graph.call_edges}
    callee_names = {e.callee for e in graph.call_edges}
    assert "parser_create" in caller_names or "parser_run" in caller_names
    assert "utils_clamp" in callee_names


def test_dep_graph():
    graph = load_from_file(FIXTURE)
    dg = graph.dep_graph
    assert len(dg) > 0
    # parser.c should depend on parser.h
    parser_c = [p for p in graph.files if "parser.c" in p][0]
    parser_deps = dg.get(parser_c, [])
    assert any("parser.h" in d for d in parser_deps)


def test_reverse_dep():
    graph = load_from_file(FIXTURE)
    rdep = graph.reverse_dep
    # parser.h should be depended on by parser.c and main.c
    parser_h = [p for p in graph.files if "parser.h" in p][0]
    dependents = rdep.get(parser_h, [])
    assert any("parser.c" in d for d in dependents)
    assert any("main.c" in d for d in dependents)


def test_entry_points():
    graph = load_from_file(FIXTURE)
    entries = graph.entry_points()
    assert "main" in entries


def test_leaf_functions():
    graph = load_from_file(FIXTURE)
    leaves = graph.leaf_functions()
    assert "utils_clamp" in leaves
