// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Reflog access ("git reflog" / "git reflog show <ref>").
//
// Mirrors upstream's reflog use (TortoiseProc reflog dialog, reset to
// reflog entries). libgit2 implements this natively (git_reflog_*), so
// no process spawn is needed — a fast local read.
//
// Entry messages follow git's convention "action: summary" (for example
// "commit: base" or "checkout: moving from master to feature"); both
// parts are exposed as separate fields, with action empty when the
// raw message has no "action:" prefix (some entries, e.g. stash
// commits, do not).

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tgitcore
{

struct ReflogEntry
{
	std::string ref; ///< ref this log belongs to ("HEAD", "refs/heads/master")
	std::string old_hash; ///< previous object id, empty for the entry that created the ref
	std::string new_hash; ///< object id after the operation
	std::string action; ///< "commit", "checkout", "reset", … (empty when no prefix)
	std::string summary; ///< human-readable rest of the message
	std::string committer;
	std::string committer_email;
	std::int64_t date = 0; ///< unix timestamp
};

/// Reflog of a ref, newest first. `ref` accepts "HEAD", full ref names
/// ("refs/heads/master") and branch shorthands ("master"). max_entries
/// limits the result (< 0 = all entries).
Result<std::vector<ReflogEntry>> reflog(const Repository& repository, const std::string& ref = "HEAD", int max_entries = -1);

} // namespace tgitcore
