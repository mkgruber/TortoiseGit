// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// In-progress operation detection (admin-dir markers, like git status)
// and conflict enumeration (libgit2 index conflict iterator).

#include "tgitcore/mergestate.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "libgit2.hpp"
#include "tgitcore/branch.hpp"
#include "utils.hpp"

namespace tgitcore
{

namespace
{

std::string read_small_file(const std::filesystem::path& file)
{
	std::ifstream in{file, std::ios::binary};
	if (!in)
		return {};
	return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

std::string trim_hash(std::string hash)
{
	hash = detail::trim(hash);
	// MERGE_HEAD can list several lines during an octopus merge
	if (hash.size() > GIT_OID_SHA1_HEXSIZE)
		hash.resize(GIT_OID_SHA1_HEXSIZE);
	return hash;
}

} // namespace

Result<RepoState> repo_state(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	namespace fs = std::filesystem;
	const fs::path gitdir{repository.gitdir()};
	std::error_code ec;

	const fs::path rebase_merge = gitdir / "rebase-merge";
	const fs::path rebase_apply = gitdir / "rebase-apply";

	RepoState state;
	state.in_merge = fs::exists(gitdir / "MERGE_HEAD", ec);
	state.in_rebase = fs::exists(rebase_merge, ec) || fs::exists(rebase_apply, ec);
	state.rebase_interactive = fs::exists(rebase_merge / "interactive", ec);
	state.in_cherry_pick = fs::exists(gitdir / "CHERRY_PICK_HEAD", ec);
	state.in_revert = fs::exists(gitdir / "REVERT_HEAD", ec);
	state.in_bisect = fs::exists(gitdir / "BISECT_LOG", ec);

	if (fs::exists(rebase_merge / "head-name", ec))
		state.head_name = detail::trim(read_small_file(rebase_merge / "head-name"));
	if (state.head_name.empty())
	{
		Result<std::string> branch = current_branch(repository);
		state.head_name = branch ? branch.value() : "";
	}

	if (fs::exists(rebase_merge / "orig-head", ec))
		state.orig_head = trim_hash(read_small_file(rebase_merge / "orig-head"));
	if (state.orig_head.empty() && !repository.head_unborn())
	{
		git_oid head_id{};
		if (git_reference_name_to_id(&head_id, repository.raw(), "HEAD") == 0)
			state.orig_head = detail::oid_to_str(&head_id);
	}

	// git status precedence: rebase (incl. its conflicted merges) first
	if (state.in_rebase)
		state.operation = fs::exists(rebase_merge, ec) ? RepoOperation::Rebase : RepoOperation::RebaseApply;
	else if (state.in_merge)
		state.operation = RepoOperation::Merge;
	else if (state.in_cherry_pick)
		state.operation = RepoOperation::CherryPick;
	else if (state.in_revert)
		state.operation = RepoOperation::Revert;
	else if (state.in_bisect)
		state.operation = RepoOperation::Bisect;

	return state;
}

Result<std::vector<ConflictEntry>> conflicts(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	detail::ensure_libgit2();

	git_index* index_raw = nullptr;
	int rc = git_repository_index(&index_raw, repository.raw());
	if (rc != 0)
		return detail::make_git_error("git_repository_index", rc);
	detail::IndexPtr index{index_raw};

	// the repository caches its index; re-read so conflicts created by an
	// external `git merge`/`git rebase` since the repository was opened
	// are visible (cheap: only reloads when the file changed)
	rc = git_index_read(index.get(), 0);
	if (rc != 0)
		return detail::make_git_error("git_index_read", rc);

	git_index_conflict_iterator* iter_raw = nullptr;
	rc = git_index_conflict_iterator_new(&iter_raw, index.get());
	if (rc != 0)
		return detail::make_git_error("git_index_conflict_iterator_new", rc);
	detail::IndexConflictIteratorPtr iter{iter_raw};

	std::vector<ConflictEntry> entries;
	const git_index_entry* ancestor = nullptr;
	const git_index_entry* ours = nullptr;
	const git_index_entry* theirs = nullptr;
	while ((rc = git_index_conflict_next(&ancestor, &ours, &theirs, iter.get())) == 0)
	{
		// stages may be null (add/add has no base; delete/modify has one side missing)
		const git_index_entry* any = ours ? ours : (theirs ? theirs : ancestor);
		if (!any || !any->path)
			continue;

		ConflictEntry entry;
		entry.path = any->path;
		if (ancestor)
			entry.base_hash = detail::oid_to_str(detail::index_entry_id(ancestor));
		if (ours)
			entry.ours_hash = detail::oid_to_str(detail::index_entry_id(ours));
		if (theirs)
			entry.theirs_hash = detail::oid_to_str(detail::index_entry_id(theirs));
		entries.push_back(std::move(entry));
	}
	if (rc != GIT_ITEROVER)
		return detail::make_git_error("git_index_conflict_next", rc);

	std::sort(entries.begin(), entries.end(), [](const ConflictEntry& a, const ConflictEntry& b) { return a.path < b.path; });
	return entries;
}

Result<std::optional<ConflictEntry>> conflict_for(const Repository& repository, const std::string& path)
{
	Result<std::vector<ConflictEntry>> list = conflicts(repository);
	if (!list)
		return list.error();

	for (const ConflictEntry& entry : list.value())
		if (entry.path == path)
			return std::optional<ConflictEntry>{entry};
	return std::optional<ConflictEntry>{};
}

} // namespace tgitcore
