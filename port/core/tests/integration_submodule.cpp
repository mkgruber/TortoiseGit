// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: submodule basics (list/status/summary/update/init).
// Hermetic: the submodule sources are local temp repositories.

#include "helpers.hpp"

#include "tgitcore/submodule.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

ProcessResult run_git_any(const TestRepo& repo, const std::vector<std::string>& args)
{
	return run_process(git_binary_name(), args, repo.workdir_path());
}

} // namespace

TEST_CASE("submodule: add, list, deinit, init and update", "[integration][submodule]")
{
	TestRepo sub_source;
	sub_source.commit("sub first", {{"s.txt", "sub\n"}});

	TestRepo super;
	super.run_git_expect_ok({"submodule", "add", sub_source.workdir_path(), "sub"});
	// `git submodule add` already staged .gitmodules and the gitlink
	super.run_git_expect_ok({"commit", "-m", "add submodule"});

	// list: one initialized, clean submodule
	auto entries = submodule_list(super.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "sub");
	CHECK(entries[0].hash.size() == 40);
	CHECK(entries[0].status == ' ');
	CHECK(super.file_exists("sub/s.txt"));

	// summary runs clean (no changes recorded)
	Result<ProcessResult> summary = submodule_summary(super.repo());
	REQUIRE(summary);
	CHECK(summary.value().exit_code == 0);

	// deinit: status '-' and the worktree content is gone
	REQUIRE(run_git_any(super, {"submodule", "deinit", "-f", "sub"}).exit_code == 0);
	entries = submodule_list(super.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].status == '-');
	CHECK_FALSE(super.file_exists("sub/s.txt"));

	// init + update restore it
	REQUIRE(submodule_init(super.repo(), "sub"));
	REQUIRE(submodule_update(super.repo(), true, false, "sub"));
	entries = submodule_list(super.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].status == ' ');
	CHECK(super.file_exists("sub/s.txt"));
}

TEST_CASE("submodule: modified submodule is reported with '+'", "[integration][submodule]")
{
	TestRepo sub_source;
	sub_source.commit("sub first", {{"s.txt", "sub\n"}});

	TestRepo super;
	super.run_git_expect_ok({"submodule", "add", sub_source.workdir_path(), "sub"});
	// `git submodule add` already staged .gitmodules and the gitlink
	super.run_git_expect_ok({"commit", "-m", "add submodule"});

	// a commit inside the submodule worktree moves its HEAD (the submodule
	// clone has its own config: set the identity before committing there)
	super.write_file("sub/extra.txt", "e\n");
	REQUIRE(run_git_any(super, {"-C", "sub", "config", "user.name", "T Git"}).exit_code == 0);
	REQUIRE(run_git_any(super, {"-C", "sub", "config", "user.email", "tgit@example.com"}).exit_code == 0);
	REQUIRE(run_git_any(super, {"-C", "sub", "add", "extra.txt"}).exit_code == 0);
	REQUIRE(run_git_any(super, {"-C", "sub", "commit", "-m", "inner"}).exit_code == 0);

	auto entries = submodule_list(super.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].status == '+');
	CHECK_FALSE(entries[0].describe.empty()); // "(new commits)" annotation
}

TEST_CASE("submodule: status line parser", "[unit][submodule]")
{
	SubmoduleEntry entry;
	CHECK(parse_submodule_status_line(" abcdef0123456789abcdef0123456789abcdef01 sub", entry));
	CHECK(entry.status == ' ');
	CHECK(entry.hash == "abcdef0123456789abcdef0123456789abcdef01");
	CHECK(entry.path == "sub");
	CHECK(entry.describe.empty());

	CHECK(parse_submodule_status_line("-abcdef0123456789abcdef0123456789abcdef01 sub", entry));
	CHECK(entry.status == '-');

	CHECK(parse_submodule_status_line("+abcdef0123456789abcdef0123456789abcdef01 lib/third (new commits)", entry));
	CHECK(entry.status == '+');
	CHECK(entry.path == "lib/third");
	CHECK(entry.describe == "new commits");

	CHECK(parse_submodule_status_line("Uabcdef0123456789abcdef0123456789abcdef01 sub (merge)", entry));
	CHECK(entry.status == 'U');

	CHECK_FALSE(parse_submodule_status_line("garbage", entry));
	CHECK_FALSE(parse_submodule_status_line("", entry));
	CHECK_FALSE(parse_submodule_status_line("*nosuchprefix", entry));
}

TEST_CASE("submodule: empty listing is not an error", "[integration][submodule]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});
	CHECK(submodule_list(repo.repo()).value().empty());
	REQUIRE(submodule_summary(repo.repo()));
	CHECK(submodule_summary(repo.repo()).value().exit_code == 0);
}
