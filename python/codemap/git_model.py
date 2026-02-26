"""Git history data model and loading."""

from __future__ import annotations
from dataclasses import dataclass, field


@dataclass
class FileGitStats:
    path: str
    commits: int
    lines_added: int
    lines_deleted: int
    churn: int
    bug_fix_commits: int
    last_author: str | None
    last_commit_ts: int


@dataclass
class AuthorEntry:
    name: str
    commits: int


@dataclass
class FileAuthors:
    path: str
    authors: list[AuthorEntry] = field(default_factory=list)


@dataclass
class CoChangePair:
    file_a: str
    file_b: str
    co_changes: int
    total_commits_a: int
    total_commits_b: int

    @property
    def frequency(self) -> float:
        """Co-change frequency as a ratio of the less-changed file."""
        denom = min(self.total_commits_a, self.total_commits_b)
        if denom == 0:
            return 0.0
        return self.co_changes / denom


class GitData:
    """Container for all git analysis data."""

    def __init__(self):
        self.file_stats: dict[str, FileGitStats] = {}
        self.file_authors: dict[str, FileAuthors] = {}
        self.co_changes: list[CoChangePair] = []

    def hotspots(self, limit: int = 20) -> list[FileGitStats]:
        """Files ranked by churn (lines added + deleted)."""
        return sorted(
            self.file_stats.values(),
            key=lambda s: s.churn,
            reverse=True,
        )[:limit]

    def bug_hotspots(self, limit: int = 20) -> list[FileGitStats]:
        """Files ranked by bug-fix commit count."""
        return sorted(
            self.file_stats.values(),
            key=lambda s: s.bug_fix_commits,
            reverse=True,
        )[:limit]

    def coupling_pairs(self, min_frequency: float = 0.5,
                       min_co_changes: int = 2) -> list[CoChangePair]:
        """File pairs with high co-change frequency."""
        return sorted(
            [p for p in self.co_changes
             if p.frequency >= min_frequency and p.co_changes >= min_co_changes],
            key=lambda p: p.frequency,
            reverse=True,
        )

    def bus_factor(self, path: str) -> int:
        """Number of distinct contributors to a file."""
        fa = self.file_authors.get(path)
        if not fa:
            return 0
        return len(fa.authors)

    def primary_contributor(self, path: str) -> str | None:
        """Author with most commits to a file."""
        fa = self.file_authors.get(path)
        if not fa or not fa.authors:
            return None
        return max(fa.authors, key=lambda a: a.commits).name

    def contributor_share(self, path: str) -> list[tuple[str, float]]:
        """List of (author, share) sorted by share descending."""
        fa = self.file_authors.get(path)
        if not fa or not fa.authors:
            return []
        total = sum(a.commits for a in fa.authors)
        if total == 0:
            return []
        return sorted(
            [(a.name, a.commits / total) for a in fa.authors],
            key=lambda x: x[1],
            reverse=True,
        )


def load_git_data(data: dict) -> GitData:
    """Load git analysis JSON into GitData."""
    gd = GitData()

    for fs in data.get("file_stats", []):
        stats = FileGitStats(
            path=fs["path"],
            commits=fs["commits"],
            lines_added=fs["lines_added"],
            lines_deleted=fs["lines_deleted"],
            churn=fs["churn"],
            bug_fix_commits=fs["bug_fix_commits"],
            last_author=fs.get("last_author"),
            last_commit_ts=fs.get("last_commit_ts", 0),
        )
        gd.file_stats[stats.path] = stats

    for fa in data.get("file_authors", []):
        authors = [
            AuthorEntry(name=a["name"], commits=a["commits"])
            for a in fa.get("authors", [])
        ]
        gd.file_authors[fa["path"]] = FileAuthors(
            path=fa["path"], authors=authors,
        )

    for cc in data.get("co_changes", []):
        gd.co_changes.append(CoChangePair(
            file_a=cc["file_a"],
            file_b=cc["file_b"],
            co_changes=cc["co_changes"],
            total_commits_a=cc["total_commits_a"],
            total_commits_b=cc["total_commits_b"],
        ))

    return gd
