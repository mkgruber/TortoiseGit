// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Diff content and statistics.
//
// Text diffs are produced by the `git` CLI (`git diff --no-color`), like
// upstream TortoiseGit runs `git.exe diff`. The numstat parser consumes
// `git diff --numstat -z` output for machine-readable statistics.

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct NumStatEntry
{
	std::string path;
	std::string orig_path; ///< non-empty for renames/copies
	long long added = 0; ///< lines added, -1 for binary
	long long deleted = 0; ///< lines deleted, -1 for binary
	bool binary = false;
};

/// Unified diff as text: `git diff --no-color [--cached] -- [paths...]`.
Result<std::string> diff_text(const Repository& repository, bool cached, const std::vector<std::string>& paths = {});

/// Per-file diff statistics: `git diff --numstat -z [--cached] -- [paths...]`.
Result<std::vector<NumStatEntry>> diff_numstat(const Repository& repository, bool cached, const std::vector<std::string>& paths = {});

/// Parses `git diff --numstat -z` output (NUL-separated). Pure function,
/// exposed for tests. Rename/copy records appear with an empty path in the
/// record itself, followed by two NUL-separated tokens: the original
/// path first, then the new path (verified against git 2.47 output).
std::vector<NumStatEntry> parse_numstat_z(const std::string& data);

} // namespace tgitcore
