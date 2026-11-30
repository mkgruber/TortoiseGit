// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Cleanup (`git clean`) — upstream's "clean up" dialog.
//
// CLI-backed: `git clean` owns the ignore/exclude rules and the
// safety checks, exactly what upstream shells out to. The dry-run
// listing (`git clean -n -d`) is parsed into files/directories and,
// with include_ignored, an extra pass with -x separates ignored
// entries from plain untracked ones.

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct CleanOptions
{
	bool dry_run = true; ///< list what would be removed, remove nothing
	bool remove_untracked_dirs = true; ///< recurse into untracked directories (-d)
	bool include_ignored = false; ///< also cover ignored files (-x)
};

struct CleanResult
{
	std::vector<std::string> files; ///< untracked files removed / to remove
	std::vector<std::string> dirs; ///< untracked directories removed / to remove
	std::vector<std::string> ignored_files; ///< ignored entries (only with include_ignored)
	std::vector<std::string> ignored_dirs; ///< ignored directories (only with include_ignored)

	bool empty() const { return files.empty() && dirs.empty() && ignored_files.empty() && ignored_dirs.empty(); }
};

/// Runs the cleanup with the given options and reports what was (or
/// would be) removed, split into files and directories and, with
/// include_ignored, into untracked vs. ignored. Non-dry-run passes
/// `-f` (git refuses to delete anything without it).
Result<CleanResult> cleanup(const Repository& repository, const CleanOptions& options = {});

/// Parses raw `git clean -n`/`git clean -f` output lines ("Would remove
/// x" / "Removing x") into the CleanResult buckets. Pure function,
/// exposed for tests.
void parse_clean_output(const std::string& output, std::vector<std::string>& files, std::vector<std::string>& dirs);

} // namespace tgitcore
