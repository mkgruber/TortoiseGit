// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/commit.hpp"
#include "tgitcore/index.hpp"
#include "tgitcore/status.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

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

std::string head_hash(TestRepo& repo)
{
	return repo.run_git_expect_ok({"rev-parse", "HEAD"}).out.substr(0, 40);
}

void write_file(const std::filesystem::path& path, const std::string& content)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream file{path, std::ios::binary};
	file << content;
	REQUIRE(file.good());
}

std::vector<std::string> staged_paths(const Repository& repository)
{
	Result<std::vector<FileStatusEntry>> entries = staged_files(repository);
	REQUIRE(entries);
	std::vector<std::string> paths;
	for (const FileStatusEntry& entry : entries.value())
		paths.push_back(entry.path);
	std::sort(paths.begin(), paths.end());
	return paths;
}

} // namespace

TEST_CASE("repository init creates worktree and bare repositories", "[integration][repo][init]")
{
	TempDir dir;

	SECTION("nested worktree with an initial branch")
	{
		const std::filesystem::path path = dir.path() / "nested" / "repo";
		repo::InitOptions options;
		options.initial_branch = "main";
		Result<Repository> initialized = repo::init(path.string(), options);
		REQUIRE(initialized);
		CHECK(initialized.value().valid());
		CHECK_FALSE(initialized.value().is_bare());
		CHECK(initialized.value().head_unborn());
		CHECK(initialized.value().workdir() == path.string() + "/");
		CHECK(std::filesystem::exists(path / ".git" / "HEAD"));
		CHECK(current_branch(initialized.value()).value() == "main");
		CHECK(repo::find_root(path.string()).value() == path.string());
	}

	SECTION("bare repository")
	{
		const std::filesystem::path path = dir.path() / "bare.git";
		repo::InitOptions options;
		options.bare = true;
		options.initial_branch = "trunk";
		Result<Repository> initialized = repo::init(path.string(), options);
		REQUIRE(initialized);
		CHECK(initialized.value().is_bare());
		CHECK(initialized.value().workdir().empty());
		CHECK(initialized.value().gitdir() == path.string() + "/");
		CHECK(current_branch(initialized.value()).value() == "trunk");
	}
}

TEST_CASE("repository init rejects invalid arguments", "[integration][repo][init]")
{
	TempDir dir;
	CHECK(repo::init("").error().kind == ErrorKind::InvalidArgument);

	for (const char* branch : {"bad..branch", "-bad", "refs/tags/v1"})
	{
		repo::InitOptions options;
		options.initial_branch = branch;
		const std::filesystem::path path = dir.path() / "invalid";
		Result<Repository> initialized = repo::init(path.string(), options);
		CHECK_FALSE(initialized);
		CHECK(initialized.error().kind == ErrorKind::InvalidArgument);
		CHECK_FALSE(std::filesystem::exists(path));
	}
}

TEST_CASE("index add handles recursive pathspecs and deletions", "[integration][index]")
{
	TestRepo repo;
	repo.commit("base", {{"modified.txt", "old\n"}, {"deleted.txt", "delete\n"}, {"dir/old.txt", "old\n"}});
	repo.write_file("modified.txt", "new\n");
	repo.delete_file("deleted.txt");
	repo.write_file("dir/new.txt", "new\n");
	repo.write_file("untracked.txt", "untracked\n");

	REQUIRE(add_paths(repo.repo(), {"modified.txt", "deleted.txt", "dir"}));
	const std::vector<std::string> expected_staged{"deleted.txt", "dir/new.txt", "modified.txt"};
	CHECK(staged_paths(repo.repo()) == expected_staged);

	Result<std::vector<FileStatusEntry>> entries = status(repo.repo());
	REQUIRE(entries);
	bool found_untracked = false;
	for (const FileStatusEntry& entry : entries.value())
		if (entry.path == "untracked.txt")
			found_untracked = entry.untracked();
	CHECK(found_untracked);

	REQUIRE(add_paths(repo.repo()));
	Result<std::vector<FileStatusEntry>> all_staged = status(repo.repo());
	REQUIRE(all_staged);
	for (const FileStatusEntry& entry : all_staged.value())
		CHECK(entry.staged());

	Result<ProcessResult> missing = add_paths(repo.repo(), {"missing.txt"});
	CHECK_FALSE(missing);
	CHECK(missing.error().kind == ErrorKind::ProcessError);
	CHECK(add_paths(repo.repo(), {"../outside.txt"}).error().kind == ErrorKind::InvalidArgument);
}

TEST_CASE("index remove honors cached and force modes", "[integration][index]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "a\n"}, {"dir/b.txt", "b\n"}});

	SECTION("worktree and index")
	{
		REQUIRE(remove_paths(repo.repo(), {"a.txt"}));
		CHECK_FALSE(repo.file_exists("a.txt"));
		CHECK(staged_paths(repo.repo()) == std::vector<std::string>{"a.txt"});
	}

	SECTION("cached directory followed by path-limited mixed reset")
	{
		RemoveOptions options;
		options.index_only = true;
		CHECK_FALSE(remove_paths(repo.repo(), {"dir"}, options));
		options.recursive = true;
		REQUIRE(remove_paths(repo.repo(), {"dir"}, options));
		CHECK(repo.file_exists("dir/b.txt"));
		CHECK(staged_paths(repo.repo()) == std::vector<std::string>{"dir/b.txt"});

		REQUIRE(reset_repository(repo.repo(), ResetMode::Mixed, "HEAD", {"dir"}));
		CHECK(staged_paths(repo.repo()).empty());
		CHECK(status(repo.repo()).value().empty());
	}

	SECTION("modified files require force")
	{
		repo.write_file("a.txt", "changed\n");
		Result<ProcessResult> refused = remove_paths(repo.repo(), {"a.txt"});
		CHECK_FALSE(refused);
		CHECK(refused.error().kind == ErrorKind::ProcessError);
		CHECK(repo.file_exists("a.txt"));

		RemoveOptions options;
		options.force = true;
		REQUIRE(remove_paths(repo.repo(), {"a.txt"}, options));
		CHECK_FALSE(repo.file_exists("a.txt"));
	}

	SECTION("unsafe and empty path lists are rejected")
	{
		CHECK(remove_paths(repo.repo(), {}).error().kind == ErrorKind::InvalidArgument);
		CHECK(remove_paths(repo.repo(), {"../a.txt"}).error().kind == ErrorKind::InvalidArgument);
		CHECK(remove_paths(repo.repo(), {repo.workdir_path() + "/a.txt"}).error().kind == ErrorKind::InvalidArgument);
		CHECK(remove_paths(repo.repo(), {".git/config"}).error().kind == ErrorKind::InvalidArgument);
		CHECK(repo.file_exists("a.txt"));
	}
}

TEST_CASE("index reset supports soft mixed hard and path limits", "[integration][index]")
{
	TestRepo repo;
	const std::string first = repo.commit("first", {{"a.txt", "one\n"}});
	const std::string second = repo.commit("second", {{"a.txt", "two\n"}, {"b.txt", "two\n"}});
	CHECK(first != second);

	SECTION("soft then mixed then hard")
	{
		REQUIRE(reset_repository(repo.repo(), ResetMode::Soft, first));
		CHECK(head_hash(repo) == first);
		CHECK(repo.read_file("a.txt") == "two\n");
		CHECK_FALSE(staged_paths(repo.repo()).empty());

		REQUIRE(reset_repository(repo.repo(), ResetMode::Mixed, "HEAD"));
		CHECK(head_hash(repo) == first);
		CHECK(repo.read_file("a.txt") == "two\n");
		CHECK(staged_paths(repo.repo()).empty());

		REQUIRE(reset_repository(repo.repo(), ResetMode::Hard, "HEAD"));
		CHECK(repo.read_file("a.txt") == "one\n");
		CHECK(repo.file_exists("b.txt"));
		Result<std::vector<FileStatusEntry>> remaining = status(repo.repo());
		REQUIRE(remaining);
		REQUIRE(remaining.value().size() == 1);
		CHECK(remaining.value()[0].path == "b.txt");
		CHECK(remaining.value()[0].untracked());
		repo.delete_file("b.txt");
		CHECK(status(repo.repo()).value().empty());
	}

	SECTION("path-limited reset only changes the index")
	{
		repo.write_file("a.txt", "three\n");
		REQUIRE(stage(repo.repo(), {"a.txt"}));
		REQUIRE(reset_repository(repo.repo(), ResetMode::Mixed, "HEAD", {"a.txt"}));
		CHECK(staged_paths(repo.repo()).empty());
		CHECK(repo.read_file("a.txt") == "three\n");
		CHECK(head_hash(repo) == second);

		CHECK(reset_repository(repo.repo(), ResetMode::Soft, "HEAD", {"a.txt"}).error().kind == ErrorKind::InvalidArgument);
		CHECK(reset_repository(repo.repo(), ResetMode::Hard, "HEAD", {"a.txt"}).error().kind == ErrorKind::InvalidArgument);
		CHECK(reset_repository(repo.repo(), ResetMode::Mixed, "does-not-exist").error().kind == ErrorKind::ProcessError);
	}
}

TEST_CASE("cli init add remove and reset", "[integration][cli][index]")
{
	if (!cli_available())
		SKIP("tgit CLI not built (TGITCORE_BUILD_CLI=OFF)");

	TempDir dir;
	const std::filesystem::path path = dir.path() / "repo";
	ProcessResult initialized = run_cli({"init", path.string(), "--initial-branch", "main", "--porcelain"}, dir.str());
	REQUIRE(initialized.exit_code == 0);
	CHECK(initialized.out.find("\"bare\":false") != std::string::npos);
	CHECK(initialized.out.find("\"branch\":\"main\"") != std::string::npos);

	REQUIRE(run_cli({"config", "set", "user.name", "T Git"}, path.string()).exit_code == 0);
	REQUIRE(run_cli({"config", "set", "user.email", "tgit@example.com"}, path.string()).exit_code == 0);
	write_file(path / "file.txt", "one\n");

	ProcessResult added = run_cli({"add", "--", "file.txt", "--porcelain"}, path.string());
	REQUIRE(added.exit_code == 0);
	CHECK(added.out.find("\"command\":\"add\"") != std::string::npos);
	CHECK(added.out.find("\"paths\":[\"file.txt\"]") != std::string::npos);
	REQUIRE(run_cli({"commit", "-m", "initial"}, path.string()).exit_code == 0);

	write_file(path / "file.txt", "two\n");
	ProcessResult hard = run_cli({"reset", "--hard", "--porcelain"}, path.string());
	REQUIRE(hard.exit_code == 0);
	CHECK(hard.out.find("\"mode\":\"hard\"") != std::string::npos);
	std::ifstream restored{path / "file.txt", std::ios::binary};
	const std::string restored_content{std::istreambuf_iterator<char>{restored}, std::istreambuf_iterator<char>{}};
	CHECK(restored_content == "one\n");

	ProcessResult cached = run_cli({"remove", "--cached", "file.txt", "--porcelain"}, path.string());
	REQUIRE(cached.exit_code == 0);
	CHECK(cached.out.find("\"cached\":true") != std::string::npos);
	CHECK(std::filesystem::exists(path / "file.txt"));
	Result<Repository> repository = Repository::open(path.string());
	REQUIRE(repository);
	CHECK(staged_paths(repository.value()) == std::vector<std::string>{"file.txt"});

	REQUIRE(run_cli({"reset", "--", "file.txt", "--porcelain"}, path.string()).exit_code == 0);
	CHECK(staged_paths(repository.value()).empty());
	ProcessResult removed = run_cli({"remove", "file.txt", "--porcelain"}, path.string());
	REQUIRE(removed.exit_code == 0);
	CHECK_FALSE(std::filesystem::exists(path / "file.txt"));

	CHECK(run_cli({"init", (dir.path() / "bad").string(), "--initial-branch", "bad..branch"}, dir.str()).exit_code == 2);
	CHECK(run_cli({"init", (dir.path() / "empty").string(), "--initial-branch="}, dir.str()).exit_code == 2);
	CHECK(run_cli({"add"}, path.string()).exit_code == 2);
	CHECK(run_cli({"add", "missing.txt"}, path.string()).exit_code == 1);
	CHECK(run_cli({"remove"}, path.string()).exit_code == 2);
	CHECK(run_cli({"reset", "--hard", "--", "file.txt"}, path.string()).exit_code == 2);
	CHECK(run_cli({"reset", ""}, path.string()).exit_code == 2);
	CHECK(run_cli({"reset", "does-not-exist"}, path.string()).exit_code == 1);
}
