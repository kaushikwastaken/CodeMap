#ifndef CODEMAP_GIT_ANALYSIS_H
#define CODEMAP_GIT_ANALYSIS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

/* ---------- per-file git stats ---------- */

typedef struct {
    char    *path;
    int      commit_count;
    int      lines_added;
    int      lines_deleted;
    int      bug_fix_commits;
    char    *last_author;
    int64_t  last_commit_ts;     /* unix timestamp */
} FileGitStats;

/* ---------- author stats per file ---------- */

typedef struct {
    char *author;
    int   commits;
} AuthorEntry;

typedef struct {
    char         *path;
    AuthorEntry  *authors;
    size_t        author_count;
    size_t        author_cap;
} FileAuthors;

/* ---------- co-change pair ---------- */

typedef struct {
    char *file_a;
    char *file_b;
    int   co_change_count;
    int   total_commits_a;
    int   total_commits_b;
} CoChangePair;

/* ---------- git analysis result ---------- */

typedef struct {
    FileGitStats  *file_stats;
    size_t         file_stats_count;
    size_t         file_stats_cap;

    FileAuthors   *file_authors;
    size_t         file_authors_count;
    size_t         file_authors_cap;

    CoChangePair  *co_changes;
    size_t         co_change_count;
    size_t         co_change_cap;
} GitAnalysis;

void git_analysis_init(GitAnalysis *ga);
void git_analysis_free(GitAnalysis *ga);

/*
 * Walk the git history of the repo at repo_path.
 * max_commits: maximum number of commits to walk (0 = all).
 * file_prefix: only track files matching this prefix (NULL = all files).
 */
int git_analyze(const char *repo_path, GitAnalysis *out,
                int max_commits, const char *file_prefix);

/* Emit git analysis as JSON to the given stream. */
int git_analysis_emit_json(FILE *out, const GitAnalysis *ga);

#endif /* CODEMAP_GIT_ANALYSIS_H */
