// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Process runner: executes external programs (the `git` CLI) capturing
// stdout, stderr and the exit code. This mirrors upstream TortoiseGit,
// which shells out to git.exe for all repository operations that are not
// done through libgit2 (network operations, stash, branch checkout, …).

#pragma once

#include "error.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct ProcessResult
{
	int exit_code = -1; ///< exit status of the child process (-1 if it could not be started)
	std::string out; ///< captured stdout
	std::string err; ///< captured stderr
	std::vector<std::string> args; ///< the argv (without the executable) that was run

	bool success() const { return exit_code == 0; }
};

/// Runs `exe args...` in `cwd` (empty = current directory), inheriting the
/// parent environment, and captures stdout/stderr fully (no deadlock even
/// for large interleaved output). Blocks until the child exits.
ProcessResult run_process(const std::string& exe, const std::vector<std::string>& args, const std::string& cwd = {});

/// Runs the `git` CLI in the working directory (or git dir for bare repos)
/// of `gitdir_or_workdir`. Any directory inside or at a repository works,
/// exactly like running git by hand.
ProcessResult run_git(const std::string& dir, const std::vector<std::string>& args);

/// Returns the git executable name used by the CLI-backed helpers.
/// Override with the environment variable TGIT_GIT_BINARY (default: "git").
std::string git_binary_name();

} // namespace tgitcore
