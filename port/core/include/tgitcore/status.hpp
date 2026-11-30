// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Working tree and index status.
//
// Primary implementation is libgit2's status machinery (untracked files
// included). A porcelain-v2 (`git status --porcelain=v2 -z`) parser is
// provided as the CLI-backed fallback, mirroring upstream's use of
// `git.exe status` output parsing (src/Git/GitStatus.cpp).

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct FileStatusEntry
{
	std::string path; ///< repository-relative path
	char x = ' '; ///< porcelain status code, index vs HEAD (" " when none)
	char y = ' '; ///< porcelain status code, worktree vs index (" " when none)
	std::string orig_path; ///< rename/copy source path, empty otherwise

	/// Change is staged (index differs from HEAD).
	bool staged() const { return x != ' ' && x != '?' && x != '!'; }
	/// Entry has merge conflicts.
	bool unmerged() const { return x == 'U' || y == 'U' || (x == 'A' && y == 'A') || (x == 'D' && y == 'D'); }
	/// Entry is untracked.
	bool untracked() const { return x == '?' && y == '?'; }
	/// Entry is ignored.
	bool ignored() const { return x == '!' && y == '!'; }
};

struct StatusOptions
{
	bool include_untracked = true;
	bool recurse_untracked_dirs = true;
	bool include_ignored = false;
};

/// Working tree + index status via libgit2.
Result<std::vector<FileStatusEntry>> status(const Repository& repository, const StatusOptions& options = {});

/// Working tree + index status by parsing `git status --porcelain=v2 -z`.
/// CLI-backed fallback with identical semantics to status().
Result<std::vector<FileStatusEntry>> status_via_cli(const Repository& repository);

/// Parses raw `git status --porcelain=v2 -z` output (NUL-separated records).
/// Pure function, exposed for tests. Unknown/garbage records are skipped.
std::vector<FileStatusEntry> parse_porcelain_v2_z(const std::string& data);

} // namespace tgitcore
