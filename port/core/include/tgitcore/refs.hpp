// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Reference browsing: all refs with their kind and (peeled) targets.
//
// Mirrors the "browse refs" view of the upstream log dialog / ref
// browser. libgit2's reference iterator covers loose and packed refs
// alike, so this is a fast local read (no git CLI needed). Annotated
// tags report the commit they ultimately point at via `peeled`,
// like `git for-each-ref --peel`.

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <string>
#include <vector>

namespace tgitcore
{

enum class RefKind
{
	Branch, ///< refs/heads/…
	Remote, ///< refs/remotes/…
	Tag, ///< refs/tags/…
	Other, ///< everything else (refs/stash, refs/notes/…, HEAD)
};

struct RefEntry
{
	std::string name; ///< full ref name ("refs/heads/master"); "HEAD" for HEAD
	std::string shorthand; ///< git shorthand ("master", "origin/master", "v1.0")
	RefKind kind = RefKind::Other;
	std::string target; ///< object id for direct refs, empty for symbolic refs
	std::string symbolic_target; ///< target ref name for symbolic refs ("refs/heads/master")
	std::string peeled; ///< dereferenced commit id for annotated tags, empty otherwise
	bool is_head = false; ///< true for the HEAD entry
};

/// Lists all refs (branches, remote-tracking branches, tags and others),
/// plus HEAD when include_head is true (first in the list). Refs are
/// sorted by name within each kind: branches, remotes, tags, others.
Result<std::vector<RefEntry>> list_refs(const Repository& repository, bool include_head = true);

/// Maps a full ref name to its kind (never fails; unknown prefixes are
/// RefKind::Other). Pure helper, exposed for tests and the CLI.
RefKind ref_kind_of(const std::string& name);

} // namespace tgitcore
