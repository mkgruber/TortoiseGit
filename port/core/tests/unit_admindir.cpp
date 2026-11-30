// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the admin-dir helpers (ported from src/Git/GitAdminDir.cpp)
// using synthetic directory structures.

#include "helpers.hpp"

#include "tgitcore/repo.hpp"

#include <filesystem>
#include <fstream>

using namespace tgitcore;
using namespace tgittest;

namespace
{

void touch(const std::filesystem::path& path)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream file{path, std::ios::binary};
	file << "x";
}

void make_dir(const std::filesystem::path& path)
{
	std::filesystem::create_directories(path);
}

/// Creates the minimal file structure of a valid repository admin dir.
void make_gitdir(const std::filesystem::path& gitdir)
{
	make_dir(gitdir);
	touch(gitdir / "HEAD");
	touch(gitdir / "config");
	make_dir(gitdir / "objects");
	make_dir(gitdir / "refs");
	make_dir(gitdir / "refs" / "heads");
}

} // namespace

TEST_CASE("admin dir path detection", "[unit][repo]")
{
	CHECK(repo::is_admin_dir_path("/home/user/repo/.git"));
	CHECK(repo::is_admin_dir_path("/home/user/repo/.git/objects"));
	CHECK(repo::is_admin_dir_path("/home/user/repo/.git/refs/heads/master"));
	CHECK_FALSE(repo::is_admin_dir_path("/home/user/repo"));
	CHECK_FALSE(repo::is_admin_dir_path("/home/user/repo/.gitignore"));
	CHECK_FALSE(repo::is_admin_dir_path("/home/user/repo/.gitattributes"));
	CHECK_FALSE(repo::is_admin_dir_path(""));
}

TEST_CASE("bare repo detection", "[unit][repo]")
{
	TempDir dir;
	const std::string bare = dir.str() + "/bare.git";
	make_dir(bare);
	touch(bare + "/HEAD");
	touch(bare + "/config");
	make_dir(bare + "/objects");
	make_dir(bare + "/refs");
	make_dir(bare + "/refs/heads");
	CHECK(repo::is_bare_repo(bare));

	SECTION("missing HEAD is not a bare repo")
	{
		std::filesystem::remove(bare + "/HEAD");
		CHECK_FALSE(repo::is_bare_repo(bare));
	}

	SECTION("missing refs/heads is not a bare repo (reftable format rejected, like upstream)")
	{
		std::filesystem::remove_all(bare + "/refs/heads");
		touch(bare + "/refs/heads"); // a file when the reftable format is used
		// upstream GitAdminDir::IsBareRepo returns false in this case, and
		// so does the port (only a directory is accepted)
		CHECK_FALSE(repo::is_bare_repo(bare));
	}

	SECTION("a regular directory is not a bare repo")
	{
		CHECK_FALSE(repo::is_bare_repo(dir.str()));
	}
}

TEST_CASE("has_admin_dir walks up and validates the admin dir", "[unit][repo]")
{
	TempDir dir;
	const std::string top = dir.str() + "/work";
	make_dir(top);
	make_gitdir(top + "/.git");

	SECTION("worktree root and nested paths are detected")
	{
		std::string project_top;
		CHECK(repo::has_admin_dir(top, &project_top));
		CHECK(project_top == top);

		make_dir(top + "/sub/deep");
		touch(top + "/sub/deep/file.txt");
		CHECK(repo::has_admin_dir(top + "/sub/deep/file.txt"));
	}

	SECTION("incomplete admin dir is rejected")
	{
		std::filesystem::remove(top + "/.git/HEAD");
		CHECK_FALSE(repo::has_admin_dir(top));
	}

	SECTION("paths inside the admin dir are rejected")
	{
		CHECK_FALSE(repo::has_admin_dir(top + "/.git/objects"));
	}

	SECTION("non-repository directories are rejected")
	{
		const std::string other = dir.str() + "/other";
		make_dir(other);
		touch(other + "/plain.txt");
		CHECK_FALSE(repo::has_admin_dir(other + "/plain.txt"));
	}

	SECTION("is_worktree_or_bare_repo")
	{
		CHECK(repo::is_worktree_or_bare_repo(top));
		CHECK_FALSE(repo::is_worktree_or_bare_repo(dir.str() + "/nothing"));
	}
}

TEST_CASE("read_git_link resolves gitlink files", "[unit][repo]")
{
	TempDir dir;
	const std::string worktree = dir.str() + "/wt";
	make_dir(worktree);

	SECTION("relative gitdir")
	{
		{
			std::ofstream file{worktree + "/.git", std::ios::binary};
			file << "gitdir: ../main/.git\n";
		}
		Result<std::string> linked = repo::read_git_link(worktree + "/.git");
		REQUIRE(linked);
		CHECK(linked.value() == worktree + "/../main/.git");
	}

	SECTION("absolute gitdir")
	{
		{
			std::ofstream file{worktree + "/.git", std::ios::binary};
			file << "gitdir: /some/where/repo.git";
		}
		Result<std::string> linked = repo::read_git_link(worktree + "/.git");
		REQUIRE(linked);
		CHECK(linked.value() == "/some/where/repo.git");
	}

	SECTION("not a gitlink")
	{
		{
			std::ofstream file{worktree + "/.git", std::ios::binary};
			file << "random content";
		}
		CHECK_FALSE(repo::read_git_link(worktree + "/.git"));
	}

	SECTION("missing file")
	{
		CHECK_FALSE(repo::read_git_link(worktree + "/.missing"));
	}
}

TEST_CASE("admin_dir_path: plain .git directory", "[unit][repo]")
{
	TempDir dir;
	const std::string top = dir.str() + "/work";
	make_dir(top);
	make_gitdir(top + "/.git");

	bool is_worktree = true;
	Result<std::string> admin = repo::admin_dir_path(top, &is_worktree);
	REQUIRE(admin);
	CHECK(admin.value() == top + "/.git/");
	CHECK_FALSE(is_worktree);
}

TEST_CASE("admin_dir_path: gitlink .git file", "[unit][repo]")
{
	TempDir dir;
	const std::string top = dir.str() + "/work";
	const std::string main_git = dir.str() + "/main/.git";
	make_dir(top);
	make_gitdir(main_git);
	{
		std::ofstream file{top + "/.git", std::ios::binary};
		file << "gitdir: " << main_git << "\n";
	}

	Result<std::string> admin = repo::admin_dir_path(top);
	REQUIRE(admin);
	CHECK(admin.value() == main_git + "/");
}

TEST_CASE("admin_dir_path: linked worktree via commondir", "[unit][repo]")
{
	TempDir dir;
	const std::string main_git = dir.str() + "/main/.git";
	const std::string worktree = dir.str() + "/wt";
	make_gitdir(main_git);

	// the worktree's admin dir (a subdirectory of the main admin dir)
	const std::string wt_git = main_git + "/worktrees/wt";
	make_dir(wt_git);
	touch(wt_git + "/HEAD");
	touch(wt_git + "/gitdir");
	touch(wt_git + "/commondir");
	{
		std::ofstream file{wt_git + "/commondir", std::ios::binary};
		file << "../..\n"; // relative to the worktree admin dir
	}

	make_dir(worktree);
	{
		std::ofstream file{worktree + "/.git", std::ios::binary};
		file << "gitdir: " << wt_git << "\n";
	}

	bool is_worktree = false;
	Result<std::string> admin = repo::admin_dir_path(worktree, &is_worktree);
	REQUIRE(admin);
	CHECK(is_worktree);
	// commondir "../.." from .git/worktrees/wt resolves to .git/
	CHECK(admin.value() == main_git + "/");
}

TEST_CASE("admin_dir_path: bare repo is its own admin dir", "[unit][repo]")
{
	TempDir dir;
	const std::string bare = dir.str() + "/bare.git";
	make_dir(bare);
	touch(bare + "/HEAD");
	touch(bare + "/config");
	make_dir(bare + "/objects");
	make_dir(bare + "/refs");
	make_dir(bare + "/refs/heads");

	Result<std::string> admin = repo::admin_dir_path(bare);
	REQUIRE(admin);
	CHECK(admin.value() == bare + "/");
}

TEST_CASE("admin_dir_path: no admin dir yields an error", "[unit][repo]")
{
	TempDir dir;
	const std::string top = dir.str() + "/plain";
	make_dir(top);
	CHECK_FALSE(repo::admin_dir_path(top));
}
