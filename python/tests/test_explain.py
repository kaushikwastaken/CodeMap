"""Tests for the explain engine."""

from pathlib import Path
from codemap.loader import load_from_file
from codemap.explain import ExplainEngine

FIXTURE = Path(__file__).parent / "fixtures" / "simple_project.json"


def _engine():
    graph = load_from_file(FIXTURE)
    return ExplainEngine(graph)


def test_explain_file_by_basename():
    engine = _engine()
    expl = engine.explain_file("main.c")
    assert expl is not None
    assert expl.path.endswith("main.c")


def test_explain_file_includes():
    engine = _engine()
    expl = engine.explain_file("parser.c")
    assert expl is not None
    targets = [i.target for i in expl.includes]
    assert "parser.h" in targets
    assert "utils.h" in targets


def test_explain_file_module():
    engine = _engine()
    expl = engine.explain_file("main.c")
    assert expl is not None
    assert expl.module  # should have a module name


def test_explain_file_functions():
    engine = _engine()
    expl = engine.explain_file("parser.c")
    assert expl is not None
    assert "parser_create" in expl.functions_defined
    assert "parser_destroy" in expl.functions_defined
    assert "parser_run" in expl.functions_defined


def test_explain_function():
    engine = _engine()
    expl = engine.explain_function("parser_create")
    assert expl is not None
    assert expl.name == "parser_create"
    assert expl.file.endswith("parser.c")
    assert expl.signature is not None


def test_explain_function_callers():
    engine = _engine()
    expl = engine.explain_function("utils_clamp")
    assert expl is not None
    caller_names = [c.function for c in expl.callers]
    assert "parser_run" in caller_names


def test_explain_function_callees():
    engine = _engine()
    expl = engine.explain_function("parser_create")
    assert expl is not None
    callee_names = [c.function for c in expl.callees]
    assert "utils_strdup" in callee_names


def test_explain_nonexistent():
    engine = _engine()
    assert engine.explain_file("nonexistent.c") is None
    assert engine.explain_function("nonexistent_func") is None


def test_explain_entry_points():
    engine = _engine()
    expl = engine.explain_file("main.c")
    assert expl is not None
    assert "main" in expl.functions_defined
