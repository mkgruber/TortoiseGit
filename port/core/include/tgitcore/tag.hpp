// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Tag management. Mirrors the upstream tag manager (TortoiseProc "tag"
// dialog backed by src/Git): listing, creating (annotated + lightweight),
// deleting and verifying tags.
//
// Implementation choice: listing, creation and deletion use libgit2
// (fast local reads/writes, mirrors `git tag` semantics). Verification
// shells out to `git tag -v` because signature checking goes through
// gpg with the user's keyring — exactly the case where upstream also
// relies on the git executable.

#pragma once

#include "error.hpp"
#include "process.hpp"
#include "repo.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tgitcore
{

struct TagEntry
{
	std::string name; ///< tag name without the refs/tags/ prefix ("v1.0")
	std::string target; ///< object id the ref points at (tag object for annotated tags)
	std::string peeled; ///< commit id the tag dereferences to (equals target for lightweight tags)
	bool annotated = false; ///< true when the ref points at a tag object
	std::string message; ///< annotation message (subject), empty for lightweight tags
	std::string tagger; ///< tagger of an annotated tag, empty otherwise
	std::string tagger_email;
	std::int64_t date = 0; ///< unix timestamp of the tagging
};

/// Lists all tags (refs/tags), ordered by name. Includes the annotation
/// metadata for annotated tags and the peeled commit for every tag.
Result<std::vector<TagEntry>> list_tags(const Repository& repository);

/// Creates a tag at target_ref (default: HEAD). With a non-empty message
/// an annotated tag object is created (tagger from repository config);
/// with an empty message a lightweight tag. Returns the tag name.
Result<std::string> create_tag(const Repository& repository, const std::string& name, const std::string& message = "", const std::string& target_ref = "HEAD");

/// Deletes a tag (`git tag -d` semantics, libgit2 git_tag_delete).
Result<void> delete_tag(const Repository& repository, const std::string& name);

/// Verifies a signed tag via `git tag -v` (gpg). The process result
/// carries gpg's output; exit_code 0 means the signature is valid.
Result<ProcessResult> verify_tag(const Repository& repository, const std::string& name);

} // namespace tgitcore
