// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: repository open/discovery against real repositories.

#include "helpers.hpp"

#include "tgitcore/repo.hpp"

#include <filesystem>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("repository open: worktree, subdirectory and git dir", "[integration][repo]")
{
	TestRepo repo;
	REQUIRE(repo.repo().valid());

	CHECK(repo.repo().workdir() == repo.workdir());
	CHECK(repo.repo().workdir().back() == '/');
	CHECK(repo.repo().gitdir() == repo.workdir_path() + "/.git/");
	CHECK_FALSE(repo.repo().is_bare());

	SECTION("open from a subdirectory")
	{
		std::filesystem::create_directories(repo.workdir_path() + "/a/b");
		Result<Repository> sub = Repository::open(repo.workdir_path() + "/a/b");
		REQUIRE(sub);
		CHECK(sub.value().workdir() == repo.workdir());
	}

	SECTION("open the admin dir directly")
	{
		Result<Repository> gitdir = Repository::open(repo.workdir_path() + "/.git");
		REQUIRE(gitdir);
		CHECK(gitdir.value().workdir() == repo.workdir());
	}

	SECTION("open from a file inside the worktree")
	{
		repo.write_file("file.txt", "content");
		Result<Repository> from_file = Repository::open(repo.workdir_path() + "/file.txt");
		REQUIRE(from_file);
		CHECK(from_file.value().workdir() == repo.workdir());
	}
}

TEST_CASE("repository open: unborn HEAD on fresh repos", "[integration][repo]")
{
	TestRepo repo;
	CHECK(repo.repo().head_unborn());
	CHECK_FALSE(repo.repo().head_detached());

	repo.commit("first", {{"a.txt", "a\n"}});
	CHECK_FALSE(repo.repo().head_unborn());
	CHECK_FALSE(repo.repo().head_detached());
}

TEST_CASE("repository open: errors", "[integration][repo]")
{
	TempDir dir; // no repository here
	Result<Repository> none = Repository::open(dir.str());
	CHECK_FALSE(none);
	CHECK(none.error().kind == ErrorKind::NotFound);

	Repository invalid;
	CHECK_FALSE(invalid.valid());
	Result<std::vector<FileStatusEntry>> st = status(invalid);
	CHECK_FALSE(st);
	CHECK(st.error().kind == ErrorKind::UsageError);
}

TEST_CASE("find_root mirrors rev-parse --show-toplevel", "[integration][repo]")
{
	TestRepo repo;

	SECTION("from the worktree root")
	{
		Result<std::string> root = repo::find_root(repo.workdir_path());
		REQUIRE(root);
		CHECK(root.value() == repo.workdir_path());
	}

	SECTION("from a subdirectory")
	{
		std::filesystem::create_directories(repo.workdir_path() + "/x/y");
		Result<std::string> root = repo::find_root(repo.workdir_path() + "/x/y");
		REQUIRE(root);
		CHECK(root.value() == repo.workdir_path());
	}

	SECTION("CLI implementation agrees")
	{
		std::filesystem::create_directories(repo.workdir_path() + "/deep");
		Result<std::string> libgit2_root = repo::find_root(repo.workdir_path() + "/deep");
		Result<std::string> cli_root = repo::find_root_via_cli(repo.workdir_path() + "/deep");
		REQUIRE(libgit2_root);
		REQUIRE(cli_root);
		CHECK(libgit2_root.value() == cli_root.value());
	}

	SECTION("no repository: error")
	{
		TempDir plain;
		CHECK_FALSE(repo::find_root(plain.str()));
	}
}

TEST_CASE("bare repository open", "[integration][repo]")
{
	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "bare.git");

	Result<Repository> repository = Repository::open(bare);
	REQUIRE(repository);
	CHECK(repository.value().is_bare());
	CHECK(repository.value().workdir().empty());
	CHECK(repository.value().gitdir() == bare + "/");

	// status has nothing to say about a bare repo
	Result<std::vector<FileStatusEntry>> st = status(repository.value());
	CHECK_FALSE(st);

	CHECK(repo::is_bare_repo(bare));
	CHECK(repo::has_admin_dir(bare) == false);
}
