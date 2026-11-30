// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for config key validation and path resolution.

#include "helpers.hpp"

#include "tgitcore/config.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("config key validation", "[unit][config]")
{
	CHECK(valid_config_name("user.name"));
	CHECK(valid_config_name("core.autocrlf"));
	CHECK(valid_config_name("remote.origin.url")); // section.subsection.key
	CHECK(valid_config_name("sub.section.key.with.dots"));
	CHECK_FALSE(valid_config_name(""));
	CHECK_FALSE(valid_config_name("user")); // no key part
	CHECK_FALSE(valid_config_name(".name")); // empty section
	CHECK_FALSE(valid_config_name("user.")); // empty key
	CHECK_FALSE(valid_config_name(" user.name")); // leading whitespace
	CHECK_FALSE(valid_config_name("user.name ")); // trailing whitespace
}

TEST_CASE("global_config_path points into the hermetic test HOME", "[unit][config]")
{
	const std::string path = global_config_path();
	CHECK(path.find("tgitcore-test-home") != std::string::npos);
	CHECK(path.substr(path.size() - 11) == "/.gitconfig"); // 11 chars incl. '/'
}

TEST_CASE("invalid keys are rejected by set_config", "[unit][config]")
{
	TestRepo repo;
	CHECK_FALSE(set_config(repo.repo(), "nodot", "value", ConfigLevel::Repository));
	CHECK(set_config(repo.repo(), "user.name", "T Git", ConfigLevel::Repository));
}
