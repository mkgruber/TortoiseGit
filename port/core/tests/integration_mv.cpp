// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: rename/move (git mv + untracked move).

#include "helpers.hpp"

#include "tgitcore/mv.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("mv: tracked file moves via git mv", "[integration][mv]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}, {"dir/b.txt", "two\n"}});

	CHECK(path_is_tracked(repo.repo(), "a.txt"));
	CHECK(path_is_tracked(repo.repo(), "dir")); // directory: anything below is tracked
	CHECK(path_is_tracked(repo.repo(), "dir/b.txt"));
	CHECK_FALSE(path_is_tracked(repo.repo(), "nope.txt"));

	Result<ProcessResult> moved = move_path(repo.repo(), "a.txt", "moved.txt");
	REQUIRE(moved);
	CHECK(moved.value().exit_code == 0);
	CHECK(repo.file_exists("moved.txt"));
	CHECK_FALSE(repo.file_exists("a.txt"));

	// the staged rename shows up in git's own porcelain output
	tgitcore::ProcessResult status = repo.run_git_expect_ok({"status", "--porcelain"});
	CHECK(status.out.find("R  a.txt -> moved.txt") != std::string::npos);

	// moving onto an existing tracked file without --force fails
	repo.commit("more", {{"moved.txt", "one\n"}, {"blocker.txt", "x\n"}});
	Result<ProcessResult> blocked = move_path(repo.repo(), "moved.txt", "blocker.txt");
	CHECK_FALSE(blocked);
	CHECK(blocked.error().kind == ErrorKind::ProcessError);

	// with force it succeeds
	Result<ProcessResult> forced = move_path(repo.repo(), "moved.txt", "blocker.txt", true);
	REQUIRE(forced);
	CHECK(repo.file_exists("blocker.txt"));
}

TEST_CASE("mv: directory move keeps the tree intact", "[integration][mv]")
{
	TestRepo repo;
	repo.commit("base", {{"dir/b.txt", "two\n"}, {"dir/sub/c.txt", "three\n"}});

	Result<ProcessResult> moved = move_path(repo.repo(), "dir", "renamed");
	REQUIRE(moved);
	CHECK(repo.file_exists("renamed/b.txt"));
	CHECK(repo.file_exists("renamed/sub/c.txt"));
	CHECK_FALSE(repo.file_exists("dir/b.txt"));

	tgitcore::ProcessResult status = repo.run_git_expect_ok({"status", "--porcelain"});
	CHECK(status.out.find("R  dir/b.txt -> renamed/b.txt") != std::string::npos);
	CHECK(status.out.find("R  dir/sub/c.txt -> renamed/sub/c.txt") != std::string::npos);
}

TEST_CASE("mv: untracked paths move on the filesystem", "[integration][mv]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}});
	repo.write_file("untracked.txt", "hello\n");

	CHECK_FALSE(path_is_tracked(repo.repo(), "untracked.txt"));

	// move_path dispatches to the filesystem move for untracked sources
	Result<ProcessResult> moved = move_path(repo.repo(), "untracked.txt", "sub/renamed.txt");
	REQUIRE(moved);
	CHECK(repo.read_file("sub/renamed.txt") == "hello\n");
	CHECK_FALSE(repo.file_exists("untracked.txt"));

	// the new location shows up as untracked (git collapses fully
	// untracked directories to "dir/"), nothing staged
	tgitcore::ProcessResult status = repo.run_git_expect_ok({"status", "--porcelain"});
	CHECK(status.out.find("?? sub/") != std::string::npos);
	CHECK(status.out.find("R  ") == std::string::npos);

	// the direct helper creates parent directories too
	REQUIRE(move_untracked(repo.repo(), "sub/renamed.txt", "deep/er/place.txt"));
	CHECK(repo.read_file("deep/er/place.txt") == "hello\n");

	// missing sources are NotFound, escapes are rejected
	Result<void> missing = move_untracked(repo.repo(), "ghost.txt", "x.txt");
	CHECK_FALSE(missing);
	CHECK(missing.error().kind == ErrorKind::NotFound);
	Result<void> escape = move_untracked(repo.repo(), "a.txt", "../outside.txt");
	CHECK_FALSE(escape);
	CHECK(escape.error().kind == ErrorKind::InvalidArgument);
}
