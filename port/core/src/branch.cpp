// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Branch listing/creation via libgit2; switching and deleting via the git
// CLI so git's safety checks (dirty worktree, hooks) stay in charge.

#include "tgitcore/branch.hpp"

#include <algorithm>

#include "libgit2.hpp"
#include "tgitcore/process.hpp"

namespace tgitcore
{

Result<std::vector<BranchEntry>> list_branches(const Repository& repository, bool all)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	git_branch_iterator* iter_raw = nullptr;
	const git_branch_t type = all ? GIT_BRANCH_ALL : GIT_BRANCH_LOCAL;
	const int rc = git_branch_iterator_new(&iter_raw, repository.raw(), type);
	if (rc != 0)
		return detail::make_git_error("git_branch_iterator_new", rc);
	detail::BranchIteratorPtr iter{iter_raw};

	std::vector<BranchEntry> branches;
	git_reference* ref_raw = nullptr;
	git_branch_t ref_type = GIT_BRANCH_LOCAL;
	while (git_branch_next(&ref_raw, &ref_type, iter.get()) == 0)
	{
		detail::ReferencePtr ref{ref_raw};

		BranchEntry entry;
		const char* shorthand = git_reference_shorthand(ref.get());
		entry.name = shorthand ? shorthand : "";
		entry.type = ref_type == GIT_BRANCH_REMOTE ? BranchType::Remote : BranchType::Local;

		if (ref_type == GIT_BRANCH_LOCAL)
		{
			entry.is_head = git_branch_is_head(ref.get()) == 1;
			git_reference* upstream_raw = nullptr;
			if (git_branch_upstream(&upstream_raw, ref.get()) == 0)
			{
				detail::ReferencePtr upstream{upstream_raw};
				const char* upstream_name = git_reference_shorthand(upstream.get());
				entry.upstream = upstream_name ? upstream_name : "";
			}
		}

		branches.push_back(std::move(entry));
	}

	// stable, git-like ordering: local branches first, then remotes,
	// each alphabetically
	std::sort(branches.begin(), branches.end(), [](const BranchEntry& a, const BranchEntry& b) {
		if (a.type != b.type)
			return a.type == BranchType::Local;
		return a.name < b.name;
	});

	return branches;
}

Result<std::string> current_branch(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	if (repository.head_detached())
		return std::string{};
	if (repository.head_unborn())
	{
		// read the unborn HEAD symref name (git's default branch case)
		git_reference* head_raw = nullptr;
		if (git_reference_lookup(&head_raw, repository.raw(), "HEAD") == 0)
		{
			detail::ReferencePtr head{head_raw};
			const char* target = git_reference_symbolic_target(head.get());
			if (target)
			{
				std::string name = target;
				if (name.rfind("refs/heads/", 0) == 0)
					name = name.substr(11);
				return name;
			}
		}
		return std::string{};
	}

	git_reference* head_raw = nullptr;
	const int rc = git_repository_head(&head_raw, repository.raw());
	if (rc != 0)
		return detail::make_git_error("git_repository_head", rc);
	detail::ReferencePtr head{head_raw};

	if (git_reference_is_branch(head.get()) != 1)
		return std::string{}; // detached after all
	const char* shorthand = git_reference_shorthand(head.get());
	return shorthand ? std::string{shorthand} : std::string{};
}

Result<std::string> create_branch(const Repository& repository, const std::string& name, const std::string& start_ref)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (name.empty() || name == "HEAD")
		return Error::invalidArgument("invalid branch name '" + name + "'");

	std::string ref = start_ref.empty() ? "HEAD" : start_ref;

	git_object* object_raw = nullptr;
	int rc = git_revparse_single(&object_raw, repository.raw(), ref.c_str());
	if (rc != 0)
		return detail::make_git_error("cannot resolve '" + ref + "'", rc);
	detail::ObjectPtr object{object_raw};

	git_commit* commit_raw = nullptr;
	rc = git_object_peel(reinterpret_cast<git_object**>(&commit_raw), object.get(), GIT_OBJECT_COMMIT);
	if (rc != 0)
		return detail::make_git_error("'" + ref + "' does not point to a commit", rc);
	detail::CommitPtr commit{commit_raw};

	git_reference* branch_raw = nullptr;
	rc = git_branch_create(&branch_raw, repository.raw(), name.c_str(), commit.get(), 0);
	if (rc == GIT_EEXISTS)
		return Error::invalidArgument("branch '" + name + "' already exists");
	if (rc != 0)
		return detail::make_git_error("git_branch_create(" + name + ")", rc);
	detail::ReferencePtr branch{branch_raw};

	const char* shorthand = git_reference_shorthand(branch.get());
	return shorthand ? std::string{shorthand} : name;
}

Result<ProcessResult> switch_branch(const Repository& repository, const std::string& name)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (name.empty())
		return Error::invalidArgument("empty branch name");

	// `git switch` (git >= 2.23); fall back to `git checkout` for older git
	ProcessResult proc = run_git(repository.cli_dir(), {"switch", name});
	if (proc.exit_code != 0 && proc.err.find("switch") != std::string::npos && proc.err.find("is not a git command") != std::string::npos)
		proc = run_git(repository.cli_dir(), {"checkout", name});
	if (proc.exit_code != 0)
		return Error::process("git switch " + name + " failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> delete_branch(const Repository& repository, const std::string& name, bool force)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (name.empty())
		return Error::invalidArgument("empty branch name");

	ProcessResult proc = run_git(repository.cli_dir(), {"branch", force ? "-D" : "-d", name});
	if (proc.exit_code != 0)
		return Error::process("git branch " + std::string(force ? "-D" : "-d") + " " + name + " failed: " + proc.err, proc.exit_code);
	return proc;
}

} // namespace tgitcore
