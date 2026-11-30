// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the XDG path helpers and path canonicalization.

#include "helpers.hpp"

#include "tgitcache/paths.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace tgitcache;
using tgittest::TempDir;

namespace
{

class ScopedVar
{
public:
	ScopedVar(const char* name, const char* value)
		: m_name(name)
	{
		if (const char* old = std::getenv(name))
		{
			m_had = true;
			m_old = old;
		}
		if (value)
			::setenv(name, value, 1);
		else
			::unsetenv(name);
	}

	~ScopedVar() { restore(); }

	void restore()
	{
		if (m_had)
			::setenv(m_name, m_old.c_str(), 1);
		else
			::unsetenv(m_name);
		m_had = false;
	}

private:
	const char* m_name;
	std::string m_old;
	bool m_had = false;
};

std::filesystem::path make_dir(const char* prefix)
{
	static int counter = 0;
	std::filesystem::path dir = std::filesystem::temp_directory_path() / (std::string{prefix} + std::to_string(++counter));
	std::filesystem::create_directories(dir);
	return dir;
}

} // namespace

TEST_CASE("default paths follow XDG variables", "[paths]")
{
	ScopedVar runtime{"XDG_RUNTIME_DIR", "/xdg-run"};
	ScopedVar state{"XDG_STATE_HOME", "/xdg-state"};

	CHECK(paths::runtime_dir() == "/xdg-run");
	CHECK(paths::state_dir() == "/xdg-state");
	CHECK(paths::default_socket_path() == "/xdg-run/tgitcache/daemon.sock");
	CHECK(paths::default_registry_path() == "/xdg-state/tgitcache/registry.json");
	CHECK(paths::default_log_path() == "/xdg-state/tgitcache/daemon.log");
}

TEST_CASE("default paths fall back when XDG is unset", "[paths]")
{
	ScopedVar runtime{"XDG_RUNTIME_DIR", nullptr};
	ScopedVar state{"XDG_STATE_HOME", nullptr};

	const std::string runtime_dir = paths::runtime_dir();
	CHECK(runtime_dir.find("/tmp/tgitcache-") == 0);
	CHECK(paths::default_socket_path() == runtime_dir + "/tgitcache/daemon.sock");

	CHECK(paths::default_registry_path().find("/.local/state/tgitcache/registry.json") != std::string::npos);
}

TEST_CASE("canonicalize resolves symlinks and existing paths", "[paths]")
{
	TempDir dir;
	std::filesystem::path real = std::filesystem::path{dir.str()} / "real";
	std::filesystem::path link = std::filesystem::path{dir.str()} / "link";
	std::filesystem::create_directories(real / "sub");
	std::filesystem::create_symlink("real", link);

	CHECK(paths::canonicalize(link.string()) == real.string());
	CHECK(paths::canonicalize(real.string() + "/sub/..") == real.string());
	// existing file
	std::ofstream{real / "file.txt"} << "x";
	CHECK(paths::canonicalize(link.string() + "/file.txt") == (real / "file.txt").string());
}

TEST_CASE("canonicalize keeps missing tails on an existing ancestor", "[paths]")
{
	TempDir dir;
	const std::string base = paths::canonicalize(dir.str());

	CHECK(paths::canonicalize(dir.str() + "/gone/deeper.txt") == base + "/gone/deeper.txt");
	CHECK(paths::canonicalize(dir.str() + "/gone/") == base + "/gone");
}

TEST_CASE("strip_trailing_slash and is_inside", "[paths]")
{
	CHECK(paths::strip_trailing_slash("/a/b/") == "/a/b");
	CHECK(paths::strip_trailing_slash("/") == "/");
	CHECK(paths::strip_trailing_slash("plain") == "plain");

	CHECK(paths::is_inside("/work", "/work"));
	CHECK(paths::is_inside("/work", "/work/sub/file"));
	CHECK_FALSE(paths::is_inside("/work", "/workplace"));
	CHECK_FALSE(paths::is_inside("/work", "/other"));
}

TEST_CASE("ensure_parent_dirs creates missing directories", "[paths]")
{
	TempDir dir;
	const std::string target = dir.str() + "/a/b/c/registry.json";
	CHECK(paths::ensure_parent_dirs(target));
	std::ofstream{target} << "{}";
	CHECK(std::filesystem::exists(target));
}
