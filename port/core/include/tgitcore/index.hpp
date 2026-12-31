// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Index and worktree add/removal/reset operations. These use the git CLI so
// git's own pathspec handling, safety checks and worktree semantics remain
// authoritative. The libgit2 hot-path staging API remains in commit.hpp.

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct RemoveOptions
{
	bool index_only = false;
	bool force = false;
	bool recursive = false;
};

enum class ResetMode
{
	Soft,
	Mixed,
	Hard
};

Result<ProcessResult> add_paths(const Repository& repository, const std::vector<std::string>& paths = {});

Result<ProcessResult> remove_paths(const Repository& repository, const std::vector<std::string>& paths,
		const RemoveOptions& options = {});

Result<ProcessResult> reset_repository(const Repository& repository, ResetMode mode = ResetMode::Mixed,
		const std::string& target = "HEAD", const std::vector<std::string>& paths = {});

} // namespace tgitcore
