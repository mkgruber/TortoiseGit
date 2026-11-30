// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests for the `tgit` CLI itself: exit codes, human output and
// the --porcelain JSON mode. The CLI doubles as the library's
// integration-test surface (see TASK.md).

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/config.hpp"
#include "tgitcore/log.hpp"
#include "tgitcore/status.hpp"
#include "tgitcore/stash.hpp"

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

tgitcore::ProcessResult run_cli(const std::vector<std::string>& args, const std::string& cwd)
{
	return tgitcore::run_process(cli_binary(), args, cwd);
}

} // namespace

TEST_CASE("cli: usage and version", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TempDir dir;

	SECTION("no arguments: usage error")
	{
		auto proc = run_cli({}, dir.str());
		CHECK(proc.exit_code == 2);
		// usage goes to stdout (like --help)
		CHECK(proc.out.find("Usage:") != std::string::npos);
	}

	SECTION("--help")
	{
		auto proc = run_cli({"--help"}, dir.str());
		CHECK(proc.exit_code == 0);
		CHECK(proc.out.find("Usage:") != std::string::npos);
	}

	SECTION("--version")
	{
		auto proc = run_cli({"--version"}, dir.str());
		CHECK(proc.exit_code == 0);
		CHECK(proc.out.find("libtgitcore") != std::string::npos);
	}

	SECTION("unknown command")
	{
		auto proc = run_cli({"definitely-not-a-command"}, dir.str());
		CHECK(proc.exit_code == 2);
	}

	SECTION("command outside a repository fails with exit 1")
	{
		auto proc = run_cli({"status"}, dir.str());
		CHECK(proc.exit_code == 1);
		CHECK(proc.err.find("no git repository") != std::string::npos);
	}
}

TEST_CASE("cli: status human and porcelain output", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}});
	repo.write_file("a.txt", "two\n");
	repo.write_file("new.txt", "hello\n");

	SECTION("human output")
	{
		auto proc = run_cli({"status"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("On branch ") != std::string::npos);
		CHECK(proc.out.find("a.txt") != std::string::npos);
		CHECK(proc.out.find("new.txt") != std::string::npos);
		CHECK(proc.out.find("no changes added to commit") != std::string::npos);
	}

	SECTION("porcelain JSON")
	{
		auto proc = run_cli({"status", "--porcelain"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.front() == '[');
		CHECK(proc.out.find("\"path\":\"a.txt\"") != std::string::npos);
		CHECK(proc.out.find("\"path\":\"new.txt\"") != std::string::npos);
		CHECK(proc.out.find("\"staged\":false") != std::string::npos);
	}

	SECTION("from a subdirectory")
	{
		std::filesystem::create_directories(repo.workdir_path() + "/sub");
		repo.write_file("sub/new.txt", "x\n");
		auto proc = run_cli({"status", "--porcelain"}, repo.workdir_path() + "/sub");
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("sub/new.txt") != std::string::npos);
	}
}

TEST_CASE("cli: log output", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("first", {{"a.txt", "1\n"}});
	repo.commit("second", {{"a.txt", "2\n"}});

	SECTION("human output shows subjects newest first")
	{
		auto proc = run_cli({"log"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("second") < proc.out.find("first"));
	}

	SECTION("max count")
	{
		auto proc = run_cli({"log", "-n", "1"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("second") != std::string::npos);
		CHECK(proc.out.find("first") == std::string::npos);
	}

	SECTION("porcelain JSON")
	{
		auto proc = run_cli({"log", "--porcelain"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("\"subject\":\"second\"") != std::string::npos);
		CHECK(proc.out.find("\"hash\":\"") != std::string::npos);
		CHECK(proc.out.find("\"refs\":[\"HEAD\"") != std::string::npos);
	}
}

TEST_CASE("cli: commit and config round trips", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;

	SECTION("commit stages the given paths")
	{
		repo.write_file("new.txt", "content\n");
		auto proc = run_cli({"commit", "-m", "cli commit", "--", "new.txt"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("cli commit") != std::string::npos);

		CHECK(status(repo.repo()).value().empty());
		auto revisions = log(repo.repo(), LogOptions{}).value();
		REQUIRE(revisions.size() == 1);
		CHECK(revisions[0].subject == "cli commit");
	}

	SECTION("commit without message is a usage error")
	{
		repo.write_file("new.txt", "content\n");
		auto proc = run_cli({"commit", "--", "new.txt"}, repo.workdir_path());
		CHECK(proc.exit_code == 2);
	}

	SECTION("config set/get via CLI")
	{
		REQUIRE(run_cli({"config", "set", "test.cli", "value"}, repo.workdir_path()).exit_code == 0);
		auto human = run_cli({"config", "get", "test.cli"}, repo.workdir_path());
		REQUIRE(human.exit_code == 0);
		CHECK(human.out == "value\n");

		auto porcelain = run_cli({"config", "get", "test.cli", "--porcelain"}, repo.workdir_path());
		REQUIRE(porcelain.exit_code == 0);
		CHECK(porcelain.out.find("\"name\":\"test.cli\"") != std::string::npos);
		CHECK(porcelain.out.find("\"value\":\"value\"") != std::string::npos);
	}

	SECTION("config get of a missing key exits 1")
	{
		auto proc = run_cli({"config", "get", "missing.key"}, repo.workdir_path());
		CHECK(proc.exit_code == 1);
		CHECK(proc.err.find("missing.key") != std::string::npos);
	}

	SECTION("config --global works in a fresh child process")
	{
		// regression: with --global no repository is opened, so the tgit
		// child process must initialize libgit2 itself; before the fix,
		// git_config_open_ondisk failed as the first libgit2 call
		// ("library has not been initialized") — deliberately run the
		// CLI outside any repository, in a plain temp directory
		TempDir plain;
		REQUIRE(set_config(Repository{}, "tgitcore.cli.global", "written-by-test", ConfigLevel::Global));

		auto got = run_cli({"config", "get", "tgitcore.cli.global", "--global"}, plain.str());
		REQUIRE(got.exit_code == 0);
		CHECK(got.out == "written-by-test\n");

		auto set = run_cli({"config", "set", "tgitcore.cli.global", "written-by-cli", "--global"}, plain.str());
		REQUIRE(set.exit_code == 0);
		CHECK(get_global_config("tgitcore.cli.global").value().value() == "written-by-cli");

		REQUIRE(unset_config(Repository{}, "tgitcore.cli.global", ConfigLevel::Global));
	}

	SECTION("config without action is a usage error")
	{
		CHECK(run_cli({"config"}, repo.workdir_path()).exit_code == 2);
	}
}

TEST_CASE("cli: diff and stash", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}});

	SECTION("diff text")
	{
		repo.write_file("a.txt", "two\n");
		auto proc = run_cli({"diff"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("+two") != std::string::npos);
		CHECK(proc.out.find("-one") != std::string::npos);
	}

	SECTION("diff --numstat --porcelain")
	{
		repo.write_file("a.txt", "two\n");
		auto proc = run_cli({"diff", "--numstat", "--porcelain"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("\"path\":\"a.txt\"") != std::string::npos);
		CHECK(proc.out.find("\"added\":1") != std::string::npos);
		CHECK(proc.out.find("\"deleted\":1") != std::string::npos);
	}

	SECTION("stash list --porcelain after a stash")
	{
		repo.write_file("a.txt", "two\n");
		REQUIRE(stash_push(repo.repo()));
		auto proc = run_cli({"stash", "list", "--porcelain"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("\"ref\":\"stash@{0}\"") != std::string::npos);
		REQUIRE(stash_drop(repo.repo()));
	}
}

TEST_CASE("cli: branch and remote listing", "[integration][cli]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});
	REQUIRE(create_branch(repo.repo(), "feature"));

	SECTION("branch human output marks the current branch")
	{
		auto proc = run_cli({"branch"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		// branches are sorted alphabetically (like git); the current one
		// carries the "* " marker
		CHECK(proc.out.find("* " + repo.current_branch_name()) != std::string::npos);
		CHECK(proc.out.find("feature") != std::string::npos);
	}

	SECTION("branch porcelain JSON")
	{
		auto proc = run_cli({"branch", "--porcelain"}, repo.workdir_path());
		REQUIRE(proc.exit_code == 0);
		CHECK(proc.out.find("\"branches\":[") != std::string::npos);
		CHECK(proc.out.find("\"name\":\"feature\"") != std::string::npos);
	}

	SECTION("remote listing")
	{
		TempDir dir;
		const std::string bare = init_bare_repo(dir.path() / "origin.git");
		repo.run_git_expect_ok({"remote", "add", "origin", bare});

		auto human = run_cli({"remote"}, repo.workdir_path());
		REQUIRE(human.exit_code == 0);
		CHECK(human.out.find("origin") != std::string::npos);

		auto porcelain = run_cli({"remote", "--porcelain"}, repo.workdir_path());
		REQUIRE(porcelain.exit_code == 0);
		CHECK(porcelain.out.find("\"name\":\"origin\"") != std::string::npos);
	}
}
