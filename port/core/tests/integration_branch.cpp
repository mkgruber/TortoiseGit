// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: branch listing, creation, switching, deletion.

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/commit.hpp"
#include "tgitcore/log.hpp"

#include <algorithm>

using namespace tgitcore;
using namespace tgittest;

namespace
{

bool has_branch(const std::vector<BranchEntry>& branches, const std::string& name)
{
	return std::any_of(branches.begin(), branches.end(), [&](const BranchEntry& b) { return b.name == name; });
}

} // namespace

TEST_CASE("branch: unborn head branch is reported", "[integration][branch]")
{
	TestRepo repo;
	const std::string name = repo.current_branch_name();
	CHECK_FALSE(name.empty());
	CHECK(repo.repo().head_unborn());
}

TEST_CASE("branch: current branch after commits", "[integration][branch]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	const std::string name = repo.current_branch_name();
	CHECK_FALSE(name.empty());
	CHECK_FALSE(repo.repo().head_detached());
}

TEST_CASE("branch: listing", "[integration][branch]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	REQUIRE(create_branch(repo.repo(), "feature"));

	auto local = list_branches(repo.repo(), false).value();
	REQUIRE(local.size() == 2);
	CHECK(has_branch(local, "feature"));
	CHECK_FALSE(has_branch(local, "origin/anything"));
	const BranchEntry* head = nullptr;
	for (const BranchEntry& entry : local)
		if (entry.is_head)
			head = &entry;
	REQUIRE(head != nullptr);
	CHECK(head->name == repo.current_branch_name());
}

TEST_CASE("branch: create refuses duplicates", "[integration][branch]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	REQUIRE(create_branch(repo.repo(), "feature"));
	const auto duplicate = create_branch(repo.repo(), "feature");
	REQUIRE_FALSE(duplicate);
	CHECK(duplicate.error().kind == ErrorKind::InvalidArgument);
	CHECK(create_branch(repo.repo(), "feature2"));
}

TEST_CASE("branch: create from an explicit start ref", "[integration][branch]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	repo.commit("c2", {{"a.txt", "2\n"}});
	REQUIRE(create_branch(repo.repo(), "old", "HEAD~1"));

	LogOptions options;
	options.range = "old";
	CHECK(log(repo.repo(), options).value().size() == 1);
}

TEST_CASE("branch: switch and delete via git CLI", "[integration][branch]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	const std::string original = repo.current_branch_name();

	REQUIRE(create_branch(repo.repo(), "feature"));
	REQUIRE(switch_branch(repo.repo(), "feature"));
	CHECK(repo.current_branch_name() == "feature");

	repo.commit("on feature", {{"b.txt", "b\n"}});
	REQUIRE(switch_branch(repo.repo(), original));
	CHECK(repo.current_branch_name() == original);

	// deleting the current branch is refused by git
	CHECK_FALSE(delete_branch(repo.repo(), original));

	// `git branch -d` also refuses branches that are not fully merged
	// (feature carries an unmerged commit) — force is required
	CHECK_FALSE(delete_branch(repo.repo(), "feature"));
	REQUIRE(delete_branch(repo.repo(), "feature", true));
	CHECK_FALSE(has_branch(list_branches(repo.repo(), true).value(), "feature"));
}

TEST_CASE("branch: remote branches appear with all=true", "[integration][branch]")
{
	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");

	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	repo.run_git_expect_ok({"remote", "add", "origin", bare});
	repo.run_git_expect_ok({"push", "origin", repo.current_branch_name()});

	auto local_only = list_branches(repo.repo(), false).value();
	CHECK_FALSE(has_branch(local_only, "origin/" + repo.current_branch_name()));

	repo.run_git_expect_ok({"fetch", "origin"});
	auto all = list_branches(repo.repo(), true).value();
	REQUIRE(has_branch(all, "origin/" + repo.current_branch_name()));
	for (const BranchEntry& entry : all)
	{
		if (entry.name == "origin/" + repo.current_branch_name())
		{
			CHECK(entry.type == BranchType::Remote);
			CHECK_FALSE(entry.is_head);
		}
	}
}
