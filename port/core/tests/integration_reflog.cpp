// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: reflog reads (HEAD and per-ref).

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/reflog.hpp"
#include "tgitcore/stash.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("reflog: HEAD entries after commits, branch switch and reset", "[integration][reflog]")
{
	TestRepo repo;
	const std::string first_hash = repo.commit("first", {{"a.txt", "1\n"}});
	const std::string second_hash = repo.commit("second", {{"a.txt", "2\n"}});
	REQUIRE(create_branch(repo.repo(), "feature"));
	REQUIRE(switch_branch(repo.repo(), "feature"));
	REQUIRE(switch_branch(repo.repo(), "master"));
	repo.run_git_expect_ok({"reset", "--hard", "HEAD~1"});

	auto entries = reflog(repo.repo(), "HEAD").value();
	REQUIRE(entries.size() >= 4);

	// newest first, HEAD ref
	CHECK(entries[0].ref == "HEAD");
	CHECK(entries[0].action == "reset");
	CHECK(entries[0].summary.find("moving to") != std::string::npos);
	CHECK(!entries[0].new_hash.empty());
	CHECK(entries[0].date > 0);

	// the checkout entries (branch switches)
	bool saw_checkout = false;
	for (const ReflogEntry& entry : entries)
	{
		if (entry.action == "checkout")
		{
			saw_checkout = true;
			CHECK(entry.summary.find("moving from") != std::string::npos);
		}
	}
	CHECK(saw_checkout);

	// the commit entries carry the hashes and committer identity
	// (git writes "commit (initial): first" for the very first commit)
	bool saw_first = false;
	bool saw_second = false;
	for (const ReflogEntry& entry : entries)
	{
		if (entry.action != "commit" && entry.action != "commit (initial)")
			continue;
		if (entry.summary == "first")
		{
			saw_first = true;
			CHECK(entry.action == "commit (initial)");
			CHECK(entry.new_hash == first_hash);
			CHECK(entry.old_hash.empty()); // reflog start: no previous id
		}
		if (entry.summary == "second")
		{
			saw_second = true;
			CHECK(entry.action == "commit");
			CHECK(entry.new_hash == second_hash);
			CHECK(entry.old_hash == first_hash);
		}
		CHECK(entry.committer == "T Git");
		CHECK(entry.committer_email == "tgit@example.com");
	}
	CHECK(saw_first);
	CHECK(saw_second);

	// -n limits
	auto limited = reflog(repo.repo(), "HEAD", 1).value();
	REQUIRE(limited.size() == 1);
	CHECK(limited[0].summary == entries[0].summary);
}

TEST_CASE("reflog: per-ref logs accept shorthands and full names", "[integration][reflog]")
{
	TestRepo repo;
	const std::string first_hash = repo.commit("first", {{"a.txt", "1\n"}});
	repo.commit("second", {{"a.txt", "2\n"}});

	// branch shorthand
	auto shorthand = reflog(repo.repo(), "master").value();
	REQUIRE(shorthand.size() == 2);
	CHECK(shorthand[0].action == "commit");
	CHECK(shorthand[0].summary == "second");
	CHECK(shorthand[1].summary == "first");
	CHECK(shorthand[1].old_hash.empty());
	CHECK(shorthand[0].old_hash == first_hash);
	CHECK(shorthand[0].new_hash.size() == 40);

	// full ref name: same log
	auto full = reflog(repo.repo(), "refs/heads/master").value();
	REQUIRE(full.size() == 2);
	CHECK(full[0].summary == shorthand[0].summary);

	// HEAD is the default argument (also records the commit entries)
	auto head = reflog(repo.repo()).value();
	REQUIRE(head.size() >= 2);
	bool found_head_commit = false;
	for (const ReflogEntry& entry : head)
		if (entry.action == "commit" && entry.summary == "second")
			found_head_commit = true;
	CHECK(found_head_commit);

	// unknown refs are a NotFound error, not an empty list
	Result<std::vector<ReflogEntry>> missing = reflog(repo.repo(), "refs/heads/no-such-branch");
	CHECK_FALSE(missing);
	CHECK(missing.error().kind == ErrorKind::NotFound);
}

TEST_CASE("reflog: stash entries parse into action and summary", "[integration][reflog]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}});
	repo.write_file("a.txt", "dirty\n");

	// git stash writes refs/stash reflog messages of the form
	// "On <branch>: <message>" — the parser splits action and summary
	REQUIRE(stash_push(repo.repo(), "stashed"));
	auto stash_log = reflog(repo.repo(), "refs/stash").value();
	REQUIRE(stash_log.size() >= 1);
	CHECK_FALSE(stash_log[0].action.empty()); // "On master"
	CHECK(stash_log[0].summary == "stashed");
}
