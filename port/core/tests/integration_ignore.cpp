// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: ignore patterns (.gitignore, info/exclude) and
// check-ignore queries.

#include "helpers.hpp"

#include "tgitcore/ignore.hpp"
#include "tgitcore/status.hpp"

#include <algorithm>
#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("ignore: patterns in the worktree .gitignore", "[integration][ignore]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});
	repo.write_file("build_artifact.log", "x\n");
	REQUIRE(status(repo.repo()).value().size() == 1);

	// add, list, effective check (the new .gitignore itself shows up as
	// untracked until committed — the artifact must be gone from status)
	REQUIRE(add_ignore_pattern(repo.repo(), "*.log"));
	{
		Result<std::vector<FileStatusEntry>> after = status(repo.repo());
		REQUIRE(after);
		bool artifact_listed = false;
		for (const FileStatusEntry& entry : after.value())
			if (entry.path == "build_artifact.log")
				artifact_listed = true;
		CHECK_FALSE(artifact_listed);
	}
	CHECK(is_ignored(repo.repo(), "build_artifact.log").value());
	CHECK(ignore_file_path(repo.repo(), IgnoreLocation::WorktreeGitignore)
	      == repo.workdir_path() + "/.gitignore");

	auto patterns = list_ignore_patterns(repo.repo()).value();
	REQUIRE(patterns.size() == 1);
	CHECK(patterns[0] == "*.log");

	// check-ignore: only ignored paths are reported, with the rule source
	auto ignored = check_ignore(repo.repo(), {"build_artifact.log", "a.txt"}).value();
	REQUIRE(ignored.size() == 1);
	CHECK(ignored[0].path == "build_artifact.log");
	CHECK(ignored[0].source.find(".gitignore") != std::string::npos);
	CHECK(ignored[0].line == 1);
	CHECK(ignored[0].pattern == "*.log");

	// tracked files are never ignored
	CHECK_FALSE(is_ignored(repo.repo(), "a.txt").value());

	// remove brings the file back
	Result<bool> removed = remove_ignore_pattern(repo.repo(), "*.log");
	REQUIRE(removed);
	CHECK(removed.value());
	{
		Result<std::vector<FileStatusEntry>> after = status(repo.repo());
		REQUIRE(after);
		bool artifact_listed = false;
		for (const FileStatusEntry& entry : after.value())
			if (entry.path == "build_artifact.log")
				artifact_listed = true;
		CHECK(artifact_listed);
	}
	CHECK(list_ignore_patterns(repo.repo()).value().empty());

	// removing a pattern that is not present reports false
	Result<bool> removed_again = remove_ignore_pattern(repo.repo(), "*.log");
	REQUIRE(removed_again);
	CHECK_FALSE(removed_again.value());
}

TEST_CASE("ignore: .git/info/exclude stays repository-local", "[integration][ignore]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});
	repo.write_file("secret.log", "x\n");

	REQUIRE(add_ignore_pattern(repo.repo(), "*.log", IgnoreLocation::RepoExclude));
	CHECK(is_ignored(repo.repo(), "secret.log").value());
	CHECK_FALSE(repo.file_exists(".gitignore"));
	CHECK(ignore_file_path(repo.repo(), IgnoreLocation::RepoExclude).find("info/exclude") != std::string::npos);

	// the stock info/exclude carries comment lines; ours is appended last
	auto patterns = list_ignore_patterns(repo.repo(), IgnoreLocation::RepoExclude).value();
	REQUIRE(!patterns.empty());
	CHECK(patterns.back() == "*.log");
	CHECK(std::find(patterns.begin(), patterns.end(), "*.log") != patterns.end());
	// the worktree .gitignore list stays empty
	CHECK(list_ignore_patterns(repo.repo(), IgnoreLocation::WorktreeGitignore).value().empty());

	REQUIRE(remove_ignore_pattern(repo.repo(), "*.log", IgnoreLocation::RepoExclude).value());
	auto after = list_ignore_patterns(repo.repo(), IgnoreLocation::RepoExclude).value();
	CHECK(std::find(after.begin(), after.end(), "*.log") == after.end());
	CHECK_FALSE(is_ignored(repo.repo(), "secret.log").value());
}

TEST_CASE("ignore: multi-line files keep their content", "[integration][ignore]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});

	// build a file with comments and several patterns
	REQUIRE(add_ignore_pattern(repo.repo(), "# generated"));
	REQUIRE(add_ignore_pattern(repo.repo(), "*.log"));
	REQUIRE(add_ignore_pattern(repo.repo(), "build/"));
	CHECK(list_ignore_patterns(repo.repo()).value().size() == 3);

	// removing the middle line keeps the others (and comments) intact
	REQUIRE(remove_ignore_pattern(repo.repo(), "*.log").value());
	auto patterns = list_ignore_patterns(repo.repo()).value();
	REQUIRE(patterns.size() == 2);
	CHECK(patterns[0] == "# generated");
	CHECK(patterns[1] == "build/");

	// still effective after the edit
	REQUIRE(add_ignore_pattern(repo.repo(), "*.log"));
	CHECK(is_ignored(repo.repo(), "anything.log").value());

	// removing a pattern that is not a line of the file changes nothing
	CHECK_FALSE(remove_ignore_pattern(repo.repo(), "*.lo").value());
	CHECK(is_ignored(repo.repo(), "anything.log").value()); // *.log still there
}
