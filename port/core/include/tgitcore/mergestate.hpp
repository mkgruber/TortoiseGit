// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// In-progress operation detection (merge/rebase/cherry-pick/revert/
// bisect) and conflict enumeration.
//
// State detection reads the same admin-dir markers git itself uses
// (MERGE_HEAD, rebase-merge/, rebase-apply/, CHERRY_PICK_HEAD,
// REVERT_HEAD, BISECT_LOG), mirroring how upstream's log/sync code
// decides which operation is in progress. Conflict enumeration is a
// fast local read through libgit2's index conflict iterator (stage 1
// base / 2 ours / 3 theirs, like `git ls-files -u`).

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tgitcore
{

/// The primary operation in progress, in git status' precedence order.
enum class RepoOperation
{
	None,
	Merge,
	Rebase, ///< rebase-merge (merge backend, incl. interactive)
	RebaseApply, ///< rebase-apply (apply backend, e.g. `git rebase --apply`, am)
	CherryPick,
	Revert,
	Bisect,
};

struct RepoState
{
	RepoOperation operation = RepoOperation::None;
	bool in_merge = false; ///< MERGE_HEAD exists (conflicted merge)
	bool in_rebase = false; ///< rebase-merge or rebase-apply dir exists
	bool rebase_interactive = false; ///< rebase-merge/interactive exists
	bool in_cherry_pick = false; ///< CHERRY_PICK_HEAD exists
	bool in_revert = false; ///< REVERT_HEAD exists
	bool in_bisect = false; ///< BISECT_LOG exists
	std::string head_name; ///< branch being rebased (rebase-merge/head-name), else current branch, empty on detached HEAD
	std::string orig_head; ///< commit the rebase started from (rebase-merge/orig-head), else HEAD hash

	bool in_progress() const { return operation != RepoOperation::None; }
};

struct ConflictEntry
{
	std::string path; ///< repository-relative path of the conflicted file
	std::string base_hash; ///< stage 1 (common ancestor) blob id, empty when there is no base
	std::string ours_hash; ///< stage 2 (ours/HEAD) blob id, empty when our side deleted the file
	std::string theirs_hash; ///< stage 3 (theirs) blob id, empty when their side deleted the file
};

/// Detects which operation is in progress (see RepoState).
Result<RepoState> repo_state(const Repository& repository);

/// All conflicted index paths with their stage blobs, sorted by path
/// (`git ls-files -u` equivalent). Empty when no operation conflicts.
Result<std::vector<ConflictEntry>> conflicts(const Repository& repository);

/// The conflict record for a single path, nullopt when the path is
/// not conflicted.
Result<std::optional<ConflictEntry>> conflict_for(const Repository& repository, const std::string& path);

} // namespace tgitcore
