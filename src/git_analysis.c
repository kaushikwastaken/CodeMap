#include "git_analysis.h"
#include <git2.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

/* ---------- helpers ---------- */

static char *sdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *d = malloc(len + 1);
    if (d) memcpy(d, s, len + 1);
    return d;
}

static bool is_bug_fix(const char *msg) {
    if (!msg) return false;
    const char *keywords[] = {"fix", "bug", "patch", "hotfix", "repair", NULL};
    for (const char **kw = keywords; *kw; kw++) {
        if (strcasestr(msg, *kw) != NULL)
            return true;
    }
    return false;
}

/* ---------- init/free ---------- */

void git_analysis_init(GitAnalysis *ga) {
    memset(ga, 0, sizeof(*ga));
}

void git_analysis_free(GitAnalysis *ga) {
    for (size_t i = 0; i < ga->file_stats_count; i++) {
        free(ga->file_stats[i].path);
        free(ga->file_stats[i].last_author);
    }
    free(ga->file_stats);

    for (size_t i = 0; i < ga->file_authors_count; i++) {
        free(ga->file_authors[i].path);
        for (size_t j = 0; j < ga->file_authors[i].author_count; j++)
            free(ga->file_authors[i].authors[j].author);
        free(ga->file_authors[i].authors);
    }
    free(ga->file_authors);

    for (size_t i = 0; i < ga->co_change_count; i++) {
        free(ga->co_changes[i].file_a);
        free(ga->co_changes[i].file_b);
    }
    free(ga->co_changes);
    memset(ga, 0, sizeof(*ga));
}

/* ---------- file stats lookup/create ---------- */

static FileGitStats *find_or_create_stats(GitAnalysis *ga, const char *path) {
    for (size_t i = 0; i < ga->file_stats_count; i++) {
        if (strcmp(ga->file_stats[i].path, path) == 0)
            return &ga->file_stats[i];
    }
    if (ga->file_stats_count >= ga->file_stats_cap) {
        size_t nc = ga->file_stats_cap ? ga->file_stats_cap * 2 : 64;
        FileGitStats *buf = realloc(ga->file_stats, nc * sizeof(FileGitStats));
        if (!buf) return NULL;
        ga->file_stats = buf;
        ga->file_stats_cap = nc;
    }
    FileGitStats *fs = &ga->file_stats[ga->file_stats_count++];
    memset(fs, 0, sizeof(*fs));
    fs->path = sdup(path);
    return fs;
}

/* ---------- author tracking ---------- */

static FileAuthors *find_or_create_authors(GitAnalysis *ga, const char *path) {
    for (size_t i = 0; i < ga->file_authors_count; i++) {
        if (strcmp(ga->file_authors[i].path, path) == 0)
            return &ga->file_authors[i];
    }
    if (ga->file_authors_count >= ga->file_authors_cap) {
        size_t nc = ga->file_authors_cap ? ga->file_authors_cap * 2 : 64;
        FileAuthors *buf = realloc(ga->file_authors, nc * sizeof(FileAuthors));
        if (!buf) return NULL;
        ga->file_authors = buf;
        ga->file_authors_cap = nc;
    }
    FileAuthors *fa = &ga->file_authors[ga->file_authors_count++];
    memset(fa, 0, sizeof(*fa));
    fa->path = sdup(path);
    return fa;
}

static void add_author(FileAuthors *fa, const char *author) {
    for (size_t i = 0; i < fa->author_count; i++) {
        if (strcmp(fa->authors[i].author, author) == 0) {
            fa->authors[i].commits++;
            return;
        }
    }
    if (fa->author_count >= fa->author_cap) {
        size_t nc = fa->author_cap ? fa->author_cap * 2 : 8;
        AuthorEntry *buf = realloc(fa->authors, nc * sizeof(AuthorEntry));
        if (!buf) return;
        fa->authors = buf;
        fa->author_cap = nc;
    }
    AuthorEntry *ae = &fa->authors[fa->author_count++];
    ae->author = sdup(author);
    ae->commits = 1;
}

/* ---------- co-change tracking ---------- */

static void record_co_changes(GitAnalysis *ga,
                               char **files, size_t file_count) {
    for (size_t i = 0; i < file_count; i++) {
        for (size_t j = i + 1; j < file_count; j++) {
            /* ensure canonical order */
            const char *a = files[i];
            const char *b = files[j];
            if (strcmp(a, b) > 0) { const char *t = a; a = b; b = t; }

            /* find or create pair */
            int found = 0;
            for (size_t k = 0; k < ga->co_change_count; k++) {
                if (strcmp(ga->co_changes[k].file_a, a) == 0 &&
                    strcmp(ga->co_changes[k].file_b, b) == 0) {
                    ga->co_changes[k].co_change_count++;
                    found = 1;
                    break;
                }
            }
            if (!found) {
                if (ga->co_change_count >= ga->co_change_cap) {
                    size_t nc = ga->co_change_cap ? ga->co_change_cap * 2 : 64;
                    CoChangePair *buf = realloc(ga->co_changes,
                                                nc * sizeof(CoChangePair));
                    if (!buf) return;
                    ga->co_changes = buf;
                    ga->co_change_cap = nc;
                }
                CoChangePair *cp = &ga->co_changes[ga->co_change_count++];
                cp->file_a = sdup(a);
                cp->file_b = sdup(b);
                cp->co_change_count = 1;
                cp->total_commits_a = 0;
                cp->total_commits_b = 0;
            }
        }
    }
}

/* ---------- main analysis ---------- */

int git_analyze(const char *repo_path, GitAnalysis *out,
                int max_commits, const char *file_prefix) {
    git_libgit2_init();
    git_analysis_init(out);

    git_repository *repo = NULL;
    int err = git_repository_open_ext(&repo, repo_path, 0, NULL);
    if (err != 0) {
        git_libgit2_shutdown();
        return -1;
    }

    git_revwalk *walker = NULL;
    git_revwalk_new(&walker, repo);
    git_revwalk_sorting(walker, GIT_SORT_TIME);
    git_revwalk_push_head(walker);

    git_oid oid;
    int commit_num = 0;

    while (git_revwalk_next(&oid, walker) == 0) {
        if (max_commits > 0 && commit_num >= max_commits) break;
        commit_num++;

        git_commit *commit = NULL;
        if (git_commit_lookup(&commit, repo, &oid) != 0) continue;

        const git_signature *author = git_commit_author(commit);
        const char *msg = git_commit_message(commit);
        int64_t ts = git_commit_time(commit);
        bool bugfix = is_bug_fix(msg);

        /* get commit tree */
        git_tree *tree = NULL;
        git_commit_tree(&tree, commit);

        /* get parent tree (NULL for root commit) */
        git_tree *parent_tree = NULL;
        if (git_commit_parentcount(commit) > 0) {
            git_commit *parent = NULL;
            git_commit_parent(&parent, commit, 0);
            if (parent) {
                git_commit_tree(&parent_tree, parent);
                git_commit_free(parent);
            }
        }

        /* diff parent -> commit */
        git_diff *diff = NULL;
        git_diff_tree_to_tree(&diff, repo, parent_tree, tree, NULL);

        size_t ndeltas = git_diff_num_deltas(diff);

        /* collect files changed in this commit */
        char **changed_files = NULL;
        size_t changed_count = 0;

        for (size_t d = 0; d < ndeltas; d++) {
            const git_diff_delta *delta = git_diff_get_delta(diff, d);
            const char *path = delta->new_file.path;
            if (!path) path = delta->old_file.path;
            if (!path) continue;

            /* apply prefix filter */
            if (file_prefix && strncmp(path, file_prefix, strlen(file_prefix)) != 0)
                continue;

            /* get line stats */
            git_patch *patch = NULL;
            int added = 0, deleted = 0;
            if (git_patch_from_diff(&patch, diff, d) == 0 && patch) {
                size_t adds, dels;
                git_patch_line_stats(NULL, &adds, &dels, patch);
                added = (int)adds;
                deleted = (int)dels;
                git_patch_free(patch);
            }

            FileGitStats *fs = find_or_create_stats(out, path);
            if (fs) {
                fs->commit_count++;
                fs->lines_added += added;
                fs->lines_deleted += deleted;
                if (bugfix) fs->bug_fix_commits++;
                if (ts > fs->last_commit_ts || fs->last_commit_ts == 0) {
                    fs->last_commit_ts = ts;
                    free(fs->last_author);
                    fs->last_author = sdup(author->name);
                }
            }

            /* author tracking */
            FileAuthors *fa = find_or_create_authors(out, path);
            if (fa) add_author(fa, author->name);

            /* collect for co-change */
            char **tmp = realloc(changed_files,
                                 (changed_count + 1) * sizeof(char *));
            if (tmp) {
                changed_files = tmp;
                changed_files[changed_count++] = sdup(path);
            }
        }

        /* record co-changes */
        if (changed_count > 1)
            record_co_changes(out, changed_files, changed_count);

        for (size_t i = 0; i < changed_count; i++) free(changed_files[i]);
        free(changed_files);

        git_diff_free(diff);
        if (parent_tree) git_tree_free(parent_tree);
        git_tree_free(tree);
        git_commit_free(commit);
    }

    /* fill co-change total_commits_a/b from file_stats */
    for (size_t i = 0; i < out->co_change_count; i++) {
        CoChangePair *cp = &out->co_changes[i];
        for (size_t j = 0; j < out->file_stats_count; j++) {
            if (strcmp(out->file_stats[j].path, cp->file_a) == 0)
                cp->total_commits_a = out->file_stats[j].commit_count;
            if (strcmp(out->file_stats[j].path, cp->file_b) == 0)
                cp->total_commits_b = out->file_stats[j].commit_count;
        }
    }

    git_revwalk_free(walker);
    git_repository_free(repo);
    git_libgit2_shutdown();
    return 0;
}

/* ---------- JSON emit ---------- */

static void emit_json_str(FILE *out, const char *s) {
    fputc('"', out);
    if (s) {
        for (; *s; s++) {
            switch (*s) {
            case '"':  fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out);  break;
            default:   fputc(*s, out);     break;
            }
        }
    }
    fputc('"', out);
}

int git_analysis_emit_json(FILE *out, const GitAnalysis *ga) {
    fprintf(out, "{\n");

    /* file_stats */
    fprintf(out, "  \"file_stats\": [\n");
    for (size_t i = 0; i < ga->file_stats_count; i++) {
        const FileGitStats *fs = &ga->file_stats[i];
        fprintf(out, "    {\"path\": ");
        emit_json_str(out, fs->path);
        fprintf(out, ", \"commits\": %d", fs->commit_count);
        fprintf(out, ", \"lines_added\": %d", fs->lines_added);
        fprintf(out, ", \"lines_deleted\": %d", fs->lines_deleted);
        fprintf(out, ", \"churn\": %d", fs->lines_added + fs->lines_deleted);
        fprintf(out, ", \"bug_fix_commits\": %d", fs->bug_fix_commits);
        fprintf(out, ", \"last_author\": ");
        emit_json_str(out, fs->last_author);
        fprintf(out, ", \"last_commit_ts\": %lld", (long long)fs->last_commit_ts);
        fprintf(out, "}%s\n", i + 1 < ga->file_stats_count ? "," : "");
    }
    fprintf(out, "  ],\n");

    /* authors per file */
    fprintf(out, "  \"file_authors\": [\n");
    for (size_t i = 0; i < ga->file_authors_count; i++) {
        const FileAuthors *fa = &ga->file_authors[i];
        fprintf(out, "    {\"path\": ");
        emit_json_str(out, fa->path);
        fprintf(out, ", \"authors\": [");
        for (size_t j = 0; j < fa->author_count; j++) {
            if (j > 0) fprintf(out, ", ");
            fprintf(out, "{\"name\": ");
            emit_json_str(out, fa->authors[j].author);
            fprintf(out, ", \"commits\": %d}", fa->authors[j].commits);
        }
        fprintf(out, "]}%s\n", i + 1 < ga->file_authors_count ? "," : "");
    }
    fprintf(out, "  ],\n");

    /* co-changes */
    fprintf(out, "  \"co_changes\": [\n");
    for (size_t i = 0; i < ga->co_change_count; i++) {
        const CoChangePair *cp = &ga->co_changes[i];
        fprintf(out, "    {\"file_a\": ");
        emit_json_str(out, cp->file_a);
        fprintf(out, ", \"file_b\": ");
        emit_json_str(out, cp->file_b);
        fprintf(out, ", \"co_changes\": %d", cp->co_change_count);
        fprintf(out, ", \"total_commits_a\": %d", cp->total_commits_a);
        fprintf(out, ", \"total_commits_b\": %d", cp->total_commits_b);
        fprintf(out, "}%s\n", i + 1 < ga->co_change_count ? "," : "");
    }
    fprintf(out, "  ]\n");

    fprintf(out, "}\n");
    return 0;
}
