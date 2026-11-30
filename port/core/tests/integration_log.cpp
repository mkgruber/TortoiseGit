// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: commit history queries.

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/log.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("log: empty repository yields no revisions", "[integration][log]")
{
	TestRepo repo;
	LogOptions options;
	CHECK(log(repo.repo(), options).value().empty());
}

TEST_CASE("log: fields and ordering", "[integration][log]")
{
	TestRepo repo;
	repo.commit("first commit", {{"a.txt", "one\n"}});
	repo.commit("second commit", {{"a.txt", "one\ntwo\n"}});

	auto revisions = log(repo.repo(), LogOptions{}).value();
	REQUIRE(revisions.size() == 2);

	// newest first
	CHECK(revisions[0].subject == "second commit");
	CHECK(revisions[1].subject == "first commit");

	const RevisionEntry& newest = revisions[0];
	CHECK(newest.hash.size() == 40);
	CHECK(newest.abbrev.size() >= 4);
	CHECK(newest.hash.compare(0, newest.abbrev.size(), newest.abbrev) == 0);
	CHECK(newest.author == "T Git");
	CHECK(newest.author_email == "tgit@example.com");
	CHECK(newest.committer == "T Git");
	CHECK(newest.committer_email == "tgit@example.com");
	CHECK(newest.commit_time > 0);
	CHECK(newest.parent_count == 1);
	CHECK_FALSE(newest.refs.empty());
	CHECK(newest.refs.front() == "HEAD");

	const RevisionEntry& oldest = revisions[1];
	CHECK(oldest.parent_count == 0);
	CHECK(oldest.body.empty());
}

TEST_CASE("log: subject and body split", "[integration][log]")
{
	TestRepo repo;
	repo.commit("the subject\n\nthe body text\n\nmore body\n", {{"a.txt", "a\n"}});

	auto revisions = log(repo.repo(), LogOptions{}).value();
	REQUIRE(revisions.size() == 1);
	CHECK(revisions[0].subject == "the subject");
	CHECK(revisions[0].body == "the body text\n\nmore body");
}

TEST_CASE("log: max_count limits the result", "[integration][log]")
{
	TestRepo repo;
	for (int i = 1; i <= 5; ++i)
		repo.commit("commit " + std::to_string(i), {{"a.txt", std::to_string(i) + "\n"}});

	LogOptions options;
	options.max_count = 2;
	auto revisions = log(repo.repo(), options).value();
	REQUIRE(revisions.size() == 2);
	CHECK(revisions[0].subject == "commit 5");
	CHECK(revisions[1].subject == "commit 4");
}

TEST_CASE("log: ranges", "[integration][log]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	repo.commit("c2", {{"a.txt", "2\n"}});
	repo.commit("c3", {{"a.txt", "3\n"}});

	LogOptions options;
	options.range = "HEAD~2..HEAD";
	auto revisions = log(repo.repo(), options).value();
	REQUIRE(revisions.size() == 2);
	CHECK(revisions[0].subject == "c3");
	CHECK(revisions[1].subject == "c2");

	options.range = "HEAD~1";
	revisions = log(repo.repo(), options).value();
	// walking from HEAD~1 yields the full history from that commit
	REQUIRE(revisions.size() == 2);
	CHECK(revisions[0].subject == "c2");
	CHECK(revisions[1].subject == "c1");
}

TEST_CASE("log: path filter", "[integration][log]")
{
	TestRepo repo;
	repo.commit("touch a", {{"a.txt", "a\n"}});
	repo.commit("touch b", {{"b.txt", "b\n"}});
	repo.commit("touch both", {{"a.txt", "a2\n"}, {"b.txt", "b2\n"}});

	LogOptions options;
	options.path = "b.txt";
	auto revisions = log(repo.repo(), options).value();
	REQUIRE(revisions.size() == 2);
	CHECK(revisions[0].subject == "touch both");
	CHECK(revisions[1].subject == "touch b");
}

TEST_CASE("log: --all includes other branches", "[integration][log]")
{
	TestRepo repo;
	const std::string original_branch = repo.current_branch_name();
	repo.commit("main commit", {{"a.txt", "main\n"}});
	REQUIRE(create_branch(repo.repo(), "side"));
	REQUIRE(switch_branch(repo.repo(), "side"));
	repo.commit("side commit", {{"b.txt", "side\n"}});

	LogOptions options;
	options.all = true;
	auto revisions = log(repo.repo(), options).value();
	REQUIRE(revisions.size() == 2);
	CHECK(revisions[0].subject == "side commit");
	CHECK(revisions[1].subject == "main commit");

	// without --all only the current branch's history is walked
	auto current_only = log(repo.repo(), LogOptions{}).value();
	REQUIRE(current_only.size() == 2); // same linear history from HEAD
}

TEST_CASE("log: branch refs decorate their commits", "[integration][log]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	repo.commit("c2", {{"a.txt", "2\n"}});

	REQUIRE(create_branch(repo.repo(), "marker", "HEAD~1"));

	auto revisions = log(repo.repo(), LogOptions{}).value();
	REQUIRE(revisions.size() == 2);
	REQUIRE(revisions[1].refs.empty() == false);
	bool has_marker = false;
	for (const std::string& ref : revisions[1].refs)
	{
		if (ref == "marker")
			has_marker = true;
	}
	CHECK(has_marker);
}
