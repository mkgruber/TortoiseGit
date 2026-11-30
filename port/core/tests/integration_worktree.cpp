// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: worktree listing (main, linked, detached, bare).

#include "helpers.hpp"

#include "tgitcore/worktree.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("worktree: main and linked worktrees", "[integration][worktree]")
{
	TestRepo repo;
	const std::string hash = repo.commit("base", {{"a.txt", "1\n"}});

	// a repo without linked worktrees lists only the main one
	auto entries = list_worktrees(repo.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == repo.workdir_path());
	CHECK(entries[0].head == hash);
	CHECK(entries[0].branch == "refs/heads/master");
	CHECK_FALSE(entries[0].detached);
	CHECK_FALSE(entries[0].bare);
	CHECK_FALSE(entries[0].locked);

	// a linked worktree on a new branch
	TempDir linked_dir;
	REQUIRE(repo.run_git_expect_ok({"worktree", "add", (linked_dir.path() / "linked").string(), "-b", "topic"}).exit_code == 0);
	entries = list_worktrees(repo.repo()).value();
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].path == repo.workdir_path()); // main first
	CHECK(entries[1].path == (linked_dir.path() / "linked").string());
	CHECK(entries[1].branch == "refs/heads/topic");
	CHECK(entries[1].head == hash);

	// a detached worktree
	TempDir detached_dir;
	REQUIRE(repo.run_git_expect_ok({"worktree", "add", "--detach", (detached_dir.path() / "detached").string()}).exit_code == 0);
	entries = list_worktrees(repo.repo()).value();
	REQUIRE(entries.size() == 3);
	bool saw_detached = false;
	for (const WorktreeEntry& entry : entries)
	{
		if (entry.path == (detached_dir.path() / "detached").string())
		{
			saw_detached = true;
			CHECK(entry.detached);
			CHECK(entry.branch.empty());
			CHECK(entry.head == hash);
		}
		else
		{
			CHECK_FALSE(entry.detached);
		}
	}
	CHECK(saw_detached);
}

TEST_CASE("worktree: bare repositories list a single bare entry", "[integration][worktree]")
{
	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");

	Result<Repository> opened = Repository::open(bare);
	REQUIRE(opened);

	auto entries = list_worktrees(opened.value()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == bare);
	CHECK(entries[0].bare);
	CHECK(entries[0].branch.empty());
	CHECK(entries[0].head.empty());
}

TEST_CASE("worktree: locked worktrees are reported", "[integration][worktree]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});

	TempDir linked_dir;
	const std::string linked = (linked_dir.path() / "linked").string();
	REQUIRE(repo.run_git_expect_ok({"worktree", "add", "--detach", linked}).exit_code == 0);
	REQUIRE(repo.run_git_expect_ok({"worktree", "lock", linked}).exit_code == 0);

	auto entries = list_worktrees(repo.repo()).value();
	REQUIRE(entries.size() == 2);
	CHECK_FALSE(entries[0].locked); // main
	CHECK(entries[1].locked);
}
