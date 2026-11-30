// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: staging, committing, amending.

#include "helpers.hpp"

#include "tgitcore/commit.hpp"
#include "tgitcore/log.hpp"
#include "tgitcore/status.hpp"

#include <filesystem>
#include <fstream>
#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("commit: stage selected files only", "[integration][commit]")
{
	TestRepo repo;
	repo.write_file("a.txt", "1\n");
	repo.write_file("b.txt", "2\n");
	REQUIRE(stage(repo.repo(), {"a.txt"}));

	auto staged = staged_files(repo.repo()).value();
	REQUIRE(staged.size() == 1);
	CHECK(staged[0].path == "a.txt");

	Result<std::string> hash = commit(repo.repo(), "only a");
	REQUIRE(hash);
	CHECK(hash.value().size() == 40);

	// b.txt is still untracked
	auto entries = status(repo.repo()).value();
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "b.txt");
	CHECK(entries[0].untracked());
}

TEST_CASE("commit: hash shows up in log", "[integration][commit]")
{
	TestRepo repo;
	const std::string hash = repo.commit("the message", {{"a.txt", "1\n"}});

	auto revisions = log(repo.repo(), LogOptions{}).value();
	REQUIRE(revisions.size() == 1);
	CHECK(revisions[0].hash == hash);
	CHECK(revisions[0].subject == "the message");
}

TEST_CASE("commit: refuses empty commits unless allowed", "[integration][commit]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});

	Result<std::string> empty = commit(repo.repo(), "nothing");
	CHECK_FALSE(empty);

	CommitOptions options;
	options.allow_empty = true;
	Result<std::string> allowed = commit(repo.repo(), "empty allowed", options);
	REQUIRE(allowed);
}

TEST_CASE("commit: identity is required", "[integration][commit]")
{
	// a repository without user.name/user.email anywhere (hermetic HOME)
	TempDir dir;
	tgitcore::ProcessResult init = tgitcore::run_process(tgitcore::git_binary_name(), {"init", dir.str() + "/repo"}, dir.str());
	REQUIRE(init.exit_code == 0);
	Result<Repository> repository = Repository::open(dir.str() + "/repo");
	REQUIRE(repository);
	REQUIRE(repository.value().valid());

	// stage something first: identity check happens at commit time
	{
		std::ofstream file{dir.str() + "/repo/a.txt", std::ios::binary};
		file << "a\n";
	}
	REQUIRE(stage(repository.value(), {"a.txt"}));

	Result<std::string> result = tgitcore::commit(repository.value(), "no identity");
	REQUIRE_FALSE(result);
	CHECK(result.error().kind == ErrorKind::GitError);
	CHECK(result.error().message.find("user.name") != std::string::npos);
}

TEST_CASE("commit: empty message is refused", "[integration][commit]")
{
	TestRepo repo;
	CHECK_FALSE(commit(repo.repo(), ""));
}

TEST_CASE("commit: amend rewrites the message and keeps the parent", "[integration][commit]")
{
	TestRepo repo;
	repo.commit("base", {{"base.txt", "b\n"}});
	const std::string first_hash = repo.commit("original message", {{"a.txt", "1\n"}});

	REQUIRE(stage(repo.repo(), {}));
	CommitOptions options;
	options.amend = true;
	Result<std::string> amended = commit(repo.repo(), "amended message", options);
	REQUIRE(amended);
	CHECK(amended.value() != first_hash);

	auto revisions = log(repo.repo(), LogOptions{}).value();
	REQUIRE(revisions.size() == 2);
	CHECK(revisions[0].subject == "amended message");
	CHECK(revisions[1].subject == "base");
}

TEST_CASE("commit: amend with staged changes", "[integration][commit]")
{
	TestRepo repo;
	repo.commit("c1", {{"a.txt", "1\n"}});
	repo.write_file("a.txt", "1\n2\n");
	repo.write_file("b.txt", "new\n");
	REQUIRE(stage(repo.repo(), {}));

	CommitOptions options;
	options.amend = true;
	Result<std::string> amended = commit(repo.repo(), "c1 amended", options);
	REQUIRE(amended);

	CHECK(status(repo.repo()).value().empty());
	auto revisions = log(repo.repo(), LogOptions{}).value();
	REQUIRE(revisions.size() == 1);
	CHECK(revisions[0].subject == "c1 amended");
	CHECK(revisions[0].parent_count == 0);
}

TEST_CASE("commit: amend requires an existing HEAD", "[integration][commit]")
{
	TestRepo repo;
	CommitOptions options;
	options.amend = true;
	CHECK_FALSE(commit(repo.repo(), "nothing to amend", options));
}
