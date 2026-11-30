// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Rename / move support (`git mv` and the untracked-file case).
//
// Mirrors upstream's rename dialog (TortoiseProc command "rename"):
// tracked paths are moved with `git mv` (CLI-backed so git's own checks
// and the index bookkeeping stay in charge, exactly like upstream
// shells out to git.exe); untracked paths cannot be moved by git at
// all and are renamed on the filesystem directly, the way upstream
// handles untracked files in the rename dialog. Renames then surface
// in the status output through the existing status/porcelain machinery.

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <string>

namespace tgitcore
{

/// Moves a path inside the repository: `git mv` for tracked paths
/// (force=true → `git mv -f`), a plain filesystem rename for untracked
/// paths (delegating to move_untracked()). from/to are repository-
/// relative paths; directories move recursively (git mv semantics).
Result<ProcessResult> move_path(const Repository& repository, const std::string& from, const std::string& to, bool force = false);

/// Renames an untracked file or directory on the filesystem. Creates the
/// parent directory of the destination when needed. Neither path may
/// escape the worktree; fails with a NotFound error when `from` does not
/// exist. Used by move_path() for untracked sources.
Result<void> move_untracked(const Repository& repository, const std::string& from, const std::string& to);

/// True when the repository index tracks `path` (exact path entry or,
/// for directories, any entry below it). Exposed for tests.
bool path_is_tracked(const Repository& repository, const std::string& path);

} // namespace tgitcore
