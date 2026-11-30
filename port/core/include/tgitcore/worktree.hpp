// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Linked worktree enumeration (`git worktree list --porcelain`) — the
// data behind upstream's worktree awareness (manage worktrees, per-
// worktree state). Listing only in this wave; add/prune can follow.
//
// CLI-backed: git owns the worktree registry and reports paths the
// same way on every platform; parsing the porcelain output keeps this
// robust against registry layout changes.

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct WorktreeEntry
{
	std::string path; ///< absolute working tree path (gitdir path for bare entries)
	std::string head; ///< HEAD commit hash
	std::string branch; ///< full branch ref ("refs/heads/master"), empty when detached or bare
	bool detached = false;
	bool bare = false;
	bool locked = false;
	bool prunable = false;
};

/// Lists the main worktree and all linked worktrees (`git worktree
/// list --porcelain`), main first. For a bare repository the single
/// entry is the bare one.
Result<std::vector<WorktreeEntry>> list_worktrees(const Repository& repository);

} // namespace tgitcore
