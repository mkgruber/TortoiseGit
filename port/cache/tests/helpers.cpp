// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "helpers.hpp"

#include <git2.h>

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

namespace tgittest
{

namespace
{

/// Redirects HOME to a temp dir and isolates the tests from the user's
/// real git config, created before main() (static initialization) and
/// removed after main() returns — the same pattern as port/core's test
/// helpers. libgit2 caches the global config search path at
/// git_libgit2_init() time, so the environment must be set before.
struct HermeticEnv
{
	std::filesystem::path home;

	HermeticEnv()
	{
		std::filesystem::path base = std::filesystem::temp_directory_path();
		static std::atomic<unsigned long> counter{0};
		home = base / ("tgitcache-test-home-" + std::to_string(static_cast<long>(::getpid())));
		std::filesystem::create_directories(home);

		::setenv("HOME", home.c_str(), 1);
		::setenv("GIT_CONFIG_NOSYSTEM", "1", 1);
		::setenv("GIT_TERMINAL_PROMPT", "0", 1);
		::setenv("LC_ALL", "C", 1);
		::unsetenv("XDG_CONFIG_HOME");
		::unsetenv("XDG_CONFIG_DIRS");

		git_libgit2_init();
	}

	~HermeticEnv()
	{
		git_libgit2_shutdown();
		std::error_code ec;
		std::filesystem::remove_all(home, ec);
	}
};

const HermeticEnv g_hermetic_env;

std::filesystem::path unique_dir(const char* prefix)
{
	static std::atomic<unsigned long> counter{0};
	std::filesystem::path base = std::filesystem::temp_directory_path();
	return base / (std::string{prefix} + "-" + std::to_string(static_cast<long>(::getpid())) + "-" + std::to_string(counter.fetch_add(1)));
}

} // namespace

TempDir::TempDir()
	: m_path{unique_dir("tgitcache-test")}
{
	std::filesystem::create_directories(m_path);
}

TempDir::~TempDir()
{
	std::error_code ec;
	std::filesystem::remove_all(m_path, ec);
}

TestRepo::TestRepo()
{
	git_repository* raw = nullptr;
	if (git_repository_init(&raw, m_dir.str().c_str(), 0) != 0)
	{
		const git_error* error = git_error_last();
		FAIL("git_repository_init failed: " << (error ? error->message : "?"));
	}
	git_repository_free(raw);

	tgitcore::Result<tgitcore::Repository> opened = tgitcore::Repository::open(m_dir.str());
	REQUIRE(opened);
	tgitcore::Repository repo = std::move(opened.value());

	REQUIRE(tgitcore::set_config(repo, "user.name", "T Git", tgitcore::ConfigLevel::Repository));
	REQUIRE(tgitcore::set_config(repo, "user.email", "tgit@example.com", tgitcore::ConfigLevel::Repository));
	REQUIRE(tgitcore::set_config(repo, "commit.gpgsign", "false", tgitcore::ConfigLevel::Repository));

	// a real HEAD: one committed file (unborn HEAD repos are valid for
	// status, but the contract tests want a normal history)
	write_file("README.md", "# test\n");
	stage({});
	tgitcore::Result<std::string> hash = tgitcore::commit(repo, "initial");
	REQUIRE(hash);
}

TestRepo::~TestRepo() = default;

void TestRepo::write_file(const std::string& relpath, const std::string& content)
{
	std::filesystem::path full = std::filesystem::path(m_dir.str()) / relpath;
	std::filesystem::create_directories(full.parent_path());
	std::ofstream file{full, std::ios::binary | std::ios::trunc};
	file << content;
	REQUIRE(file.good());
}

void TestRepo::delete_file(const std::string& relpath)
{
	std::error_code ec;
	REQUIRE(std::filesystem::remove(std::filesystem::path(m_dir.str()) / relpath, ec));
}

bool TestRepo::file_exists(const std::string& relpath) const
{
	std::error_code ec;
	return std::filesystem::exists(std::filesystem::path(m_dir.str()) / relpath, ec);
}

std::string TestRepo::commit(const std::string& message, const std::vector<std::pair<std::string, std::string>>& files)
{
	for (const auto& [relpath, content] : files)
		write_file(relpath, content);
	stage({});
	tgitcore::Result<tgitcore::Repository> opened = tgitcore::Repository::open(m_dir.str());
	REQUIRE(opened);
	tgitcore::Result<std::string> hash = tgitcore::commit(opened.value(), message);
	REQUIRE(hash);
	return hash.value();
}

void TestRepo::stage(const std::vector<std::string>& paths)
{
	tgitcore::Result<tgitcore::Repository> opened = tgitcore::Repository::open(m_dir.str());
	REQUIRE(opened);
	REQUIRE(tgitcore::stage(opened.value(), paths));
}

std::vector<tgitcore::FileStatusEntry> TestRepo::direct_status()
{
	tgitcore::Result<tgitcore::Repository> opened = tgitcore::Repository::open(m_dir.str());
	REQUIRE(opened);
	tgitcore::Result<std::vector<tgitcore::FileStatusEntry>> entries = tgitcore::status(opened.value());
	REQUIRE(entries);
	return entries.value();
}

ScopedEnv::ScopedEnv()
{
	const std::string base = m_base.str();
	std::filesystem::create_directories(base + "/run");
	std::filesystem::create_directories(base + "/state");

	if (const char* old = std::getenv("XDG_RUNTIME_DIR"))
	{
		m_had_runtime = true;
		m_old_runtime = old;
	}
	if (const char* old = std::getenv("XDG_STATE_HOME"))
	{
		m_had_state = true;
		m_old_state = old;
	}
	::setenv("XDG_RUNTIME_DIR", (base + "/run").c_str(), 1);
	::setenv("XDG_STATE_HOME", (base + "/state").c_str(), 1);
}

ScopedEnv::~ScopedEnv()
{
	if (m_had_runtime)
		::setenv("XDG_RUNTIME_DIR", m_old_runtime.c_str(), 1);
	else
		::unsetenv("XDG_RUNTIME_DIR");
	if (m_had_state)
		::setenv("XDG_STATE_HOME", m_old_state.c_str(), 1);
	else
		::unsetenv("XDG_STATE_HOME");
}

std::string ScopedEnv::runtime_dir() const
{
	return m_base.str() + "/run";
}

std::string ScopedEnv::state_dir() const
{
	return m_base.str() + "/state";
}

std::string ScopedEnv::make_dir(const char* prefix) const
{
	std::filesystem::path dir = unique_dir(prefix);
	std::filesystem::create_directories(dir);
	return dir.string();
}

std::string bin_dir()
{
	if (const char* override_dir = std::getenv("TGITCACHE_BIN_DIR"))
		if (*override_dir)
			return override_dir;
	return ".";
}

} // namespace tgittest
