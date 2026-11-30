// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: working tree + index status.

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/commit.hpp"
#include "tgitcore/status.hpp"

#include <algorithm>

using namespace tgitcore;
using namespace tgittest;

namespace
{

const FileStatusEntry* find_entry(const std::vector<FileStatusEntry>& entries, const std::string& path)
{
	auto it = std::find_if(entries.begin(), entries.end(), [&](const FileStatusEntry& e) { return e.path == path; });
	return it == entries.end() ? nullptr : &*it;
}

} // namespace

TEST_CASE("status: empty repo shows untracked files", "[integration][status]")
{
	TestRepo repo;
	CHECK(status(repo.repo()).value().empty());

	repo.write_file("untracked.txt", "hello\n");
	auto entries = status(repo.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "untracked.txt");
	CHECK(entries[0].untracked());
}

TEST_CASE("status: untracked directories are recursed", "[integration][status]")
{
	TestRepo repo;
	repo.write_file("dir/sub/file.txt", "deep\n");

	auto entries = status(repo.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "dir/sub/file.txt");
}

TEST_CASE("status: stage, modify and delete transitions", "[integration][status]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}});

	SECTION("unmodified file: no entries")
	{
		CHECK(status(repo.repo()).value().empty());
	}

	SECTION("worktree modification: y=M, not staged")
	{
		repo.write_file("a.txt", "two\n");
		auto entries = status(repo.repo()).value();
		REQUIRE(entries.size() == 1);
		CHECK(entries[0].path == "a.txt");
		CHECK(entries[0].x == ' ');
		CHECK(entries[0].y == 'M');
		CHECK_FALSE(entries[0].staged());
	}

	SECTION("staged modification: x=M")
	{
		repo.write_file("a.txt", "two\n");
		REQUIRE(stage(repo.repo(), {"a.txt"}));
		auto entries = status(repo.repo()).value();
		REQUIRE(entries.size() == 1);
		CHECK(entries[0].x == 'M');
		CHECK(entries[0].y == ' ');
		CHECK(entries[0].staged());
	}

	SECTION("staged and unstaged at once: x=M y=M")
	{
		repo.write_file("a.txt", "two\n");
		REQUIRE(stage(repo.repo(), {"a.txt"}));
		repo.write_file("a.txt", "three\n");
		auto entries = status(repo.repo()).value();
		REQUIRE(entries.size() == 1);
		CHECK(entries[0].x == 'M');
		CHECK(entries[0].y == 'M');
	}

	SECTION("new file staged: x=A")
	{
		repo.write_file("b.txt", "new\n");
		REQUIRE(stage(repo.repo(), {"b.txt"}));
		auto entries = status(repo.repo()).value();
		REQUIRE(entries.size() == 1);
		CHECK(entries[0].path == "b.txt");
		CHECK(entries[0].x == 'A');
	}

	SECTION("staging a deleted file removes it from the index: x=D")
	{
		repo.delete_file("a.txt");
		REQUIRE(stage(repo.repo(), {"a.txt"}));
		auto entries = status(repo.repo()).value();
		REQUIRE(entries.size() == 1);
		CHECK(entries[0].path == "a.txt");
		CHECK(entries[0].x == 'D');
		CHECK(entries[0].y == ' ');
	}

	SECTION("stage with empty path list stages everything")
	{
		repo.write_file("b.txt", "new\n");
		repo.write_file("c.txt", "new\n");
		REQUIRE(stage(repo.repo(), {}));
		auto entries = status(repo.repo()).value();
		REQUIRE(entries.size() == 2);
		CHECK(find_entry(entries, "b.txt") != nullptr);
		CHECK(find_entry(entries, "c.txt") != nullptr);
	}
}

TEST_CASE("status: staged_files lists only staged entries", "[integration][status]")
{
	TestRepo repo;
	repo.write_file("a.txt", "1\n");
	repo.write_file("b.txt", "2\n");
	REQUIRE(stage(repo.repo(), {"a.txt"}));

	auto staged = staged_files(repo.repo()).value();
	REQUIRE(staged.size() == 1);
	CHECK(staged[0].path == "a.txt");
	CHECK(staged[0].x == 'A');
}

TEST_CASE("status: conflicts are reported as unmerged", "[integration][status]")
{
	TestRepo repo;
	repo.commit("base", {{"both.txt", "base\n"}});
	const std::string original_branch = repo.current_branch_name();
	REQUIRE(create_branch(repo.repo(), "feature"));
	REQUIRE(switch_branch(repo.repo(), "feature"));
	repo.commit("feature change", {{"both.txt", "feature\n"}});
	REQUIRE(switch_branch(repo.repo(), original_branch));
	repo.commit("other change", {{"both.txt", "other\n"}});

	tgitcore::ProcessResult merge = tgitcore::run_process(tgitcore::git_binary_name(), {"merge", "feature", "-m", "merge"}, repo.workdir_path());
	REQUIRE(merge.exit_code != 0); // conflict expected

	SECTION("libgit2 status")
	{
		auto entries = status(repo.repo()).value();
		const FileStatusEntry* entry = find_entry(entries, "both.txt");
		REQUIRE(entry != nullptr);
		CHECK(entry->unmerged());
	}

	SECTION("CLI porcelain-v2 parser agrees")
	{
		auto entries = status_via_cli(repo.repo()).value();
		const FileStatusEntry* entry = find_entry(entries, "both.txt");
		REQUIRE(entry != nullptr);
		CHECK(entry->unmerged());
	}

	repo.run_git_expect_ok({"merge", "--abort"});
}

TEST_CASE("status: CLI fallback equals libgit2 result", "[integration][status]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}});
	repo.write_file("a.txt", "two\n");
	repo.write_file("new.txt", "untracked\n");
	repo.write_file("dir/deep.txt", "also untracked\n");
	REQUIRE(stage(repo.repo(), {"a.txt"}));

	auto via_libgit2 = status(repo.repo()).value();
	auto via_cli = status_via_cli(repo.repo()).value();

	REQUIRE(via_libgit2.size() == via_cli.size());
	for (std::size_t i = 0; i < via_libgit2.size(); ++i)
	{
		CHECK(via_libgit2[i].path == via_cli[i].path);
		CHECK(via_libgit2[i].x == via_cli[i].x);
		CHECK(via_libgit2[i].y == via_cli[i].y);
		CHECK(via_libgit2[i].staged() == via_cli[i].staged());
		CHECK(via_libgit2[i].untracked() == via_cli[i].untracked());
	}
}

TEST_CASE("status: rename is visible in the porcelain CLI output", "[integration][status]")
{
	TestRepo repo;
	repo.commit("base", {{"old.txt", "content stays the same\n"}});

	// `git mv` stages the delete+add pair; the CLI detects the rename
	repo.run_git_expect_ok({"mv", "old.txt", "new.txt"});

	auto entries = status_via_cli(repo.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "new.txt");
	CHECK(entries[0].orig_path == "old.txt");
	CHECK(entries[0].x == 'R');
	CHECK(entries[0].staged());
}
