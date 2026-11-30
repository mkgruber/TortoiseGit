// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: in-progress operation detection and conflict
// enumeration (merge, rebase, cherry-pick fixtures).

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/commit.hpp"
#include "tgitcore/mergestate.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

/// Runs git in the repo without asserting the exit code (conflicting
/// operations exit nonzero).
ProcessResult run_git_any(const TestRepo& repo, const std::vector<std::string>& args)
{
	return run_process(git_binary_name(), args, repo.workdir_path());
}

std::string trim_str(std::string text)
{
	while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
		text.pop_back();
	return text;
}

} // namespace

TEST_CASE("merge state: conflicted merge detection and enumeration", "[integration][mergestate]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "base\n"}});
	REQUIRE(create_branch(repo.repo(), "feature"));
	const std::string master_hash = repo.commit("master change", {{"a.txt", "master\n"}});
	REQUIRE(switch_branch(repo.repo(), "feature"));
	repo.commit("feature change", {{"a.txt", "feature\n"}, {"only_feature.txt", "f\n"}});
	REQUIRE(switch_branch(repo.repo(), "master"));

	// clean state before
	RepoState clean = repo_state(repo.repo()).value();
	CHECK(clean.operation == RepoOperation::None);
	CHECK_FALSE(clean.in_progress());
	CHECK(conflicts(repo.repo()).value().empty());

	// the merge conflicts on a.txt
	ProcessResult merge = run_git_any(repo, {"merge", "feature"});
	CHECK(merge.exit_code != 0);

	RepoState state = repo_state(repo.repo()).value();
	CHECK(state.in_merge);
	CHECK(state.operation == RepoOperation::Merge);
	CHECK_FALSE(state.in_rebase);
	CHECK_FALSE(state.in_cherry_pick);
	CHECK(state.head_name == "master");
	CHECK(state.orig_head == master_hash);

	// enumeration: one conflicted path with the three stage blobs
	auto conflicted = conflicts(repo.repo()).value();
	REQUIRE(conflicted.size() == 1);
	CHECK(conflicted[0].path == "a.txt");
	CHECK_FALSE(conflicted[0].base_hash.empty());
	CHECK_FALSE(conflicted[0].ours_hash.empty());
	CHECK_FALSE(conflicted[0].theirs_hash.empty());

	// the stage hashes match `git ls-files -u`'s stages 1/2/3
	CHECK(trim_str(run_git_any(repo, {"rev-parse", ":1:a.txt"}).out) == conflicted[0].base_hash);
	CHECK(trim_str(run_git_any(repo, {"rev-parse", ":2:a.txt"}).out) == conflicted[0].ours_hash);
	CHECK(trim_str(run_git_any(repo, {"rev-parse", ":3:a.txt"}).out) == conflicted[0].theirs_hash);

	// single-path query; the auto-merged file is not conflicted
	Result<std::optional<ConflictEntry>> one = conflict_for(repo.repo(), "a.txt");
	REQUIRE(one);
	REQUIRE(one.value().has_value());
	CHECK(one.value().value().path == "a.txt");
	Result<std::optional<ConflictEntry>> merged = conflict_for(repo.repo(), "only_feature.txt");
	REQUIRE(merged);
	CHECK(merged.value() == std::nullopt);

	// the status porcelain fallback sees the unmerged entry as well
	tgitcore::ProcessResult status = repo.run_git_expect_ok({"status", "--porcelain"});
	CHECK(status.out.find("UU a.txt") != std::string::npos);

	// resolve, complete the merge, state clean again
	repo.write_file("a.txt", "resolved\n");
	REQUIRE(stage(repo.repo(), {"a.txt"}));
	CHECK(conflicts(repo.repo()).value().empty());
	CHECK(run_git_any(repo, {"commit", "--no-edit"}).exit_code == 0);

	state = repo_state(repo.repo()).value();
	CHECK(state.operation == RepoOperation::None);
	CHECK_FALSE(state.in_merge);
	CHECK(conflicts(repo.repo()).value().empty());
}

TEST_CASE("merge state: rebase conflict sets rebase markers", "[integration][mergestate]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "base\n"}});
	REQUIRE(create_branch(repo.repo(), "feature"));
	repo.commit("master change", {{"a.txt", "master\n"}});
	REQUIRE(switch_branch(repo.repo(), "feature"));
	repo.commit("feature change", {{"a.txt", "feature\n"}});

	// rebase feature onto master conflicts on a.txt
	ProcessResult rebase = run_git_any(repo, {"rebase", "master"});
	CHECK(rebase.exit_code != 0);

	RepoState state = repo_state(repo.repo()).value();
	CHECK(state.in_rebase);
	// merge backend by default (git >= 2.26); the apply backend reports
	// RebaseApply — either is a rebase in progress
	CHECK((state.operation == RepoOperation::Rebase || state.operation == RepoOperation::RebaseApply));
	CHECK(state.head_name == "refs/heads/feature"); // from rebase-merge/head-name
	CHECK(!state.orig_head.empty());

	REQUIRE(conflicts(repo.repo()).value().size() == 1);
	CHECK(run_git_any(repo, {"rebase", "--abort"}).exit_code == 0);
	state = repo_state(repo.repo()).value();
	CHECK(state.operation == RepoOperation::None);
	CHECK_FALSE(state.in_rebase);
}

TEST_CASE("merge state: cherry-pick conflict", "[integration][mergestate]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "base\n"}});
	REQUIRE(create_branch(repo.repo(), "feature"));
	const std::string feature_hash = repo.commit("master change", {{"a.txt", "master\n"}});
	REQUIRE(switch_branch(repo.repo(), "feature"));
	repo.commit("feature change", {{"a.txt", "feature\n"}});

	// cherry-pick the master change on top of the feature change: conflict
	ProcessResult pick = run_git_any(repo, {"cherry-pick", feature_hash});
	CHECK(pick.exit_code != 0);

	RepoState state = repo_state(repo.repo()).value();
	CHECK(state.in_cherry_pick);
	CHECK(state.operation == RepoOperation::CherryPick);
	REQUIRE(conflicts(repo.repo()).value().size() == 1);

	CHECK(run_git_any(repo, {"cherry-pick", "--abort"}).exit_code == 0);
	state = repo_state(repo.repo()).value();
	CHECK(state.operation == RepoOperation::None);
	CHECK_FALSE(state.in_cherry_pick);
}
