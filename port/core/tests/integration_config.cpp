// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: configuration get/set/unset on repo and global level
// (hermetic HOME — the user's real global config is never touched).

#include "helpers.hpp"

#include "tgitcore/config.hpp"

#include <filesystem>
#include <fstream>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("config: repo-level round trip", "[integration][config]")
{
	TestRepo repo;
	REQUIRE(set_config(repo.repo(), "test.value", "hello", ConfigLevel::Repository));

	Result<std::optional<std::string>> value = get_config(repo.repo(), "test.value");
	REQUIRE(value);
	REQUIRE(value.value().has_value());
	CHECK(value.value().value() == "hello");

	// cross-check with the git CLI
	tgitcore::ProcessResult cli = repo.run_git_expect_ok({"config", "test.value"});
	CHECK(cli.out == "hello\n");
}

TEST_CASE("config: repo level wins over global", "[integration][config]")
{
	REQUIRE(set_config(Repository{}, "tgitcore.precedence", "global-value", ConfigLevel::Global));
	REQUIRE(get_global_config("tgitcore.precedence").value().value() == "global-value");

	TestRepo repo;
	REQUIRE(set_config(repo.repo(), "tgitcore.precedence", "repo-value", ConfigLevel::Repository));

	CHECK(get_config(repo.repo(), "tgitcore.precedence").value().value() == "repo-value");

	REQUIRE(unset_config(repo.repo(), "tgitcore.precedence", ConfigLevel::Repository));
	CHECK(get_config(repo.repo(), "tgitcore.precedence").value().value() == "global-value");
}

TEST_CASE("config: unset removes the key", "[integration][config]")
{
	TestRepo repo;
	REQUIRE(set_config(repo.repo(), "tgitcore.temp", "x", ConfigLevel::Repository));
	REQUIRE(unset_config(repo.repo(), "tgitcore.temp", ConfigLevel::Repository));

	Result<std::optional<std::string>> gone = get_config(repo.repo(), "tgitcore.temp");
	REQUIRE(gone);
	CHECK_FALSE(gone.value().has_value());

	CHECK_FALSE(unset_config(repo.repo(), "tgitcore.temp", ConfigLevel::Repository)); // not set
	CHECK(unset_config(repo.repo(), "tgitcore.temp", ConfigLevel::Repository).error().kind == ErrorKind::NotFound);
}

TEST_CASE("config: missing key reads as nullopt", "[integration][config]")
{
	TestRepo repo;
	Result<std::optional<std::string>> missing = get_config(repo.repo(), "tgitcore.missing");
	REQUIRE(missing);
	CHECK_FALSE(missing.value().has_value());
}

TEST_CASE("config: global level writes into the hermetic HOME", "[integration][config]")
{
	const std::string global_path = test_home() + "/.gitconfig";
	REQUIRE(set_config(Repository{}, "tgitcore.global", "written", ConfigLevel::Global));
	CHECK(std::filesystem::exists(global_path));

	Result<std::optional<std::string>> value = get_global_config("tgitcore.global");
	REQUIRE(value);
	REQUIRE(value.value().has_value());
	CHECK(value.value().value() == "written");

	REQUIRE(unset_config(Repository{}, "tgitcore.global", ConfigLevel::Global));
	CHECK_FALSE(get_global_config("tgitcore.global").value().has_value());
}

TEST_CASE("config: get respects all levels like git", "[integration][config]")
{
	TestRepo repo;
	// user.name was set repo-locally by the fixture
	CHECK(get_config(repo.repo(), "user.name").value().value() == "T Git");
}
