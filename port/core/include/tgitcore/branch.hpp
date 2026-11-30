// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Branch and ref queries. Listing/current/creation use libgit2; switching
// and deleting go through the git CLI so hooks, dirty-worktree protection
// and git's own safety checks stay in charge (same reasoning as upstream,
// which runs git.exe for these operations).

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

enum class BranchType
{
	Local,
	Remote,
};

struct BranchEntry
{
	std::string name; ///< shorthand name ("master", "origin/master")
	BranchType type = BranchType::Local;
	bool is_head = false; ///< is the currently checked-out branch
	std::string upstream; ///< tracking branch shorthand ("origin/master"), empty if none
};

/// Lists local branches, remote branches, or both (all=true).
Result<std::vector<BranchEntry>> list_branches(const Repository& repository, bool all = true);

/// Name of the current branch; empty when HEAD is detached.
Result<std::string> current_branch(const Repository& repository);

/// Creates a branch at start_ref (default: HEAD). Refuses to overwrite an
/// existing branch (like `git branch` without --force).
Result<std::string> create_branch(const Repository& repository, const std::string& name, const std::string& start_ref = "");

/// Switches to a branch via `git switch` (falls back to `git checkout` for
/// older git versions). CLI-backed to keep git's safety checks intact.
Result<ProcessResult> switch_branch(const Repository& repository, const std::string& name);

/// Deletes a branch via `git branch -d` (force=true → `-D`).
Result<ProcessResult> delete_branch(const Repository& repository, const std::string& name, bool force = false);

} // namespace tgitcore
