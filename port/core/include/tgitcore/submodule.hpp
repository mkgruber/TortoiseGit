// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Submodule basics (list/status/summary/update/init) — the plumbing
// behind upstream's submodule dialogs.
//
// CLI-backed (`git submodule …`): libgit2's submodule support only
// covers in-repository state, while the real operations (clone,
// checkout, deinit) always end up running git commands anyway —
// mirroring upstream, which shells out for submodule work, too.

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

struct SubmoduleEntry
{
	std::string hash; ///< recorded commit (40 hex chars)
	std::string path; ///< path in the superproject
	char status = ' '; ///< ' ' = initialized at hash, '-' = not initialized, '+' = checked out elsewhere, 'U' = merge conflicts
	std::string describe; ///< annotation in parentheses from `git submodule status`, empty when clean
};

/// `git submodule status [--recursive]`, parsed into entries (empty
/// when the repository has no submodules — not an error).
Result<std::vector<SubmoduleEntry>> submodule_list(const Repository& repository, bool recursive = false);

/// `git submodule summary` — raw text output (change summary per
/// submodule). Returned as the process result for verbatim display.
Result<ProcessResult> submodule_summary(const Repository& repository);

/// `git submodule update [--init] [--recursive] [-- path]`.
Result<ProcessResult> submodule_update(const Repository& repository, bool init = true, bool recursive = false, const std::string& path = "");

/// `git submodule init [path]`.
Result<ProcessResult> submodule_init(const Repository& repository, const std::string& path = "");

/// Parses one line of `git submodule status` output into the entry;
/// returns false for lines that do not match. Pure helper for tests.
bool parse_submodule_status_line(const std::string& line, SubmoduleEntry& entry);

} // namespace tgitcore
