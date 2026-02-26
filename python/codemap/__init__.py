"""CodeMap — Codebase architecture analyzer and visualizer."""

__version__ = "0.1.0"


def run_scanner(directory: str = "."):
    """Run the C scanner on a directory and return a CodeGraph."""
    from .cli import _run_scanner
    return _run_scanner(directory)


def try_git_analysis(directory: str = "."):
    """Attempt git analysis; return GitData or None if not a git repo."""
    from .cli import _try_git_analysis
    return _try_git_analysis(directory)
