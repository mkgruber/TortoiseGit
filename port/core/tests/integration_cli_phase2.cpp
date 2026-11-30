// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests for the phase-2 `tgit` subcommands: exit codes,
// human output and --porcelain JSON (see also integration_cli.cpp for
// the phase-1 commands).

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/ignore.hpp"
#include "tgitcore/tag.hpp"

#include <filesystem>
#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

bool cli_available()
{
	return std::filesystem::exists(cli_binary());
}

ProcessResult run_cli(const std::vector<std::string>& args, const std::string& cwd)
{
	return run_process(cli_binary(), args, cwd);
}

} // namespace

TEST_CASE("cli phase2: tag round trip", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});

	SECTION("create, list, delete")
	{
		REQUIRE(run_cli({"tag", "create", "v1.0"}, repo.workdir_path()).exit_code == 0);
		REQUIRE(run_cli({"tag", "create", "v2.0", "-m", "second release"}, repo.workdir_path()).exit_code == 0);

		auto human = run_cli({"tag"}, repo.workdir_path());
		REQUIRE(human.exit_code == 0);
		CHECK(human.out.find("v1.0") != std::string::npos);
		CHECK(human.out.find("v2.0") != std::string::npos);

		auto porcelain = run_cli({"tag", "--porcelain"}, repo.workdir_path());
		REQUIRE(porcelain.exit_code == 0);
		CHECK(porcelain.out.find("\"name\":\"v1.0\"") != std::string::npos);
		CHECK(porcelain.out.find("\"annotated\":false") != std::string::npos);
		CHECK(porcelain.out.find("\"name\":\"v2.0\"") != std::string::npos);
		CHECK(porcelain.out.find("\"annotated\":true") != std::string::npos);
		CHECK(porcelain.out.find("\"message\":\"second release\"") != std::string::npos);

		REQUIRE(run_cli({"tag", "delete", "v1.0"}, repo.workdir_path()).exit_code == 0);
		porcelain = run_cli({"tag", "--porcelain"}, repo.workdir_path());
		REQUIRE(porcelain.exit_code == 0);
		CHECK(porcelain.out.find("v1.0") == std::string::npos);
	}

	SECTION("errors")
	{
		CHECK(run_cli({"tag", "delete", "ghost"}, repo.workdir_path()).exit_code == 1);
		CHECK(run_cli({"tag", "create", "t"}, repo.workdir_path()).exit_code == 0);
		CHECK(run_cli({"tag", "create", "t"}, repo.workdir_path()).exit_code == 1); // duplicate
		CHECK(run_cli({"tag", "verify", "t"}, repo.workdir_path()).exit_code == 1); // unsigned
		CHECK(run_cli({"tag", "bogus-action"}, repo.workdir_path()).exit_code == 2);
	}
}

TEST_CASE("cli phase2: reflog, ref and mv", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("first", {{"a.txt", "1\n"}});
	repo.commit("second", {{"a.txt", "2\n"}});

	SECTION("reflog porcelain")
	{
		auto human = run_cli({"reflog", "-n", "1"}, repo.workdir_path());
		REQUIRE(human.exit_code == 0);
		CHECK(human.out.find("commit: second") != std::string::npos);

		auto porcelain = run_cli({"reflog", "--porcelain"}, repo.workdir_path());
		REQUIRE(porcelain.exit_code == 0);
		CHECK(porcelain.out.find("\"action\":\"commit\"") != std::string::npos);
		CHECK(porcelain.out.find("\"summary\":\"second\"") != std::string::npos);
		CHECK(porcelain.out.find("\"ref\":\"HEAD\"") != std::string::npos);

		// per-ref reflog via shorthand
		auto master = run_cli({"reflog", "master", "-n", "1", "--porcelain"}, repo.workdir_path());
		REQUIRE(master.exit_code == 0);
		CHECK(master.out.find("\"ref\":\"master\"") != std::string::npos);
	}

	SECTION("reflog -n strict parsing")
	{
		// valid positive values pass through and the limit applies
		auto human = run_cli({"reflog", "-n", "1"}, repo.workdir_path());
		REQUIRE(human.exit_code == 0);
		CHECK(human.out.find("commit: second") != std::string::npos);
		CHECK(human.out.find("commit: first") == std::string::npos);

		REQUIRE(run_cli({"reflog", "--max-count", "1"}, repo.workdir_path()).exit_code == 0);
		REQUIRE(run_cli({"reflog", "--max-count=2"}, repo.workdir_path()).exit_code == 0);

		// zero is a valid limit: no entries, not an error
		auto zero = run_cli({"reflog", "-n", "0"}, repo.workdir_path());
		REQUIRE(zero.exit_code == 0);
		CHECK(zero.out.empty());

		// negative, non-numeric and out-of-range values are usage errors:
		// exit 2 with a stderr message (atoi() silently treated them as 0)
		for (const char* value : {"-1", "abc", "1x", "2.5", "", "99999999999"})
		{
			auto separate = run_cli({"reflog", "-n", value}, repo.workdir_path());
			CHECK(separate.exit_code == 2);
			CHECK(separate.err.find("usage error: reflog:") != std::string::npos);

			auto equals = run_cli({"reflog", std::string{"--max-count="} + value}, repo.workdir_path());
			CHECK(equals.exit_code == 2);
			CHECK(equals.err.find("usage error: reflog:") != std::string::npos);
		}
	}

	SECTION("ref listing")
	{
		REQUIRE(create_tag(repo.repo(), "snap", "annotated")); // via library

		auto porcelain = run_cli({"ref", "--porcelain"}, repo.workdir_path());
		REQUIRE(porcelain.exit_code == 0);
		CHECK(porcelain.out.find("\"name\":\"HEAD\"") != std::string::npos);
		CHECK(porcelain.out.find("\"kind\":\"branch\"") != std::string::npos);
		CHECK(porcelain.out.find("\"kind\":\"tag\"") != std::string::npos);
		CHECK(porcelain.out.find("\"peeled\":") != std::string::npos); // annotated tag peeled

		auto human = run_cli({"ref"}, repo.workdir_path());
		REQUIRE(human.exit_code == 0);
		CHECK(human.out.find("refs/heads/master") != std::string::npos);
		CHECK(run_cli({"ref", "bogus"}, repo.workdir_path()).exit_code == 2);
	}

	SECTION("mv human and porcelain")
	{
		auto tracked = run_cli({"mv", "a.txt", "renamed.txt", "--porcelain"}, repo.workdir_path());
		REQUIRE(tracked.exit_code == 0);
		CHECK(tracked.out.find("\"tracked\":true") != std::string::npos);
		CHECK(repo.file_exists("renamed.txt"));

		// a fresh untracked file moves on the filesystem
		repo.write_file("fresh.txt", "new\n");
		auto untracked = run_cli({"mv", "fresh.txt", "sub/deeper.txt", "--porcelain"}, repo.workdir_path());
		REQUIRE(untracked.exit_code == 0);
		CHECK(untracked.out.find("\"tracked\":false") != std::string::npos);
		CHECK(repo.file_exists("sub/deeper.txt"));

		CHECK(run_cli({"mv", "only-one-arg"}, repo.workdir_path()).exit_code == 2);
		CHECK(run_cli({"mv", "ghost.txt", "elsewhere"}, repo.workdir_path()).exit_code == 1);
	}
}

TEST_CASE("cli phase2: ignore and export", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});
	repo.write_file("build.log", "x\n");

	SECTION("ignore add/list/check/remove")
	{
		REQUIRE(run_cli({"ignore", "add", "*.log"}, repo.workdir_path()).exit_code == 0);
		REQUIRE(is_ignored(repo.repo(), "build.log").value());

		auto list = run_cli({"ignore", "list", "--porcelain"}, repo.workdir_path());
		REQUIRE(list.exit_code == 0);
		CHECK(list.out.find("\"pattern\":\"*.log\"") != std::string::npos);
		CHECK(list.out.find("\"location\":\".gitignore\"") != std::string::npos);

		auto check = run_cli({"ignore", "check", "build.log", "--porcelain"}, repo.workdir_path());
		REQUIRE(check.exit_code == 0);
		CHECK(check.out.find("\"path\":\"build.log\"") != std::string::npos);
		CHECK(check.out.find("\"pattern\":\"*.log\"") != std::string::npos);

		REQUIRE(run_cli({"ignore", "remove", "*.log", "--exclude"}, repo.workdir_path()).exit_code == 1); // wrong file
		REQUIRE(run_cli({"ignore", "remove", "*.log"}, repo.workdir_path()).exit_code == 0);
		CHECK(run_cli({"ignore", "remove", "*.log"}, repo.workdir_path()).exit_code == 1); // not present anymore

		// --exclude targets .git/info/exclude (the .gitignore may still
		// exist from earlier in this section, but it holds no patterns)
		REQUIRE(run_cli({"ignore", "add", "*.log", "--exclude"}, repo.workdir_path()).exit_code == 0);
		CHECK(list_ignore_patterns(repo.repo(), IgnoreLocation::WorktreeGitignore).value().empty());
		REQUIRE(is_ignored(repo.repo(), "build.log").value());
	}

	SECTION("export dir, tar, zip")
	{
		TempDir out;

		auto dir_export = run_cli({"export", "--output", (out.path() / "dir").string(), "HEAD", "--porcelain"}, repo.workdir_path());
		REQUIRE(dir_export.exit_code == 0);
		CHECK(dir_export.out.find("\"format\":\"dir\"") != std::string::npos);
		CHECK(std::filesystem::exists(out.path() / "dir" / "a.txt"));

		auto tar_export = run_cli({"export", "--format", "tar", "--output", (out.path() / "s.tar").string(), "--porcelain"}, repo.workdir_path());
		REQUIRE(tar_export.exit_code == 0);
		CHECK(tar_export.out.find("\"format\":\"tar\"") != std::string::npos);
		CHECK(std::filesystem::file_size(out.path() / "s.tar") > 0);

		CHECK(run_cli({"export", "--output", ""}, repo.workdir_path()).exit_code == 2); // output required
		CHECK(run_cli({"export", "--format", "7z", "--output", "x"}, repo.workdir_path()).exit_code == 2);
		CHECK(run_cli({"export", "--output", (out.path() / "x").string(), "no-such-rev"}, repo.workdir_path()).exit_code == 1);
	}
}

TEST_CASE("cli phase2: clone, conflicts, cleanup, submodule, worktree", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("first", {{"a.txt", "1\n"}});

	SECTION("clone from a bare origin")
	{
		TempDir dir;
		const std::string bare = init_bare_repo(dir.path() / "origin.git");
		repo.run_git_expect_ok({"push", bare, "master"});

		auto human = run_cli({"clone", bare, (dir.path() / "clone").string()}, dir.str());
		REQUIRE(human.exit_code == 0);
		CHECK(std::filesystem::exists(dir.path() / "clone" / "a.txt"));

		auto porcelain = run_cli({"clone", bare, (dir.path() / "pclone").string(), "--porcelain"}, dir.str());
		REQUIRE(porcelain.exit_code == 0);
		CHECK(porcelain.out.find("\"path\":\"" + (dir.path() / "pclone").string() + "\"") != std::string::npos);

		CHECK(run_cli({"clone", bare}, dir.str()).exit_code == 2); // missing path
		CHECK(run_cli({"clone", "/definitely/not/a/repo", (dir.path() / "fail").string()}, dir.str()).exit_code == 1);
	}

	SECTION("conflicts: clean state and conflicted merge")
	{
		auto clean = run_cli({"conflicts", "--porcelain"}, repo.workdir_path());
		REQUIRE(clean.exit_code == 0);
		CHECK(clean.out.find("\"operation\":\"none\"") != std::string::npos);
		CHECK(clean.out.find("\"conflicts\":[]") != std::string::npos);

		// induce a conflicted merge via git (checked-out file conflicts)
		REQUIRE(create_branch(repo.repo(), "feature"));
		repo.commit("master change", {{"a.txt", "master\n"}});
		REQUIRE(switch_branch(repo.repo(), "feature"));
		repo.commit("feature change", {{"a.txt", "feature\n"}});
		REQUIRE(switch_branch(repo.repo(), "master"));
		REQUIRE(run_process(git_binary_name(), {"merge", "feature"}, repo.workdir_path()).exit_code != 0);

		auto conflicted = run_cli({"conflicts", "--porcelain"}, repo.workdir_path());
		REQUIRE(conflicted.exit_code == 0);
		CHECK(conflicted.out.find("\"operation\":\"merge\"") != std::string::npos);
		CHECK(conflicted.out.find("\"inMerge\":true") != std::string::npos);
		CHECK(conflicted.out.find("\"path\":\"a.txt\"") != std::string::npos);

		auto human = run_cli({"conflicts"}, repo.workdir_path());
		REQUIRE(human.exit_code == 0);
		CHECK(human.out.find("a.txt") != std::string::npos);

		CHECK(run_cli({"conflicts", "bogus"}, repo.workdir_path()).exit_code == 2);
	}

	SECTION("cleanup dry run and force")
	{
		repo.write_file("junk.txt", "x\n");

		auto dry = run_cli({"cleanup", "--porcelain"}, repo.workdir_path()); // -n is the default
		REQUIRE(dry.exit_code == 0);
		CHECK(dry.out.find("\"dryRun\":true") != std::string::npos);
		CHECK(dry.out.find("\"files\":[\"junk.txt\"]") != std::string::npos);
		CHECK(repo.file_exists("junk.txt")); // nothing removed

		auto force = run_cli({"cleanup", "-f", "--porcelain"}, repo.workdir_path());
		REQUIRE(force.exit_code == 0);
		CHECK(force.out.find("\"dryRun\":false") != std::string::npos);
		CHECK_FALSE(repo.file_exists("junk.txt"));

		CHECK(run_cli({"cleanup", "-q"}, repo.workdir_path()).exit_code == 2);
	}

	SECTION("submodule and worktree listing")
	{
		CHECK(run_cli({"submodule", "list", "--porcelain"}, repo.workdir_path()).exit_code == 0);
		auto worktree = run_cli({"worktree", "list", "--porcelain"}, repo.workdir_path());
		REQUIRE(worktree.exit_code == 0);
		CHECK(worktree.out.find("\"path\":\"" + repo.workdir_path() + "\"") != std::string::npos);
		CHECK(worktree.out.find("\"branch\":\"refs/heads/master\"") != std::string::npos);
		CHECK(run_cli({"worktree", "add", "somewhere"}, repo.workdir_path()).exit_code == 2); // unsupported yet
	}
}
