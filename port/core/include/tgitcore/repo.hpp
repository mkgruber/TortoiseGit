// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Repository creation, access and worktree discovery.
//
// The admin-dir helpers port the logic of upstream src/Git/GitAdminDir.cpp
// to POSIX paths: walking up from a path looking for `.git` (directory or
// gitlink file), validating that it looks like a repository (HEAD, config,
// objects, refs present — mirroring GitAdminDir::HasAdminDir), resolving
// the admin dir of linked worktrees (`.git/commondir`, mirroring
// GitAdminDir::GetAdminDirPath) and detecting bare repositories.

#pragma once

#include "error.hpp"

#include <git2.h>

#include <string>

namespace tgitcore
{

/// RAII wrapper around git_repository.
class Repository
{
public:
	/// Opens the repository that contains `path` (worktree discovery, like
	/// `git rev-parse --show-toplevel`; works from any subdirectory). Also
	/// accepts a `.git` directory or a bare repository directory directly.
	static Result<Repository> open(const std::string& path);

	Repository() = default;
	explicit Repository(git_repository* repo);
	~Repository();

	Repository(Repository&& other) noexcept;
	Repository& operator=(Repository&& other) noexcept;
	Repository(const Repository&) = delete;
	Repository& operator=(const Repository&) = delete;

	bool valid() const { return m_repo != nullptr; }
	git_repository* raw() const { return m_repo; }

	/// Absolute path of the working directory, with trailing slash.
	/// Empty for bare repositories.
	std::string workdir() const;
	/// Absolute path of the admin (.git) directory, with trailing slash.
	std::string gitdir() const;
	bool is_bare() const;

	/// True when HEAD does not point to a branch (detached).
	bool head_detached() const;
	/// True when HEAD points to an unborn branch (no commits yet).
	bool head_unborn() const;

	/// Directory to run the git CLI in: the workdir, or the git dir for
	/// bare repositories (git then needs --git-dir semantics, which the
	/// process helpers in sync/stash handle by using run_git from here).
	std::string cli_dir() const { return workdir().empty() ? gitdir() : workdir(); }

private:
	git_repository* m_repo = nullptr;
};

namespace repo
{
	struct InitOptions
	{
		bool bare = false;
		std::string initial_branch;
	};

	Result<Repository> init(const std::string& path, const InitOptions& options = {});

	/// Finds the working tree root for any path inside a worktree
	/// (`git rev-parse --show-toplevel` semantics). Returns a NotFound
	/// error when no enclosing repository exists. The start path does not
	/// have to exist for parent traversal, mirroring git behavior.
	Result<std::string> find_root(const std::string& start_path);

	/// Same as find_root(), but implemented by shelling out to
	/// `git rev-parse --show-toplevel`. Used as a fallback and for
	/// verification; prefer find_root().
	Result<std::string> find_root_via_cli(const std::string& start_path);

	/// True when the given path is (or is inside) a working tree governed
	/// by a `.git` directory or gitlink file. Mirrors GitAdminDir::HasAdminDir,
	/// including the validation that `.git` contains HEAD, config, objects
	/// and refs (refs/heads may be a file with the reftable format).
	bool has_admin_dir(const std::string& path, std::string* project_top_dir = nullptr);

	/// True when the path lies inside an admin directory or is one
	/// ("/.git/" in the middle or "/.git" at the end).
	/// Mirrors GitAdminDir::IsAdminDirPath.
	bool is_admin_dir_path(const std::string& path);

	/// True when the path is a bare repository (has HEAD, config, objects
	/// and refs, but is not inside an admin dir path).
	/// Mirrors GitAdminDir::IsBareRepo.
	bool is_bare_repo(const std::string& path);

	/// Resolves the admin (.git) directory for a working tree root:
	/// regular `.git` directory, gitlink `.git` file ("gitdir: <path>"),
	/// or a linked worktree (`.git/commondir`). Returns the path with a
	/// trailing slash, mirroring GitAdminDir::GetAdminDirPath. Sets
	/// *is_worktree when the admin dir is shared with another worktree.
	Result<std::string> admin_dir_path(const std::string& project_top_dir, bool* is_worktree = nullptr);

	/// Reads a `.git` gitlink file and returns the referenced directory
	/// (absolute). Empty error result when the file is not a gitlink.
	/// Mirrors GitAdminDir::ReadGitLink.
	Result<std::string> read_git_link(const std::string& dot_git_file_path);

	/// True when the path is a worktree root or a bare repository.
	/// Mirrors GitAdminDir::IsWorkingTreeOrBareRepo.
	bool is_worktree_or_bare_repo(const std::string& path);
}

} // namespace tgitcore
