// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: diff text, numstat statistics, binary and rename cases.

#include "helpers.hpp"

#include "tgitcore/commit.hpp"
#include "tgitcore/diff.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("diff: unstaged text diff", "[integration][diff]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\ntwo\nthree\n"}});

	Result<std::string> empty = diff_text(repo.repo(), false, {});
	REQUIRE(empty);
	CHECK(empty.value().empty()); // clean worktree: no diff

	repo.write_file("a.txt", "one\nTWO\nthree\n");
	Result<std::string> diff = diff_text(repo.repo(), false, {});
	REQUIRE(diff);
	CHECK(diff.value().find("a.txt") != std::string::npos);
	CHECK(diff.value().find("-two") != std::string::npos);
	CHECK(diff.value().find("+TWO") != std::string::npos);
	CHECK(diff.value().find("-one") == std::string::npos); // unchanged lines not removed

	// not staged: cached diff is empty
	Result<std::string> cached_empty = diff_text(repo.repo(), true, {});
	REQUIRE(cached_empty);
	CHECK(cached_empty.value().empty());
}

TEST_CASE("diff: staged (cached) text diff", "[integration][diff]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "old\n"}});
	repo.write_file("a.txt", "new\n");
	REQUIRE(stage(repo.repo(), {"a.txt"}));

	Result<std::string> cached = diff_text(repo.repo(), true, {});
	REQUIRE(cached);
	CHECK(cached.value().find("-old") != std::string::npos);
	CHECK(cached.value().find("+new") != std::string::npos);
}

TEST_CASE("diff: path filter", "[integration][diff]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}, {"b.txt", "1\n"}});
	repo.write_file("a.txt", "2\n");
	repo.write_file("b.txt", "2\n");

	Result<std::string> only_b = diff_text(repo.repo(), false, {"b.txt"});
	REQUIRE(only_b);
	CHECK(only_b.value().find("b.txt") != std::string::npos);
	CHECK(only_b.value().find("a.txt") == std::string::npos);
}

TEST_CASE("diff: numstat counts", "[integration][diff]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "line1\nline2\nline3\n"}});
	// line2 modified, line4 added: 2 added, 1 deleted
	repo.write_file("a.txt", "line1\nline2 changed\nline3\nline4\n");

	auto stats = diff_numstat(repo.repo(), false, {}).value();
	REQUIRE(stats.size() == 1);
	CHECK(stats[0].path == "a.txt");
	CHECK(stats[0].added == 2);
	CHECK(stats[0].deleted == 1);
	CHECK_FALSE(stats[0].binary);
}

TEST_CASE("diff: numstat for staged changes", "[integration][diff]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "old\n"}});
	repo.write_file("a.txt", "new\n");
	REQUIRE(stage(repo.repo(), {"a.txt"}));

	auto unstaged = diff_numstat(repo.repo(), false, {}).value();
	CHECK(unstaged.empty());

	auto cached = diff_numstat(repo.repo(), true, {}).value();
	REQUIRE(cached.size() == 1);
	CHECK(cached[0].path == "a.txt");
	CHECK(cached[0].added == 1);
	CHECK(cached[0].deleted == 1);
}

TEST_CASE("diff: binary files are marked", "[integration][diff]")
{
	TestRepo repo;
	std::string binary_content{"\x00\x01\x02\x03\xff\xfe", 6};
	repo.commit("base", {{"a.txt", "text\n"}});

	// untracked files do not appear in git diff: stage the binary file first
	repo.write_file("bin.dat", binary_content);
	REQUIRE(stage(repo.repo(), {"bin.dat"}));

	auto stats = diff_numstat(repo.repo(), true, {}).value();
	REQUIRE(stats.size() == 1);
	CHECK(stats[0].path == "bin.dat");
	CHECK(stats[0].binary);
	CHECK(stats[0].added == -1);
	CHECK(stats[0].deleted == -1);
}

TEST_CASE("diff: staged rename in numstat", "[integration][diff]")
{
	TestRepo repo;
	repo.commit("base", {{"old.txt", "line one\nline two\nline three\n"}});

	repo.run_git_expect_ok({"mv", "old.txt", "new.txt"});

	auto stats = diff_numstat(repo.repo(), true, {}).value();
	REQUIRE(stats.size() == 1);
	CHECK(stats[0].path == "new.txt");
	CHECK(stats[0].orig_path == "old.txt");
}
