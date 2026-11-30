// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: stash list/push/pop/apply/drop.

#include "helpers.hpp"

#include "tgitcore/stash.hpp"
#include "tgitcore/status.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("stash: push and pop round trip", "[integration][stash]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "original\n"}});
	repo.write_file("a.txt", "modified\n");

	REQUIRE(stash_list(repo.repo()).value().empty());

	Result<ProcessResult> pushed = stash_push(repo.repo(), "my stash message");
	REQUIRE(pushed);

	// the worktree is clean again
	CHECK(status(repo.repo()).value().empty());
	CHECK(repo.read_file("a.txt") == "original\n");

	// one entry, mentioning the message
	auto stashes = stash_list(repo.repo()).value();
	REQUIRE(stashes.size() == 1);
	CHECK(stashes[0].ref == "stash@{0}");
	CHECK(stashes[0].hash.size() == 40);
	CHECK(stashes[0].subject.find("my stash message") != std::string::npos);
	CHECK(stashes[0].date > 0);

	// pop restores the modification and empties the list
	Result<ProcessResult> popped = stash_pop(repo.repo());
	REQUIRE(popped);
	auto entries = status(repo.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "a.txt");
	CHECK(repo.read_file("a.txt") == "modified\n");
	CHECK(stash_list(repo.repo()).value().empty());
}

TEST_CASE("stash: apply keeps the stash, drop removes it", "[integration][stash]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "original\n"}});
	repo.write_file("a.txt", "modified\n");
	REQUIRE(stash_push(repo.repo()));

	Result<ProcessResult> applied = stash_apply(repo.repo());
	REQUIRE(applied);
	CHECK(repo.read_file("a.txt") == "modified\n");
	REQUIRE(stash_list(repo.repo()).value().size() == 1); // still there

	Result<ProcessResult> dropped = stash_drop(repo.repo());
	REQUIRE(dropped);
	CHECK(stash_list(repo.repo()).value().empty());
}

TEST_CASE("stash: keep-index preserves staged changes", "[integration][stash]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "original\n"}});
	repo.write_file("b.txt", "new file\n");
	REQUIRE(stage(repo.repo(), {"b.txt"}));

	Result<ProcessResult> pushed = stash_push(repo.repo(), "keep staged", true);
	REQUIRE(pushed);

	// b.txt is still staged after stashing with --keep-index
	auto entries = status(repo.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "b.txt");
	CHECK(entries[0].staged());
	CHECK(entries[0].x == 'A');

	REQUIRE(stash_list(repo.repo()).value().size() == 1);
	REQUIRE(stash_drop(repo.repo()));
}

TEST_CASE("stash: push only the given paths", "[integration][stash]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "a\n"}, {"b.txt", "b\n"}});
	repo.write_file("a.txt", "changed\n");
	repo.write_file("b.txt", "changed\n");

	Result<ProcessResult> pushed = stash_push(repo.repo(), "", false, {"a.txt"});
	REQUIRE(pushed);

	CHECK(repo.read_file("a.txt") == "a\n"); // restored
	CHECK(repo.read_file("b.txt") == "changed\n"); // untouched, unstaged modification stays

	REQUIRE(stash_list(repo.repo()).value().size() == 1);
	REQUIRE(stash_drop(repo.repo()));
}

TEST_CASE("stash: pop of a specific entry", "[integration][stash]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "original\n"}});
	repo.write_file("a.txt", "first change\n");
	REQUIRE(stash_push(repo.repo(), "first"));
	repo.write_file("a.txt", "second change\n");
	REQUIRE(stash_push(repo.repo(), "second"));

	auto stashes = stash_list(repo.repo()).value();
	REQUIRE(stashes.size() == 2);
	CHECK(stashes[0].subject.find("second") != std::string::npos);

	// drop the newest, then pop the (now) newest again
	REQUIRE(stash_drop(repo.repo(), "stash@{0}"));
	Result<ProcessResult> popped = stash_pop(repo.repo(), "stash@{0}");
	REQUIRE(popped);
	CHECK(repo.read_file("a.txt") == "first change\n");
	CHECK(stash_list(repo.repo()).value().empty());
}

TEST_CASE("stash: nothing to stash is not an error, creates no entry", "[integration][stash]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "original\n"}});

	// `git stash push` exits 0 when there is nothing to save (git behavior)
	Result<ProcessResult> pushed = stash_push(repo.repo());
	REQUIRE(pushed);
	CHECK(pushed.value().exit_code == 0);
	CHECK(stash_list(repo.repo()).value().empty());
}
