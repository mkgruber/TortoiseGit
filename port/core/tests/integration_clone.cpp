// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: clone (local libgit2, CLI, dispatch, recursion).
// Hermetic: only local paths / bare repos, no network.

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/clone.hpp"
#include "tgitcore/log.hpp"

#include <filesystem>
#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("clone: local libgit2 clone with progress callback", "[integration][clone]")
{
	TestRepo source;
	source.commit("first", {{"a.txt", "one\n"}});
	source.commit("second", {{"b.txt", "two\n"}});

	TempDir dest;
	CloneOptions options;
	unsigned progress_calls = 0;
	options.progress = [&progress_calls](const std::string& line) {
		++progress_calls;
		CHECK(!line.empty());
	};

	Result<std::string> cloned = clone_local(source.workdir_path(), (dest.path() / "clone").string(), options);
	REQUIRE(cloned);
	CHECK(std::filesystem::exists(dest.path() / "clone" / "a.txt"));
	CHECK(std::filesystem::exists(dest.path() / "clone" / "b.txt"));
	CHECK(std::filesystem::exists(dest.path() / "clone" / ".git"));
	CHECK(cloned.value() == (dest.path() / "clone").string());
	CHECK(progress_calls >= 1); // transfer progress reported

	// the clone has the full history and the right HEAD
	Result<Repository> opened = Repository::open(cloned.value());
	REQUIRE(opened);
	auto revisions = log(opened.value(), LogOptions{}).value();
	REQUIRE(revisions.size() == 2);
	CHECK(revisions[0].subject == "second");
	CHECK_FALSE(opened.value().head_detached());
}

TEST_CASE("clone: URL classification and dispatch", "[integration][clone]")
{
	CHECK(is_local_clone_url("/some/path"));
	CHECK(is_local_clone_url("./relative/path"));
	CHECK(is_local_clone_url("file:///some/path"));
	CHECK_FALSE(is_local_clone_url("https://example.com/repo.git"));
	CHECK_FALSE(is_local_clone_url("http://example.com/repo.git"));
	CHECK_FALSE(is_local_clone_url("ssh://user@host/repo.git"));
	CHECK_FALSE(is_local_clone_url("git@github.com:org/repo.git"));
	CHECK_FALSE(is_local_clone_url("git://host/repo.git"));

	// clone() dispatches a bare local repo to the libgit2 path
	TestRepo source;
	source.commit("first", {{"a.txt", "one\n"}});
	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");
	source.run_git_expect_ok({"push", bare, "master"});

	CHECK(is_local_clone_url(bare));
	Result<std::string> local = clone(bare, (dir.path() / "local").string());
	REQUIRE(local);
	CHECK(std::filesystem::exists(dir.path() / "local" / "a.txt"));

	// the CLI path works against the same bare repo (forces the git CLI)
	Result<ProcessResult> via_cli = clone_via_cli(bare, (dir.path() / "cli").string(), CloneOptions{});
	REQUIRE(via_cli);
	CHECK(via_cli.value().exit_code == 0);
	CHECK(std::filesystem::exists(dir.path() / "cli" / "a.txt"));

	// cloning into an existing non-empty directory fails
	Result<std::string> blocked = clone(bare, (dir.path() / "local").string());
	CHECK_FALSE(blocked);

	// branch selection checks out the requested branch
	source.run_git_expect_ok({"branch", "topic"});
	source.run_git_expect_ok({"push", bare, "topic"});
	CloneOptions topic_options;
	topic_options.branch = "topic";
	Result<ProcessResult> topic = clone_via_cli(bare, (dir.path() / "topic").string(), topic_options);
	REQUIRE(topic);
	CHECK(topic.value().exit_code == 0);
	Result<Repository> topic_repo = Repository::open((dir.path() / "topic").string());
	REQUIRE(topic_repo);
	Result<std::string> branch = current_branch(topic_repo.value());
	REQUIRE(branch);
	CHECK(branch.value() == "topic");
}

TEST_CASE("clone: --recursive initializes submodules", "[integration][clone]")
{
	// a submodule source repository
	TestRepo sub_source;
	sub_source.commit("sub first", {{"s.txt", "sub\n"}});

	// a superproject that embeds it from the local path
	TestRepo super;
	super.commit("base", {{"a.txt", "one\n"}});
	super.run_git_expect_ok({"submodule", "add", sub_source.workdir_path(), "sub"});
	// `git submodule add` already staged .gitmodules and the gitlink
	super.run_git_expect_ok({"commit", "-m", "add submodule"});

	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");
	super.run_git_expect_ok({"push", bare, "master"});

	CloneOptions options;
	options.recursive = true;
	Result<std::string> cloned = clone(bare, (dir.path() / "clone").string(), options);
	REQUIRE(cloned);
	CHECK(std::filesystem::exists(dir.path() / "clone" / "a.txt")); // superproject file
	CHECK(std::filesystem::exists(dir.path() / "clone" / "sub" / "s.txt")); // submodule content
	CHECK(std::filesystem::exists(dir.path() / "clone" / "sub" / ".git"));

	// without --recursive the submodule worktree stays empty
	Result<std::string> plain = clone(bare, (dir.path() / "plain").string());
	REQUIRE(plain);
	CHECK_FALSE(std::filesystem::exists(dir.path() / "plain" / "sub" / "s.txt"));
}
