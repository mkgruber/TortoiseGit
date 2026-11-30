// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: remotes and offline network operations against a
// local bare repository (no real network involved).

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/log.hpp"
#include "tgitcore/sync.hpp"

#include <fstream>
#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

std::string trim(const std::string& text)
{
	const std::string whitespace = " \t\r\n";
	const std::size_t begin = text.find_first_not_of(whitespace);
	if (begin == std::string::npos)
		return {};
	const std::size_t end = text.find_last_not_of(whitespace);
	return text.substr(begin, end - begin + 1);
}

/// The hash that `origin/<branch>` points at inside the bare repo.
std::string remote_head_hash(const std::string& bare_dir, const std::string& branch)
{
	tgitcore::ProcessResult proc = tgitcore::run_process(
		tgitcore::git_binary_name(), {"rev-parse", "refs/heads/" + branch}, bare_dir);
	REQUIRE(proc.exit_code == 0);
	return trim(proc.out);
}

} // namespace

TEST_CASE("sync: list remotes", "[integration][sync]")
{
	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");

	TestRepo repo;
	repo.run_git_expect_ok({"remote", "add", "origin", bare});
	repo.run_git_expect_ok({"remote", "set-url", "--push", "origin", bare + "/push"});

	auto remotes = list_remotes(repo.repo()).value();
	REQUIRE(remotes.size() == 1);
	CHECK(remotes[0].name == "origin");
	CHECK(remotes[0].url == bare);
	CHECK(remotes[0].push_url == bare + "/push");
}

TEST_CASE("sync: push, fetch, pull against a local bare origin", "[integration][sync]")
{
	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");

	TestRepo repo;
	const std::string branch = repo.current_branch_name();
	repo.commit("c1", {{"a.txt", "1\n"}});
	repo.run_git_expect_ok({"remote", "add", "origin", bare});

	SECTION("push")
	{
		Result<ProcessResult> pushed = push(repo.repo(), "origin", {branch});
		REQUIRE(pushed);
		CHECK(pushed.value().exit_code == 0);
		CHECK(remote_head_hash(bare, branch) == log(repo.repo(), LogOptions{}).value()[0].hash);

		// pushing to an unknown remote fails
		Result<ProcessResult> nowhere = push(repo.repo(), "does-not-exist", {branch});
		CHECK_FALSE(nowhere);
	}

	SECTION("fetch picks up remote work; pull fast-forwards")
	{
		REQUIRE(push(repo.repo(), "origin", {branch}));

		// a second clone commits and pushes to the shared bare repo
		const std::string clone_dir = dir.str() + "/clone";
		tgitcore::ProcessResult clone = tgitcore::run_process(
			tgitcore::git_binary_name(), {"clone", bare, clone_dir}, dir.str());
		REQUIRE(clone.exit_code == 0);

		// configure identity in the clone and create a second commit
		tgitcore::ProcessResult cfg1 = tgitcore::run_process(
			tgitcore::git_binary_name(), {"config", "user.name", "Other Dev"}, clone_dir);
		REQUIRE(cfg1.exit_code == 0);
		tgitcore::ProcessResult cfg2 = tgitcore::run_process(
			tgitcore::git_binary_name(), {"config", "user.email", "other@example.com"}, clone_dir);
		REQUIRE(cfg2.exit_code == 0);
		{
			std::ofstream file{clone_dir + "/remote-work.txt", std::ios::binary};
			file << "from the clone\n";
		}
		tgitcore::ProcessResult add = tgitcore::run_process(
			tgitcore::git_binary_name(), {"add", "remote-work.txt"}, clone_dir);
		REQUIRE(add.exit_code == 0);
		tgitcore::ProcessResult commit = tgitcore::run_process(
			tgitcore::git_binary_name(), {"commit", "-m", "work from clone"}, clone_dir);
		REQUIRE(commit.exit_code == 0);
		tgitcore::ProcessResult push2 = tgitcore::run_process(
			tgitcore::git_binary_name(), {"push", "origin", branch}, clone_dir);
		REQUIRE(push2.exit_code == 0);

		// fetch: remote-tracking branch updates, HEAD does not move yet
		Result<ProcessResult> fetched = fetch(repo.repo(), "origin");
		REQUIRE(fetched);
		CHECK(fetched.value().exit_code == 0);
		auto all = list_branches(repo.repo(), true).value();
		bool has_remote = false;
		for (const BranchEntry& entry : all)
			if (entry.name == "origin/" + branch)
				has_remote = true;
		REQUIRE(has_remote);

		const std::string head_before = log(repo.repo(), LogOptions{}).value()[0].hash;

		// pull: fast-forward HEAD to the fetched commit
		Result<ProcessResult> pulled = pull(repo.repo(), "origin", {branch});
		REQUIRE(pulled);
		CHECK(pulled.value().exit_code == 0);

		auto revisions = log(repo.repo(), LogOptions{}).value();
		REQUIRE(revisions.size() == 2);
		CHECK(revisions[0].subject == "work from clone");
		CHECK(revisions[0].hash != head_before);
	}
}
