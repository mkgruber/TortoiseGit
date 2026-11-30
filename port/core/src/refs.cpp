// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Reference browsing via libgit2's reference iterator (see header).

#include "tgitcore/refs.hpp"

#include <algorithm>

#include "libgit2.hpp"
#include "utils.hpp"

namespace tgitcore
{

RefKind ref_kind_of(const std::string& name)
{
	if (detail::starts_with(name, "refs/heads/"))
		return RefKind::Branch;
	if (detail::starts_with(name, "refs/remotes/"))
		return RefKind::Remote;
	if (detail::starts_with(name, "refs/tags/"))
		return RefKind::Tag;
	return RefKind::Other;
}

namespace
{

RefEntry describe_reference(git_reference* ref_raw, bool is_head)
{
	detail::ReferencePtr ref{ref_raw};
	RefEntry entry;

	const char* name = git_reference_name(ref.get());
	entry.name = name ? name : "";
	const char* shorthand = git_reference_shorthand(ref.get());
	entry.shorthand = shorthand ? shorthand : entry.name;
	entry.kind = ref_kind_of(entry.name);
	entry.is_head = is_head;

	if (git_reference_type(ref.get()) == GIT_REFERENCE_DIRECT)
	{
		const git_oid* target = git_reference_target(ref.get());
		if (target)
			entry.target = detail::oid_to_str(target);

		// annotated tags: report the commit they dereference to
		// (like git for-each-ref --peel)
		if (entry.kind == RefKind::Tag)
		{
			git_object* peeled_raw = nullptr;
			if (git_reference_peel(&peeled_raw, ref.get(), GIT_OBJECT_COMMIT) == 0)
			{
				detail::ObjectPtr peeled{peeled_raw};
				const std::string peeled_id = detail::oid_to_str(git_object_id(peeled.get()));
				if (peeled_id != entry.target)
					entry.peeled = peeled_id;
			}
		}
	}
	else
	{
		const char* symbolic = git_reference_symbolic_target(ref.get());
		if (symbolic)
			entry.symbolic_target = symbolic;
	}
	return entry;
}

} // namespace

Result<std::vector<RefEntry>> list_refs(const Repository& repository, bool include_head)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	detail::ensure_libgit2();

	std::vector<RefEntry> refs;

	if (include_head)
	{
		git_reference* head_raw = nullptr;
		if (git_reference_lookup(&head_raw, repository.raw(), "HEAD") == 0)
			refs.push_back(describe_reference(head_raw, true));
	}

	git_reference_iterator* iter_raw = nullptr;
	int rc = git_reference_iterator_new(&iter_raw, repository.raw());
	if (rc != 0)
		return detail::make_git_error("git_reference_iterator_new", rc);
	detail::ReferenceIteratorPtr iter{iter_raw};

	git_reference* ref_raw = nullptr;
	while (git_reference_next(&ref_raw, iter.get()) == 0)
		refs.push_back(describe_reference(ref_raw, false));

	// git-like order: HEAD first (when present), then branches,
	// remote-tracking branches, tags, others — each by name
	const std::size_t first_sortable = include_head && !refs.empty() ? 1 : 0;
	std::sort(refs.begin() + static_cast<std::ptrdiff_t>(first_sortable), refs.end(),
		[](const RefEntry& a, const RefEntry& b) {
			if (a.kind != b.kind)
				return static_cast<int>(a.kind) < static_cast<int>(b.kind);
			return a.name < b.name;
		});
	return refs;
}

} // namespace tgitcore
