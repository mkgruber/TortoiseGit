// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Ignore handling (upstream's "Add to ignore list" feature).
//
// Pattern add/list/remove edit the ignore files directly (the
// worktree's .gitignore or the repository-local .git/info/exclude —
// the caller chooses; upstream offers the same two locations). The
// effective-ignore query shells out to `git check-ignore -v`, which
// also reports which file and line matched — libgit2 has no public
// API for that, and using git guarantees identical matching rules
// (include/exclude cascades, negations, global excludes).

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

enum class IgnoreLocation
{
	WorktreeGitignore, ///< <worktree>/.gitignore (shared with the team)
	RepoExclude, ///< <gitdir>/info/exclude (repository-local only)
};

/// Appends a pattern line to the chosen ignore file, creating the file
/// (and the info/ directory for RepoExclude) when needed.
Result<void> add_ignore_pattern(const Repository& repository, const std::string& pattern, IgnoreLocation location = IgnoreLocation::WorktreeGitignore);

/// The pattern lines of the chosen ignore file, in file order, with
/// blank lines skipped (comments are returned as-is).
Result<std::vector<std::string>> list_ignore_patterns(const Repository& repository, IgnoreLocation location = IgnoreLocation::WorktreeGitignore);

/// Removes all lines exactly matching the pattern from the chosen
/// ignore file. Returns false when the pattern was not present; true
/// when at least one line was removed. The file is left untouched
/// otherwise.
Result<bool> remove_ignore_pattern(const Repository& repository, const std::string& pattern, IgnoreLocation location = IgnoreLocation::WorktreeGitignore);

struct IgnoredPath
{
	std::string path; ///< the checked path, repository-relative
	std::string source; ///< ignore file that matched (":-" for command line etc.)
	int line = 0; ///< line number in source, 0 when not from a file
	std::string pattern; ///< the matching pattern
};

/// Checks which of `paths` are ignored, via `git check-ignore -v`.
/// Returns one entry per ignored path, including the matching file,
/// line and pattern; paths that are not ignored are simply absent.
/// Never fails for merely-ignored paths; errors come from a failing
/// git process.
Result<std::vector<IgnoredPath>> check_ignore(const Repository& repository, const std::vector<std::string>& paths);

/// Convenience wrapper: is a single path ignored?
Result<bool> is_ignored(const Repository& repository, const std::string& path);

/// Filesystem path of the chosen ignore location (worktree/.gitignore
/// or gitdir/info/exclude). Exposed for tests.
std::string ignore_file_path(const Repository& repository, IgnoreLocation location);

} // namespace tgitcore
