// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Shared fixtures for the tgitcache test suite. Hermetic: everything runs
// inside temporary directories (temp HOME, temp repos, temp sockets and
// registry files); the tests never touch the user's real repositories,
// git config, or a running daemon.

#pragma once

#include "tgitcore/commit.hpp"
#include "tgitcore/config.hpp"
#include "tgitcore/error.hpp"
#include "tgitcore/repo.hpp"
#include "tgitcore/status.hpp"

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
/// repo-local user.name/user.email set and a first commit on master.
class TestRepo
{
public:
	TestRepo();
	~TestRepo();
	TestRepo(const TestRepo&) = delete;
	TestRepo& operator=(const TestRepo&) = delete;

	/// Worktree root (canonical, no trailing slash).
	std::string root() const { return m_dir.str(); }

	void write_file(const std::string& relpath, const std::string& content);
	void delete_file(const std::string& relpath);
	bool file_exists(const std::string& relpath) const;

	/// Writes the files, stages everything and commits. Returns the hash.
	std::string commit(const std::string& message, const std::vector<std::pair<std::string, std::string>>& files = {});

	/// Stages the given paths (empty = all, like `git add -A`).
	void stage(const std::vector<std::string>& paths);

	/// Current status via libtgitcore directly (independent of the
	/// daemon) — the reference for equivalence assertions.
	std::vector<tgitcore::FileStatusEntry> direct_status();

private:
	TempDir m_dir;
};

/// Redirects XDG_RUNTIME_DIR and XDG_STATE_HOME into a unique TempDir for
/// the duration of a test (restored on destruction), so socket/registry/
/// log paths land in the test sandbox.
class ScopedEnv
{
public:
	ScopedEnv();
	~ScopedEnv();

	ScopedEnv(const ScopedEnv&) = delete;
	ScopedEnv& operator=(const ScopedEnv&) = delete;

	/// <base>/run — use as XDG_RUNTIME_DIR (a socket lands under it).
	std::string runtime_dir() const;
	/// <base>/state — XDG_STATE_HOME.
	std::string state_dir() const;

	/// A fresh unique directory under the sandbox base.
	std::string make_dir(const char* prefix) const;

private:
	TempDir m_base;
	std::string m_old_runtime;
	std::string m_old_state;
	bool m_had_runtime = false;
	bool m_had_state = false;
};

/// Path of the tgitcache CLI/daemon binaries for tests that spawn real
/// processes: $TGITCACHE_BIN_DIR when set, otherwise the current build
/// directory (CTest runs tests from the build dir).
std::string bin_dir();

} // namespace tgittest
