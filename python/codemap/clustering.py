"""Module clustering via community detection on the dependency graph."""

from __future__ import annotations
import os
from collections import defaultdict

import networkx as nx

from .graph_model import CodeGraph


def cluster_modules(graph: CodeGraph) -> dict[str, str]:
    """
    Auto-detect architectural modules by clustering files based on
    dependency density.

    Returns a dict mapping file_path -> module_name.
    """
    G = _build_undirected_graph(graph)

    if G.number_of_nodes() == 0:
        return {}

    if G.number_of_edges() == 0:
        return {path: _module_name_for_files([path]) for path in graph.files}

    communities = nx.community.louvain_communities(G, seed=42)

    result = {}
    for community in communities:
        members = sorted(community)
        name = _module_name_for_files(members)
        for f in members:
            result[f] = name

    # files not in any community (isolates)
    for path in graph.files:
        if path not in result:
            result[path] = _module_name_for_files([path])

    return result


def get_module_files(clustering: dict[str, str]) -> dict[str, list[str]]:
    """Invert the clustering: module_name -> [file_paths]."""
    modules: dict[str, list[str]] = defaultdict(list)
    for path, module in clustering.items():
        modules[module].append(path)
    for mod in modules:
        modules[mod].sort()
    return dict(modules)


def _build_undirected_graph(graph: CodeGraph) -> nx.Graph:
    """Build an undirected graph from local dependencies for clustering."""
    G = nx.Graph()
    for path in graph.files:
        G.add_node(path)

    for path in graph.files:
        for dep_target in graph.dep_graph.get(path, []):
            if dep_target in graph.files:
                G.add_edge(path, dep_target)

    return G


def _module_name_for_files(paths: list[str]) -> str:
    """
    Generate a module name from a set of file paths.

    Strategy: find the deepest common directory, then use the most
    common basename root (stripped of extensions).
    """
    if not paths:
        return "unknown"

    if len(paths) == 1:
        base = os.path.basename(paths[0])
        name = os.path.splitext(base)[0]
        return name.capitalize()

    # find common directory prefix
    dirs = [os.path.dirname(p) for p in paths]
    common = os.path.commonpath(dirs) if dirs and all(dirs) else ""

    # extract base names without extension
    basenames = set()
    for p in paths:
        base = os.path.basename(p)
        name = os.path.splitext(base)[0]
        basenames.add(name)

    # if there's a clear shared prefix among basenames, use it
    if len(basenames) > 1:
        # try to find common prefix
        sorted_names = sorted(basenames)
        prefix = os.path.commonprefix(sorted_names)
        if len(prefix) >= 3:
            name = prefix.rstrip("_- ")
            return name.capitalize()

    # use directory name if available
    if common and common != ".":
        return os.path.basename(common).capitalize()

    # fallback: use the most common basename
    name = sorted(basenames)[0]
    return name.capitalize()