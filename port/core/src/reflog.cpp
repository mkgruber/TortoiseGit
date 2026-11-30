// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Reflog reads via libgit2 (see header comment).

#include "tgitcore/reflog.hpp"

#include "libgit2.hpp"
#include "utils.hpp"

namespace tgitcore
{

namespace
{

ReflogEntry make_entry(const std::string& ref_name, const git_reflog_entry* entry_raw)
{
	ReflogEntry entry;
	entry.ref = ref_name;

	const git_oid* old_id = detail::reflog_entry_old_id(entry_raw);
	if (old_id && !git_oid_is_zero(old_id))
		entry.old_hash = detail::oid_to_str(old_id);
	entry.new_hash = detail::oid_to_str(detail::reflog_entry_new_id(entry_raw));

	const git_signature* committer = git_reflog_entry_committer(entry_raw);
	if (committer)
	{
		entry.committer = committer->name ? committer->name : "";
		entry.committer_email = committer->email ? committer->email : "";
		entry.date = committer->when.time;
	}

	// git writes "<action>: <summary>" messages; some entries (stash
	// commits, for instance) have no prefix
	const char* message = git_reflog_entry_message(entry_raw);
	if (message)
	{
		const std::string text = detail::trim_right(message);
		const std::size_t colon = text.find(": ");
		if (colon != std::string::npos)
		{
			entry.action = text.substr(0, colon);
			entry.summary = text.substr(colon + 2);
		}
		else
		{
			entry.summary = text;
		}
	}
	return entry;
}

} // namespace

Result<std::vector<ReflogEntry>> reflog(const Repository& repository, const std::string& ref, int max_entries)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	detail::ensure_libgit2();

	// libgit2's git_reflog_read takes the ref name literally (it reads
	// .git/logs/<name> without dwim), so shorthands must be resolved to
	// full ref names first — "master" -> "refs/heads/master", "stash"
	// -> "refs/stash", exactly like `git reflog show` accepts them.
	// It also reports success (with an empty reflog) for names that are
	// not refs at all, so existence is checked separately.
	std::string resolved = ref;
	if (ref != "HEAD" && ref.rfind("refs/", 0) != 0)
	{
		git_reference* dwim_raw = nullptr;
		if (git_reference_dwim(&dwim_raw, repository.raw(), ref.c_str()) != 0)
			return Error::notFound("no reflog for '" + ref + "': no such ref", GIT_ENOTFOUND);
		detail::ReferencePtr dwim{dwim_raw};
		resolved = git_reference_name(dwim.get());
	}
	else
	{
		git_reference* check_raw = nullptr;
		if (git_reference_lookup(&check_raw, repository.raw(), resolved.c_str()) != 0)
			return Error::notFound("no reflog for '" + ref + "': no such ref", GIT_ENOTFOUND);
		detail::ReferencePtr check{check_raw};
	}

	git_reflog* reflog_raw = nullptr;
	int rc = git_reflog_read(&reflog_raw, repository.raw(), resolved.c_str());
	if (rc != 0)
	{
		const git_error* last = git_error_last();
		std::string message = "no reflog for '" + ref + "'";
		if (last && last->message)
			message += ": " + std::string{last->message};
		return Error::notFound(std::move(message), rc);
	}
	detail::ReflogPtr reflog_handle{reflog_raw};

	const std::size_t count = git_reflog_entrycount(reflog_handle.get());
	const std::size_t limit = max_entries < 0
		? count
		: std::min(count, static_cast<std::size_t>(max_entries));

	std::vector<ReflogEntry> entries;
	entries.reserve(limit);
	for (std::size_t i = 0; i < limit; ++i) // index 0 is the newest entry
	{
		const git_reflog_entry* entry_raw = git_reflog_entry_byindex(reflog_handle.get(), i);
		if (!entry_raw)
			break;
		entries.push_back(make_entry(ref, entry_raw));
	}
	return entries;
}

} // namespace tgitcore
