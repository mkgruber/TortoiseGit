// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Clone support (upstream's clone dialog).
//
// Local clones (paths, file:// URLs) go through libgit2 git_clone() —
// a fast local operation that reports progress through a callback.
// Everything else is cloned via the `git` CLI so ssh agents, credential
// helpers, askpass and transports keep working exactly like upstream
// (TortoiseProc runs git.exe for clone). clone() dispatches on the URL
// shape; --recursive submodule initialization is done via the git CLI
// in both cases (libgit2 cannot update submodules).

#pragma once

#include "error.hpp"
#include "process.hpp"

#include <functional>
#include <string>

namespace tgitcore
{

struct CloneOptions
{
	std::string branch; ///< branch to check out (empty = remote HEAD)
	int depth = 0; ///< shallow depth (0 = full clone)
	bool recursive = false; ///< init + update submodules after cloning
	/// Progress lines during the transfer (local libgit2 clones only;
	/// the CLI captures its output and returns it with the result).
	std::function<void(const std::string&)> progress;
};

/// True when url denotes a local source: a path (absolute, relative)
/// or a file:// URL. Exposed for tests and the CLI.
bool is_local_clone_url(const std::string& url);

/// Clones url into path: libgit2 for local sources, git CLI otherwise
/// (ssh/https transports keep their helper machinery). Returns `path`
/// (the clone's worktree).
Result<std::string> clone(const std::string& url, const std::string& path, const CloneOptions& options = {});

/// libgit2-backed clone for local sources (path or file:// URL);
/// reports transfer and ref-update progress through options.progress
/// when set. Submodule recursion is done with the git CLI afterwards
/// when requested. Returns `path`.
Result<std::string> clone_local(const std::string& url, const std::string& path, const CloneOptions& options = {});

/// `git clone [--branch b] [--depth n] [--recurse-submodules] url path`.
/// Returns the raw process result (stdout/stderr carry git's own
/// progress output).
Result<ProcessResult> clone_via_cli(const std::string& url, const std::string& path, const CloneOptions& options = {});

} // namespace tgitcore
