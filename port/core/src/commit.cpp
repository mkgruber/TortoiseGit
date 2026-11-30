// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Staging and committing via libgit2 (index manipulation, commit creation,
// amend). The author/committer identity comes from the git config
// (user.name/user.email), like git itself requires.

#include "tgitcore/commit.hpp"

#include "libgit2.hpp"
#include "utils.hpp"

#include <cstdio>

namespace tgitcore
{

namespace
{

// The committer identity (and, for non-amend commits, the author identity)
// must come from user.name/user.email, exactly like git requires.
Result<detail::SignaturePtr> signature_from_config(git_repository* repo)
{
	git_config* config_raw = nullptr;
	if (git_repository_config_snapshot(&config_raw, repo) != 0)
		return detail::make_git_error("git_repository_config_snapshot", -1);
	detail::ConfigPtr config{config_raw};

	const char* name = nullptr;
	const char* email = nullptr;
	const bool have_name = git_config_get_string(&name, config.get(), "user.name") == 0 && name && *name;
	const bool have_email = git_config_get_string(&email, config.get(), "user.email") == 0 && email && *email;

	if (!have_name || !have_email)
	{
		std::string message = "user.name and user.email must be configured";
		if (!have_name && have_email)
			message = "user.name is not configured";
		else if (have_name && !have_email)
			message = "user.email is not configured";
		return Error::git(std::move(message), GIT_ERROR);
	}

	git_signature* signature_raw = nullptr;
	if (git_signature_now(&signature_raw, name, email) != 0 || !signature_raw)
		return detail::make_git_error("git_signature_now", -1);
	return detail::SignaturePtr{signature_raw};
}

} // namespace

Result<void> stage(const Repository& repository, const std::vector<std::string>& paths)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	git_index* index_raw = nullptr;
	int rc = git_repository_index(&index_raw, repository.raw());
	if (rc != 0)
		return detail::make_git_error("git_repository_index", rc);
	detail::IndexPtr index{index_raw};

	if (paths.empty())
	{
		// stage everything: `git add -A` semantics
		rc = git_index_add_all(index.get(), nullptr, GIT_INDEX_ADD_DEFAULT, nullptr, nullptr);
		if (rc != 0)
			return detail::make_git_error("git_index_add_all", rc);
		// also pick up deletions of tracked files
		rc = git_index_update_all(index.get(), nullptr, nullptr, nullptr);
		if (rc != 0)
			return detail::make_git_error("git_index_update_all", rc);
	}
	else
	{
		for (const std::string& path : paths)
		{
			const std::string full = repository.workdir() + path;
			FILE* file = std::fopen(full.c_str(), "rb");
			const bool exists = file != nullptr;
			if (file)
				std::fclose(file);

			if (exists)
			{
				rc = git_index_add_bypath(index.get(), path.c_str());
				if (rc != 0)
					return detail::make_git_error("git_index_add_bypath(" + path + ")", rc);
			}
			else
			{
				// deleted (or renamed away): mirror `git add -A -- <path>`
				rc = git_index_remove_bypath(index.get(), path.c_str());
				if (rc != 0)
					return detail::make_git_error("git_index_remove_bypath(" + path + ")", rc);
			}
		}
	}

	rc = git_index_write(index.get());
	if (rc != 0)
		return detail::make_git_error("git_index_write", rc);
	return {};
}

Result<std::vector<FileStatusEntry>> staged_files(const Repository& repository)
{
	StatusOptions options;
	options.include_untracked = false;
	options.recurse_untracked_dirs = false;
	options.include_ignored = false;

	Result<std::vector<FileStatusEntry>> all = status(repository, options);
	if (!all)
		return all.error();

	std::vector<FileStatusEntry> staged;
	for (const FileStatusEntry& entry : all.value())
		if (entry.staged())
			staged.push_back(entry);
	return staged;
}

Result<std::string> commit(const Repository& repository, const std::string& message, const CommitOptions& options)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (message.empty())
		return Error::invalidArgument("empty commit message");

	git_index* index_raw = nullptr;
	int rc = git_repository_index(&index_raw, repository.raw());
	if (rc != 0)
		return detail::make_git_error("git_repository_index", rc);
	detail::IndexPtr index{index_raw};

	git_oid tree_oid{};
	rc = git_index_write_tree(&tree_oid, index.get());
	if (rc != 0)
		return detail::make_git_error("git_index_write_tree", rc);

	git_tree* tree_raw = nullptr;
	rc = git_tree_lookup(&tree_raw, repository.raw(), &tree_oid);
	if (rc != 0)
		return detail::make_git_error("git_tree_lookup", rc);
	detail::TreePtr tree{tree_raw};

	// HEAD commit: the parent to keep, or the commit to amend
	git_commit* head_raw = nullptr;
	const bool has_head = git_revparse_single(reinterpret_cast<git_object**>(&head_raw), repository.raw(), "HEAD^{commit}") == 0;
	if (!has_head)
		head_raw = nullptr; // expected for the first commit (unborn HEAD)
	detail::CommitPtr head{head_raw};

	if (options.amend && !has_head)
		return Error::notFound("cannot amend: HEAD does not exist");

	// refuse empty commits unless allowed (mirrors git's default);
	// amending with an unchanged tree/message is always allowed
	if (!options.amend && !options.allow_empty)
	{
		git_diff* diff_raw = nullptr;
		git_diff_options diff_opts{};
		diff_opts.version = GIT_DIFF_OPTIONS_VERSION;
		if (head)
		{
			git_tree* head_tree_raw = nullptr;
			git_commit_tree(&head_tree_raw, head.get());
			detail::TreePtr head_tree{head_tree_raw};
			rc = git_diff_tree_to_tree(&diff_raw, repository.raw(), head_tree.get(), tree.get(), &diff_opts);
		}
		else
		{
			rc = git_diff_tree_to_tree(&diff_raw, repository.raw(), nullptr, tree.get(), &diff_opts);
		}
		if (rc != 0)
			return detail::make_git_error("git_diff_tree_to_tree", rc);
		detail::DiffPtr diff{diff_raw};
		if (git_diff_num_deltas(diff.get()) == 0)
			return Error::git("nothing to commit (use allow_empty to commit anyway)", GIT_EINVALIDSPEC);
	}

	// committer identity is always required; the author of an amended
	// commit is kept from the original commit (git's default)
	Result<detail::SignaturePtr> committer = signature_from_config(repository.raw());
	if (!committer)
		return committer.error();

	detail::SignaturePtr author;
	if (options.amend && head)
	{
		const git_signature* original = git_commit_author(head.get());
		git_signature* author_raw = nullptr;
		if (!original || git_signature_dup(&author_raw, original) != 0 || !author_raw)
			return detail::make_git_error("git_signature_dup", -1);
		author.reset(author_raw);
	}
	else
	{
		Result<detail::SignaturePtr> config_author = signature_from_config(repository.raw());
		if (!config_author)
			return config_author.error();
		author = std::move(config_author.value());
	}

	git_oid commit_oid{};
	if (options.amend)
	{
		// git_commit_amend(git_oid* id, const git_commit* commit_to_amend,
		//                  const char* update_ref, author, committer,
		//                  message_encoding, message, tree)
		rc = git_commit_amend(&commit_oid, head.get(), "HEAD", author.get(), committer.value().get(), nullptr,
			message.c_str(), tree.get());
	}
	else if (head)
	{
		const git_commit* parents[] = {head.get()};
		rc = git_commit_create(&commit_oid, repository.raw(), "HEAD", author.get(), committer.value().get(), nullptr,
			message.c_str(), tree.get(), 1, parents);
	}
	else
	{
		rc = git_commit_create(&commit_oid, repository.raw(), "HEAD", author.get(), committer.value().get(), nullptr,
			message.c_str(), tree.get(), 0, nullptr);
	}
	if (rc != 0)
		return detail::make_git_error(options.amend ? "git_commit_amend" : "git_commit_create", rc);

	return detail::oid_to_str(&commit_oid);
}

} // namespace tgitcore
