// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Commit history via libgit2 revwalk. RevisionEntry mirrors upstream
// src/Git/GitRev.h.

#include "tgitcore/log.hpp"

#include "libgit2.hpp"
#include "utils.hpp"

#include <cstdio>
#include <ctime>
#include <map>

namespace tgitcore
{

namespace
{

std::map<std::string, std::vector<std::string>> collect_ref_decoration(git_repository* repo)
{
	std::map<std::string, std::vector<std::string>> decoration;

	git_reference_iterator* iter_raw = nullptr;
	if (git_reference_iterator_new(&iter_raw, repo) != 0)
		return decoration;
	detail::ReferenceIteratorPtr iter{iter_raw};

	const char* name = nullptr;
	while (git_reference_next_name(&name, iter.get()) == 0)
	{
		git_reference* ref_raw = nullptr;
		if (git_reference_lookup(&ref_raw, repo, name) != 0)
			continue;
		detail::ReferencePtr ref{ref_raw};

		std::string shorthand = name;
		if (detail::starts_with(shorthand, "refs/heads/"))
			shorthand = shorthand.substr(11);
		else if (detail::starts_with(shorthand, "refs/remotes/"))
			shorthand = shorthand.substr(13);
		else if (detail::starts_with(shorthand, "refs/tags/"))
			shorthand = shorthand.substr(10);

		if (git_reference_type(ref.get()) == GIT_REFERENCE_DIRECT)
		{
			const git_oid* oid = git_reference_target(ref.get());
			if (oid)
				decoration[detail::oid_to_str(oid)].push_back(shorthand);
		}
		else
		{
			git_reference* resolved_raw = nullptr;
			if (git_reference_resolve(&resolved_raw, ref.get()) == 0)
			{
				detail::ReferencePtr resolved{resolved_raw};
				const git_oid* oid = git_reference_target(resolved.get());
				if (oid)
					decoration[detail::oid_to_str(oid)].push_back(shorthand);
			}
		}
	}

	// HEAD first, like git log decorations
	git_reference* head_raw = nullptr;
	if (git_reference_lookup(&head_raw, repo, "HEAD") == 0)
	{
		detail::ReferencePtr head{head_raw};
		git_reference* resolved_raw = nullptr;
		if (git_reference_resolve(&resolved_raw, head.get()) == 0)
		{
			detail::ReferencePtr resolved{resolved_raw};
			const git_oid* oid = git_reference_target(resolved.get());
			if (oid)
			{
				auto& list = decoration[detail::oid_to_str(oid)];
				list.insert(list.begin(), "HEAD");
			}
		}
	}

	return decoration;
}

} // namespace

void split_message(const std::string& message, std::string& subject, std::string& body)
{
	subject.clear();
	body.clear();

	std::string trimmed = detail::trim(message);

	// git convention: subject = first paragraph (folded), body = the rest
	std::size_t pos = trimmed.find("\n\n");
	std::string head;
	std::string rest;
	if (pos == std::string::npos)
	{
		head = trimmed;
	}
	else
	{
		head = trimmed.substr(0, pos);
		rest = detail::trim(trimmed.substr(pos + 2));
	}

	// fold newlines inside the subject paragraph to spaces
	subject = detail::replace_all(head, "\n", " ");
	subject = detail::trim(subject);
	body = rest;
}

std::string format_commit_date(std::int64_t unix_time, int tz_offset_minutes)
{
	const std::time_t local = static_cast<std::time_t>(unix_time + tz_offset_minutes * 60);
	std::tm tm{};
	if (!gmtime_r(&local, &tm))
		return {};
	char buffer[64] = {};
	const long offset = static_cast<long>(tz_offset_minutes);
	const char sign = offset >= 0 ? '+' : '-';
	const long abs_offset = offset >= 0 ? offset : -offset;
	std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d:%02d %c%02ld%02ld",
		tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
		tm.tm_hour, tm.tm_min, tm.tm_sec,
		sign, abs_offset / 60, abs_offset % 60);
	return buffer;
}

std::string format_revision_oneline(const RevisionEntry& entry)
{
	std::string line = entry.abbrev;
	if (entry.refs.empty() == false)
	{
		line += " (";
		for (std::size_t i = 0; i < entry.refs.size(); ++i)
		{
			if (i)
				line += ", ";
			line += entry.refs[i];
		}
		line += ")";
	}
	line += " ";
	line += format_commit_date(entry.commit_time, entry.tz_offset);
	line += " ";
	line += entry.author;
	line += " ";
	line += entry.subject;
	while (line.back() == ' ')
		line.pop_back();
	return line;
}

Result<std::vector<RevisionEntry>> log(const Repository& repository, const LogOptions& options)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	git_revwalk* walk_raw = nullptr;
	if (int rc = git_revwalk_new(&walk_raw, repository.raw()); rc != 0)
		return detail::make_git_error("git_revwalk_new", rc);
	detail::RevwalkPtr walk{walk_raw};
	// GIT_SORT_NONE is git's default order (reverse chronological with
	// child-before-parent guarantees); GIT_SORT_TIME breaks ordering for
	// commits with identical timestamps
	git_revwalk_sorting(walk.get(), GIT_SORT_NONE);

	if (options.all)
	{
		if (int rc = git_revwalk_push_glob(walk.get(), "refs/*"); rc != 0)
			return detail::make_git_error("git_revwalk_push_glob(refs/*)", rc);
	}
	else if (!options.range.empty())
	{
		if (options.range.find("..") != std::string::npos)
		{
			if (int rc = git_revwalk_push_range(walk.get(), options.range.c_str()); rc != 0)
				return detail::make_git_error("git_revwalk_push_range(" + options.range + ")", rc);
		}
		else
		{
			// a single revision: accept anything git accepts (refs,
			// "HEAD~1", tags, …) by resolving it first
			git_object* object_raw = nullptr;
			int rc = git_revparse_single(&object_raw, repository.raw(), options.range.c_str());
			if (rc != 0)
				return detail::make_git_error("cannot resolve '" + options.range + "'", rc);
			detail::ObjectPtr object{object_raw};
			const git_oid* oid = git_object_id(object.get());
			if (!oid)
				return detail::make_git_error("cannot resolve '" + options.range + "' (no oid)", 0);
			git_oid resolved{};
			git_oid_cpy(&resolved, oid);
			if (int rc2 = git_revwalk_push(walk.get(), &resolved); rc2 != 0)
				return detail::make_git_error("git_revwalk_push(" + options.range + ")", rc2);
		}
	}
	else
	{
		// unborn HEAD (fresh repository): no history yet
		if (repository.head_unborn())
			return std::vector<RevisionEntry>{};
		const int rc = git_revwalk_push_head(walk.get());
		if (rc == GIT_EUNBORNBRANCH || rc == GIT_ENOTFOUND)
			return std::vector<RevisionEntry>{};
		if (rc != 0)
			return detail::make_git_error("git_revwalk_push_head", rc);
	}

	const auto decoration = collect_ref_decoration(repository.raw());

	std::vector<RevisionEntry> revisions;
	git_oid oid{};
	while (git_revwalk_next(&oid, walk.get()) == 0)
	{
		if (options.max_count >= 0 && static_cast<int>(revisions.size()) >= options.max_count)
			break;

		git_commit* commit_raw = nullptr;
		if (int rc = git_commit_lookup(&commit_raw, repository.raw(), &oid); rc != 0)
			continue;
		detail::CommitPtr commit{commit_raw};

		if (!options.path.empty())
		{
			// history simplification: keep commits whose tree differs from
			// the first parent's tree for the given path (root commits are
			// compared against the empty tree)
			git_tree* tree_raw = nullptr;
			if (git_commit_tree(&tree_raw, commit.get()) != 0)
				continue;
			detail::TreePtr tree{tree_raw};

			git_diff_options diff_opts{};
			diff_opts.version = GIT_DIFF_OPTIONS_VERSION;
			const char* pathspec_strings[] = {options.path.c_str()};
			diff_opts.pathspec.strings = const_cast<char**>(pathspec_strings);
			diff_opts.pathspec.count = 1;

			git_tree* parent_tree_raw = nullptr;
			if (git_commit_parentcount(commit.get()) > 0)
			{
				git_commit* parent_raw = nullptr;
				if (git_commit_parent(&parent_raw, commit.get(), 0) == 0)
					git_commit_tree(&parent_tree_raw, parent_raw);
				if (parent_raw)
					git_commit_free(parent_raw);
			}

			git_diff* diff_raw = nullptr;
			const int diff_rc = git_diff_tree_to_tree(&diff_raw, repository.raw(), parent_tree_raw, tree.get(), &diff_opts);
			if (parent_tree_raw)
				git_tree_free(parent_tree_raw);
			if (diff_rc != 0)
				continue;
			detail::DiffPtr diff{diff_raw};
			if (git_diff_num_deltas(diff.get()) == 0)
				continue;
		}

		RevisionEntry entry;
		entry.hash = detail::oid_to_str(git_commit_id(commit.get()));

		git_object* object_raw = nullptr;
		if (git_object_lookup(&object_raw, repository.raw(), &oid, GIT_OBJECT_COMMIT) == 0)
		{
			detail::ObjectPtr object{object_raw};
			git_buf short_id{};
			if (git_object_short_id(&short_id, object.get()) == 0)
			{
				if (short_id.ptr)
					entry.abbrev = short_id.ptr;
				git_buf_dispose(&short_id);
			}
		}
		if (entry.abbrev.empty())
			entry.abbrev = entry.hash.substr(0, 7);

		const git_signature* author = git_commit_author(commit.get());
		if (author)
		{
			entry.author = author->name ? author->name : "";
			entry.author_email = author->email ? author->email : "";
		}
		const git_signature* committer = git_commit_committer(commit.get());
		if (committer)
		{
			entry.committer = committer->name ? committer->name : "";
			entry.committer_email = committer->email ? committer->email : "";
			entry.commit_time = committer->when.time;
			entry.tz_offset = committer->when.offset;
		}

		split_message(git_commit_message(commit.get()) ? git_commit_message(commit.get()) : "", entry.subject, entry.body);
		entry.parent_count = static_cast<int>(git_commit_parentcount(commit.get()));

		auto it = decoration.find(entry.hash);
		if (it != decoration.end())
			entry.refs = it->second;

		revisions.push_back(std::move(entry));
	}

	return revisions;
}

} // namespace tgitcore
