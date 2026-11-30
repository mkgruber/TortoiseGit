// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Shared fixtures for the tgitcore test suite: a hermetic environment (all
// tests run against temporary repositories and a temporary HOME — they
// never touch the user's real repositories or global git config).

#pragma once

#include "tgitcore/commit.hpp"
#include "tgitcore/error.hpp"
#include "tgitcore/process.hpp"
#include "tgitcore/repo.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace tgittest
{

/// RAII temporary directory (unique name, removed recursively).
class TempDir
{
public:
	TempDir();
	~TempDir();
	TempDir(const TempDir&) = delete;
	TempDir& operator=(const TempDir&) = delete;

	const std::filesystem::path& path() const { return m_path; }
	std::string str() const { return m_path.string(); }

private:
	std::filesystem::path m_path;
};

/// A real git repository created in a TempDir (libgit2 init), with
/// repo-local user.name/user.email set, opened as tgitcore::Repository.
class TestRepo
{
public:
	TestRepo();
	~TestRepo();
	TestRepo(const TestRepo&) = delete;
	TestRepo& operator=(const TestRepo&) = delete;

	const tgitcore::Repository& repo() const { return m_repo; }
	/// Worktree root with trailing slash (libgit2 convention).
	std::string workdir() const { return m_repo.workdir(); }
	std::string workdir_path() const { return m_dir.str(); }

	/// Creates a file (parent directories created), contents as given.
	void write_file(const std::string& relpath, const std::string& content);
	void delete_file(const std::string& relpath);
	bool file_exists(const std::string& relpath) const;
	std::string read_file(const std::string& relpath) const;

	/// Writes the files, stages exactly them and commits. Returns the hash.
	std::string commit(const std::string& message, const std::vector<std::pair<std::string, std::string>>& files = {});

	/// Runs the git CLI in the worktree; fails the test unless it exits 0.
	tgitcore::ProcessResult run_git_expect_ok(const std::vector<std::string>& args);

	/// Current branch name (REQUIREd to be readable).
	std::string current_branch_name();

private:
	TempDir m_dir;
	tgitcore::Repository m_repo;
};

/// Initializes a bare repository with the git CLI (as the "origin" for
/// offline fetch/push tests).
std::string init_bare_repo(const std::filesystem::path& dir);

/// Path of the tgit CLI binary for integration tests: $TGITCORE_CLI_PATH
/// when set, otherwise "./tgit" (CTest runs tests from the build dir).
/// Empty when the CLI was not built.
std::string cli_binary();

/// The hermetic test HOME (see helpers.cpp).
std::string test_home();

} // namespace tgittest
