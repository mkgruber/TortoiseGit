// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Stash handling via the `git` CLI. Upstream TortoiseGit shells out to
// git.exe for stash as well (the index state and reflog handling are
// subtle, so the CLI is the safe choice here).

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tgitcore
{

struct StashEntry
{
	std::string ref; ///< "stash@{0}"
	std::string hash; ///< full commit hash
	std::string subject; ///< stash message subject
	std::int64_t date = 0; ///< unix timestamp
};

/// Lists stashes, newest first (`git stash list` with a machine-readable
/// custom format).
Result<std::vector<StashEntry>> stash_list(const Repository& repository);

/// `git stash push [-k] [-m message] [-- paths...]`.
/// keep_index=true keeps staged changes in the index and worktree.
Result<ProcessResult> stash_push(const Repository& repository, const std::string& message = "", bool keep_index = false, const std::vector<std::string>& paths = {});

/// `git stash pop [stash_ref]` (stash_ref empty = newest).
Result<ProcessResult> stash_pop(const Repository& repository, const std::string& stash_ref = "");

/// `git stash apply [stash_ref]` (stash_ref empty = newest).
Result<ProcessResult> stash_apply(const Repository& repository, const std::string& stash_ref = "");

/// `git stash drop [stash_ref]` (stash_ref empty = newest).
Result<ProcessResult> stash_drop(const Repository& repository, const std::string& stash_ref = "");

} // namespace tgitcore
