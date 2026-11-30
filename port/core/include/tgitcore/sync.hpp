// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Remotes and network operations (fetch, pull, push).
//
// Network operations ALWAYS go through the `git` CLI, never libgit2.
// This mirrors upstream TortoiseGit (TortoiseProc runs git.exe) and keeps
// ssh agents, credential helpers, askpass, hooks and user config working
// unchanged. Output and exit code are captured and returned.

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct RemoteEntry
{
	std::string name;
	std::string url;
	std::string push_url; ///< empty when falling back to url
};

/// Lists configured remotes (libgit2).
Result<std::vector<RemoteEntry>> list_remotes(const Repository& repository);

/// Runs `git fetch <remote> [refspecs...]` (remote empty = "origin",
/// refspecs empty = default refspec).
Result<ProcessResult> fetch(const Repository& repository, const std::string& remote = "origin", const std::vector<std::string>& refspecs = {});

/// Runs `git pull <remote> [refspecs...]`.
Result<ProcessResult> pull(const Repository& repository, const std::string& remote = "origin", const std::vector<std::string>& refspecs = {});

/// Runs `git push <remote> [refspecs...]`.
Result<ProcessResult> push(const Repository& repository, const std::string& remote = "origin", const std::vector<std::string>& refspecs = {});

} // namespace tgitcore
