// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Repository creation, access and worktree discovery, ported from upstream
// src/Git/GitAdminDir.cpp (POSIX paths) plus libgit2 repository handling.

#include "tgitcore/repo.hpp"

#include "libgit2.hpp"
#include "tgitcore/process.hpp"
#include "utils.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <utility>
#include <vector>

namespace tgitcore
{

namespace
{

constexpr std::string_view GITDIR_PREFIX = "gitdir: ";

bool path_exists(const std::string& path)
{
	struct stat st{};
	return stat(path.c_str(), &st) == 0;
}

bool is_directory(const std::string& path)
{
	struct stat st{};
	return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::string with_trailing_slash(std::string path)
{
	if (!path.empty() && path.back() != '/')
		path += '/';
	return path;
}

std::string parent_dir(const std::string& path)
{
	// caller passes normalized absolute paths without trailing slash
	std::size_t pos = path.rfind('/');
	if (pos == std::string::npos || pos == 0)
		return {};
	return path.substr(0, pos);
}

} // namespace

Repository::Repository(git_repository* repo)
	: m_repo(repo)
{
}

Repository::~Repository()
{
	if (m_repo)
		git_repository_free(m_repo);
}

Repository::Repository(Repository&& other) noexcept
	: m_repo(other.m_repo)
{
	other.m_repo = nullptr;
}

Repository& Repository::operator=(Repository&& other) noexcept
{
	if (this != &other)
	{
		if (m_repo)
			git_repository_free(m_repo);
		m_repo = other.m_repo;
		other.m_repo = nullptr;
	}
	return *this;
}

std::string Repository::workdir() const
{
	if (!m_repo)
		return {};
	const char* workdir = git_repository_workdir(m_repo);
	return workdir ? workdir : "";
}

std::string Repository::gitdir() const
{
	if (!m_repo)
		return {};
	const char* gitdir = git_repository_path(m_repo);
	return gitdir ? gitdir : "";
}

bool Repository::is_bare() const
{
	if (!m_repo)
		return false;
	return git_repository_is_bare(m_repo) == 1;
}

bool Repository::head_detached() const
{
	if (!m_repo)
		return false;
	return git_repository_head_detached(m_repo) == 1;
}

bool Repository::head_unborn() const
{
	if (!m_repo)
		return false;
	return git_repository_head_unborn(m_repo) == 1;
}

Result<Repository> Repository::open(const std::string& path)
{
	detail::ensure_libgit2();

	std::string start = path;
	if (start.empty())
		start = ".";
	if (!start.empty() && start.back() == '/' && start.size() > 1)
		start.pop_back();

	// Direct hit first: the path itself is a git dir, worktree root or bare repo.
	{
		git_repository* direct_raw = nullptr;
		const int rc = git_repository_open_ext(&direct_raw, start.c_str(), GIT_REPOSITORY_OPEN_NO_SEARCH, nullptr);
		if (rc == 0 && direct_raw)
			return Repository{direct_raw};
		git_repository_free(direct_raw); // defensive; rc != 0 leaves it untouched
	}

	// Worktree discovery (like `git rev-parse --show-toplevel`).
	git_buf discovered{};
	const int rc = git_repository_discover(&discovered, start.c_str(), 0, nullptr);
	if (rc != 0)
	{
		git_buf_dispose(&discovered);
		return Error::notFound("no git repository found at or above '" + path + "'", rc);
	}
	const std::string gitdir = discovered.ptr ? discovered.ptr : "";
	git_buf_dispose(&discovered);

	git_repository* opened_raw = nullptr;
	const int open_rc = git_repository_open(&opened_raw, gitdir.c_str());
	if (open_rc != 0)
		return detail::make_git_error("git_repository_open", open_rc);
	return Repository{opened_raw};
}

namespace repo
{

Result<Repository> init(const std::string& path, const InitOptions& options)
{
	if (path.empty())
		return Error::invalidArgument("repository path must not be empty");
	detail::ensure_libgit2();

	std::string initial_head;
	if (!options.initial_branch.empty())
	{
		if (options.initial_branch.front() == '-'
			|| (options.initial_branch.rfind("refs/", 0) == 0
				&& options.initial_branch.rfind("refs/heads/", 0) != 0))
			return Error::invalidArgument("invalid initial branch '" + options.initial_branch + "'");
		initial_head = options.initial_branch;
		if (initial_head.rfind("refs/", 0) != 0)
			initial_head = "refs/heads/" + initial_head;

		std::vector<char> normalized(initial_head.size() + 1, '\0');
		const int valid = git_reference_normalize_name(normalized.data(), normalized.size(),
			initial_head.c_str(), GIT_REF_FORMAT_ALLOW_ONELEVEL);
		if (valid != 0)
			return Error::invalidArgument("invalid initial branch '" + options.initial_branch + "'");
		initial_head = normalized.data();
	}

	git_repository_init_options init_options = GIT_REPOSITORY_INIT_OPTIONS_INIT;
	init_options.flags = GIT_REPOSITORY_INIT_MKPATH;
	if (options.bare)
		init_options.flags |= GIT_REPOSITORY_INIT_BARE;
	if (!initial_head.empty())
		init_options.initial_head = initial_head.c_str();

	git_repository* raw = nullptr;
	const int rc = git_repository_init_ext(&raw, path.c_str(), &init_options);
	if (rc != 0 || !raw)
	{
		git_repository_free(raw);
		return detail::make_git_error("git_repository_init_ext(" + path + ")", rc);
	}
	return Repository{raw};
}

Result<std::string> find_root(const std::string& start_path)
{
	detail::ensure_libgit2();
	std::string start = start_path.empty() ? "." : start_path;
	git_buf discovered{};
	const int rc = git_repository_discover(&discovered, start.c_str(), 0, nullptr);
	if (rc != 0)
	{
		git_buf_dispose(&discovered);
		return Error::notFound("no git repository found at or above '" + start_path + "'", rc);
	}
	const std::string gitdir = discovered.ptr ? discovered.ptr : "";
	git_buf_dispose(&discovered);

	// discovered points at the admin dir; open it to get the worktree root
	// (which differs for linked worktrees) or the bare repo dir itself.
	git_repository* opened_raw = nullptr;
	const int open_rc = git_repository_open(&opened_raw, gitdir.c_str());
	if (open_rc != 0)
		return detail::make_git_error("git_repository_open", open_rc);
	detail::RepositoryPtr repo{opened_raw};

	const char* workdir = git_repository_workdir(repo.get());
	if (workdir && *workdir)
	{
		std::string root = workdir;
		if (!root.empty() && root.back() == '/')
			root.pop_back();
		return root;
	}
	std::string root = gitdir;
	if (!root.empty() && root.back() == '/')
		root.pop_back();
	return root;
}

Result<std::string> find_root_via_cli(const std::string& start_path)
{
	ProcessResult proc = run_process(git_binary_name(), {"rev-parse", "--show-toplevel"}, start_path.empty() ? "." : start_path);
	if (proc.exit_code != 0)
		return Error::process("git rev-parse --show-toplevel failed: " + proc.err, proc.exit_code);
	std::string root = detail::trim(proc.out);
	if (root.empty())
		return Error::process("git rev-parse --show-toplevel returned no path", proc.exit_code);
	return root;
}

bool is_admin_dir_path(const std::string& path)
{
	// Search for "/.git/" in the middle or "/.git" at the end.
	std::size_t pos = path.find("/.git");
	while (pos != std::string::npos)
	{
		const std::size_t after = pos + 5;
		if (after == path.size() || path[after] == '/')
			return true;
		pos = path.find("/.git", pos + 1);
	}
	return false;
}

bool is_bare_repo(const std::string& path)
{
	if (path.empty())
		return false;

	if (is_admin_dir_path(path))
		return false;

	if (!path_exists(path + "/HEAD") || !path_exists(path + "/config"))
		return false;

	if (!path_exists(path + "/objects") || !path_exists(path + "/refs"))
		return false;

	if (!is_directory(path + "/refs/heads")) // a file when reftable-format is used
		return false;

	return true;
}

Result<std::string> read_git_link(const std::string& dot_git_file_path)
{
	std::ifstream file{dot_git_file_path, std::ios::binary};
	if (!file)
		return Error::io("cannot open '" + dot_git_file_path + "'");

	std::string content{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
	if (!detail::starts_with(content, GITDIR_PREFIX))
		return Error::notFound("'" + dot_git_file_path + "' is not a gitlink file");

	std::string git_path = detail::trim_right(std::string_view{content}.substr(GITDIR_PREFIX.size()));
	if (git_path.empty())
		return Error::notFound("'" + dot_git_file_path + "' has an empty gitdir");

	// POSIX: absolute paths are used as-is; relative paths are resolved
	// against the directory containing the .git file.
	if (git_path.front() == '/')
		return git_path;

	std::string base = dot_git_file_path;
	std::size_t slash = base.rfind('/');
	if (slash != std::string::npos)
		base = base.substr(0, slash);
	else
		base = ".";
	return with_trailing_slash(base) + git_path;
}

bool has_admin_dir(const std::string& path, std::string* project_top_dir)
{
	if (path.empty())
		return false;

	std::string dir_name = path;
	if (!is_directory(dir_name))
	{
		// for files use the containing directory
		std::size_t slash = dir_name.rfind('/');
		if (slash == std::string::npos || slash == 0)
			return false;
		dir_name = dir_name.substr(0, slash);
	}

	// anything inside a .git dir is not a working copy file (cf. upstream)
	if (is_admin_dir_path(dir_name))
		return false;

	for (;;)
	{
		const std::string dot_git = dir_name + "/.git";
		if (path_exists(dot_git))
		{
			// Validate that this looks like a real repository, mirroring
			// GitAdminDir::HasAdminDir (HEAD, config, objects, refs).
			std::string admin_dir;
			if (is_directory(dot_git))
			{
				admin_dir = with_trailing_slash(dot_git);
			}
			else
			{
				Result<std::string> linked = read_git_link(dot_git);
				if (!linked)
					return false;
				admin_dir = with_trailing_slash(linked.value());
			}

			if (!path_exists(admin_dir + "HEAD") || !path_exists(admin_dir + "config"))
				return false;
			if (!path_exists(admin_dir + "objects") || !path_exists(admin_dir + "refs"))
				return false;
			// ".git/refs/heads" is a file when the reftable format is used;
			// upstream (GitAdminDir::HasAdminDir) only accepts a directory
			if (!is_directory(admin_dir + "refs/heads"))
				return false;

			if (project_top_dir)
				*project_top_dir = dir_name;
			return true;
		}

		// a bare repo nested inside a regular worktree is not an admin dir
		if (is_bare_repo(dir_name))
			return false;

		if (dir_name == "/" || dir_name.size() <= 1)
			break;
		dir_name = parent_dir(dir_name);
		if (dir_name.empty())
			break;
	}

	return false;
}

Result<std::string> admin_dir_path(const std::string& project_top_dir, bool* is_worktree)
{
	if (is_worktree)
		*is_worktree = false;

	if (is_bare_repo(project_top_dir))
		return with_trailing_slash(project_top_dir);

	const std::string dot_git = with_trailing_slash(project_top_dir) + ".git";
	std::string worktree_admin_dir;
	if (is_directory(dot_git))
	{
		worktree_admin_dir = with_trailing_slash(dot_git);
	}
	else if (path_exists(dot_git))
	{
		Result<std::string> linked = read_git_link(dot_git);
		if (!linked)
			return linked.error();
		worktree_admin_dir = with_trailing_slash(linked.value());
	}
	else
	{
		return Error::notFound("no admin dir found for '" + project_top_dir + "'");
	}

	// Linked worktrees share their git dir with the main worktree via
	// the "commondir" file (cf. GitAdminDir::GetAdminDirPath).
	const std::string common_dir_file = worktree_admin_dir + "commondir";
	if (!path_exists(common_dir_file))
		return worktree_admin_dir;

	std::ifstream file{common_dir_file, std::ios::binary};
	if (!file)
		return Error::io("cannot open '" + common_dir_file + "'");
	std::string common_dir{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
	common_dir = detail::trim_right(common_dir);
	if (common_dir.empty())
		return worktree_admin_dir;

	if (is_worktree)
		*is_worktree = true;

	// normalize "../.." segments (upstream uses PathCanonicalize)
	std::string resolved;
	if (!common_dir.empty() && common_dir.front() == '/')
		resolved = common_dir;
	else
		resolved = worktree_admin_dir + common_dir;
	return with_trailing_slash(std::filesystem::path{resolved}.lexically_normal().string());
}

bool is_worktree_or_bare_repo(const std::string& path)
{
	return has_admin_dir(path) || is_bare_repo(path);
}

} // namespace repo

} // namespace tgitcore
