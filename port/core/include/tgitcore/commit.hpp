// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Staging and committing. Index manipulation and commit creation use
// libgit2 (hot path, no process spawn); the author/committer identity is
/// taken from the repository configuration (user.name / user.email).

#pragma once

#include "error.hpp"
#include "repo.hpp"
#include "status.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct CommitOptions
{
	bool amend = false; ///< amend HEAD instead of creating a new commit
	bool allow_empty = false; ///< commit even when nothing changes
};

/// Adds paths to the index (libgit2 git_index_add_bypath); paths that no
/// longer exist are removed from the index (like `git add -A -- <paths>`).
/// Empty paths = stage everything (like `git add -A`).
Result<void> stage(const Repository& repository, const std::vector<std::string>& paths);

/// Files staged for commit (index vs HEAD deltas).
Result<std::vector<FileStatusEntry>> staged_files(const Repository& repository);

/// Commits the index with message. Returns the new commit hash.
/// For amend=true the HEAD commit is rewritten (message replaced when
/// non-empty, author/committer kept unless config changed).
Result<std::string> commit(const Repository& repository, const std::string& message, const CommitOptions& options = {});

} // namespace tgitcore
