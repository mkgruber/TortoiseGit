// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Internal libgit2 helpers: library init, RAII pointer aliases and small
// version-compatibility shims. Not installed with the public headers.

#pragma once

#include <git2.h>

// libgit2 < 1.7 (Debian 12 ships 1.5, Ubuntu 22.04 ships 1.3) predates the
// SHA-256-era OID size macros.  For the SHA-1 OIDs used throughout the
// port the classic constant is the same value (40 hex chars), so fall
// back to it.  Needed so the release packages build on the supported
// older distributions; no behavior change either way.
#ifndef GIT_OID_SHA1_HEXSIZE
#define GIT_OID_SHA1_HEXSIZE GIT_OID_HEXSZ
#endif

#include <cstddef>
#include <memory>
#include <string>

namespace tgitcore::detail
{

/// Initializes libgit2 on first use and shuts it down at process exit.
class Git2Library
{
public:
	Git2Library() { git_libgit2_init(); }
	~Git2Library() { git_libgit2_shutdown(); }
	Git2Library(const Git2Library&) = delete;
	Git2Library& operator=(const Git2Library&) = delete;

	static Git2Library& instance()
	{
		static Git2Library library;
		return library;
	}
};

inline void ensure_libgit2()
{
	(void)Git2Library::instance();
}

template <typename T, void (*FreeFn)(T*)>
struct GitDeleter
{
	void operator()(T* p) const
	{
		if (p)
			FreeFn(p);
	}
};

template <typename T, void (*FreeFn)(T*)>
using git_ptr = std::unique_ptr<T, GitDeleter<T, FreeFn>>;

using RepositoryPtr = git_ptr<git_repository, git_repository_free>;
using CommitPtr = git_ptr<git_commit, git_commit_free>;
using ReferencePtr = git_ptr<git_reference, git_reference_free>;
using SignaturePtr = git_ptr<git_signature, git_signature_free>;
using IndexPtr = git_ptr<git_index, git_index_free>;
using ConfigPtr = git_ptr<git_config, git_config_free>;
using StatusListPtr = git_ptr<git_status_list, git_status_list_free>;
using RevwalkPtr = git_ptr<git_revwalk, git_revwalk_free>;
using TreePtr = git_ptr<git_tree, git_tree_free>;
using DiffPtr = git_ptr<git_diff, git_diff_free>;
using ReferenceIteratorPtr = git_ptr<git_reference_iterator, git_reference_iterator_free>;
using ObjectPtr = git_ptr<git_object, git_object_free>;
using BranchIteratorPtr = git_ptr<git_branch_iterator, git_branch_iterator_free>;
using RemotePtr = git_ptr<git_remote, git_remote_free>;
using BufPtr = git_ptr<git_buf, git_buf_dispose>;
using ReflogPtr = git_ptr<git_reflog, git_reflog_free>;
using IndexConflictIteratorPtr = git_ptr<git_index_conflict_iterator, git_index_conflict_iterator_free>;

/// Status entry count. Note: libgit2 1.8 did NOT rename
/// git_status_list_entrycount (the new-style accessor never shipped),
/// so this is the only name to use on both 1.7 and 1.9.
inline std::size_t status_entry_count(git_status_list* list)
{
	return git_status_list_entrycount(list);
}

/// Formats the last libgit2 error into an Error value. Named
/// make_git_error() because a function called git_error would shadow
/// the libgit2 git_error type inside this namespace.
inline Error make_git_error(const std::string& context, int code)
{
	const git_error* last = git_error_last();
	std::string message = context;
	if (last && last->message)
	{
		if (!message.empty())
			message += ": ";
		message += last->message;
	}
	return Error::git(std::move(message), code);
}

inline std::string oid_to_str(const git_oid* oid)
{
	char hex[GIT_OID_SHA1_HEXSIZE + 1] = {};
	git_oid_tostr(hex, sizeof(hex), oid);
	return hex;
}

// --- libgit2 1.9 compatibility -------------------------------------------
// libgit2 1.9 renamed the remaining `oid` fields/parameters to `id`
// (reflog entry accessors, index entry struct). The old spellings only
// exist as deprecated declarations there (which would trip -Wall);
// older versions only have the old ones. Pick per version so the port
// builds warning-free from libgit2 1.3 (Ubuntu 22.04) through 1.9+.
#if LIBGIT2_VER_MAJOR > 1 || (LIBGIT2_VER_MAJOR == 1 && LIBGIT2_VER_MINOR >= 9)
inline const git_oid* reflog_entry_old_id(const git_reflog_entry* entry) { return git_reflog_entry_id_old(entry); }
inline const git_oid* reflog_entry_new_id(const git_reflog_entry* entry) { return git_reflog_entry_id_new(entry); }
inline const git_oid* index_entry_id(const git_index_entry* entry) { return &entry->id; }
#else
inline const git_oid* reflog_entry_old_id(const git_reflog_entry* entry) { return git_reflog_entry_oid_old(entry); }
inline const git_oid* reflog_entry_new_id(const git_reflog_entry* entry) { return git_reflog_entry_oid_new(entry); }
inline const git_oid* index_entry_id(const git_index_entry* entry) { return &entry->oid; }
#endif

} // namespace tgitcore::detail
