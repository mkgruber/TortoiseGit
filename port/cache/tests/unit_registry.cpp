// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the persistent worktree registry: add/remove/persist/
// reload, LRU capping, longest-prefix lookup, corrupt-file recovery.

#include "helpers.hpp"

#include "tgitcache/registry.hpp"

#include <catch2/catch_test_macros.hpp>

#include <fstream>

using namespace tgitcache;
using tgittest::TempDir;

namespace
{

std::string read_file(const std::string& path)
{
	std::ifstream file{path, std::ios::binary};
	return std::string{std::istreambuf_iterator<char>{file}, {}};
}

void write_file_raw(const std::string& path, const std::string& content)
{
	std::ofstream file{path, std::ios::binary | std::ios::trunc};
	file << content;
}

} // namespace

TEST_CASE("registry starts empty when the file does not exist", "[registry]")
{
	TempDir dir;
	const std::string path = dir.str() + "/registry.json";
	Registry registry{path};
	CHECK(registry.entries().empty());
	CHECK(registry.find("/nothing") == nullptr);
	CHECK(registry.find_containing("/nothing/deep") == nullptr);
}

TEST_CASE("registry add persists and survives reload", "[registry]")
{
	TempDir dir;
	const std::string path = dir.str() + "/registry.json";

	{
		Registry registry{path};
		auto [entry, already] = registry.add("/home/capy/repo1");
		CHECK_FALSE(already);
		CHECK(entry.path == "/home/capy/repo1");
		CHECK(entry.id == Registry::make_id("/home/capy/repo1"));
		CHECK(entry.id.size() == 16);

		auto [same, again] = registry.add("/home/capy/repo1");
		CHECK(again);
		CHECK(same.id == entry.id);
	}

	Registry reloaded{path};
	REQUIRE(reloaded.entries().size() == 1);
	CHECK(reloaded.entries()[0].path == "/home/capy/repo1");
	CHECK(reloaded.entries()[0].id == Registry::make_id("/home/capy/repo1"));
	CHECK(reloaded.find("/home/capy/repo1") != nullptr);
}

TEST_CASE("registry remove frees the entry and persists", "[registry]")
{
	TempDir dir;
	const std::string path = dir.str() + "/registry.json";

	Registry registry{path};
	registry.add("/a");
	registry.add("/b");
	REQUIRE(registry.entries().size() == 2);

	CHECK(registry.remove("/a"));
	CHECK(registry.entries().size() == 1);
	CHECK(registry.find("/a") == nullptr);
	CHECK(registry.find("/b") != nullptr);

	Registry reloaded{path};
	CHECK(reloaded.entries().size() == 1);
	CHECK(reloaded.entries()[0].path == "/b");

	CHECK_FALSE(registry.remove("/gone")); // unknown → false
}

TEST_CASE("registry find_containing picks the longest prefix", "[registry]")
{
	TempDir dir;
	Registry registry{dir.str() + "/registry.json"};

	registry.add("/work");
	registry.add("/work/nested");

	CHECK(registry.find_containing("/work/nested/sub/file.txt")->path == "/work/nested");
	CHECK(registry.find_containing("/work/other/file.txt")->path == "/work");
	CHECK(registry.find_containing("/work")->path == "/work");
	CHECK(registry.find_containing("/home/elsewhere") == nullptr);
	// prefix must be a directory boundary
	CHECK(registry.find_containing("/workspace/file") == nullptr);
}

TEST_CASE("registry LRU caps the number of worktrees", "[registry]")
{
	TempDir dir;
	Registry registry{dir.str() + "/registry.json", 3};

	registry.add("/r1", 100);
	registry.add("/r2", 200);
	registry.add("/r3", 300);
	REQUIRE(registry.entries().size() == 3);

	// touch r1 so r2 becomes the least recently used, then overflow
	registry.add("/r1", 400);
	registry.add("/r4", 500);
	REQUIRE(registry.entries().size() == 3);
	CHECK(registry.find("/r2") == nullptr); // evicted: least recently used
	CHECK(registry.find("/r1") != nullptr);
	CHECK(registry.find("/r3") != nullptr);
	CHECK(registry.find("/r4") != nullptr);
}

TEST_CASE("registry recovers from a corrupt file", "[registry]")
{
	TempDir dir;
	const std::string path = dir.str() + "/registry.json";
	write_file_raw(path, "{ this is ] not json");

	Registry registry{path};
	CHECK(registry.entries().empty()); // corrupt file → empty registry

	// and the daemon can write a fresh one
	auto [entry, already] = registry.add("/recovered");
	CHECK_FALSE(already);
	Registry reloaded{path};
	REQUIRE(reloaded.entries().size() == 1);
	CHECK(reloaded.entries()[0].path == "/recovered");
}

TEST_CASE("registry file format is stable JSON", "[registry]")
{
	TempDir dir;
	const std::string path = dir.str() + "/registry.json";

	Registry registry{path};
	registry.add("/repo/a");
	const std::string content = read_file(path);

	INFO(content);
	REQUIRE_FALSE(content.empty());
	CHECK(content.find("\"version\":1") != std::string::npos);
	CHECK(content.find("\"worktrees\":[") != std::string::npos);
	CHECK(content.find("\"path\":\"/repo/a\"") != std::string::npos);
	CHECK(content.find("\"id\":\"" + Registry::make_id("/repo/a") + "\"") != std::string::npos);
}

TEST_CASE("registry make_id is stable and path-sensitive", "[registry]")
{
	CHECK(Registry::make_id("/a/b") == Registry::make_id("/a/b"));
	CHECK(Registry::make_id("/a/b") != Registry::make_id("/a/b/"));
	CHECK(Registry::make_id("/a/b") != Registry::make_id("/a/c"));
	CHECK(Registry::make_id("/a/b").size() == 16);
}
