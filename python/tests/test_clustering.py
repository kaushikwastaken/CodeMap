"""Tests for module clustering."""

from pathlib import Path
from codemap.loader import load_from_file
from codemap.clustering import cluster_modules, get_module_files

FIXTURE = Path(__file__).parent / "fixtures" / "simple_project.json"


def test_clustering_assigns_all_files():
    graph = load_from_file(FIXTURE)
    clustering = cluster_modules(graph)
    assert set(clustering.keys()) == set(graph.files.keys())


def test_clustering_produces_modules():
    graph = load_from_file(FIXTURE)
    clustering = cluster_modules(graph)
    mod_files = get_module_files(clustering)
    assert len(mod_files) >= 1


def test_tightly_coupled_files_same_module():
    """parser.c and utils.c both include utils.h, so should cluster together."""
    graph = load_from_file(FIXTURE)
    clustering = cluster_modules(graph)
    parser_c = [p for p in graph.files if "parser.c" in p][0]
    utils_c = [p for p in graph.files if "utils.c" in p][0]
    assert clustering[parser_c] == clustering[utils_c]


def test_module_files_roundtrip():
    graph = load_from_file(FIXTURE)
    clustering = cluster_modules(graph)
    mod_files = get_module_files(clustering)
    # every file should appear exactly once across all modules
    all_files = []
    for files in mod_files.values():
        all_files.extend(files)
    assert len(all_files) == len(set(all_files))
    assert set(all_files) == set(graph.files.keys())
