// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the `git status --porcelain=v2 -z` parser.

#include "helpers.hpp"

#include "tgitcore/status.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

/// NUL-terminated record: std::string must be built with an explicit
/// length, otherwise construction from a literal stops at the first NUL.
std::string rec(const char* record)
{
	return std::string{record} + std::string{'\0'};
}

} // namespace

TEST_CASE("porcelain v2: empty input yields no entries", "[unit][status]")
{
	CHECK(parse_porcelain_v2_z("").empty());
	CHECK(parse_porcelain_v2_z(std::string{'\0'}).empty());
}

TEST_CASE("porcelain v2: modified record", "[unit][status]")
{
	const std::string data = rec("1 M. N... 100644 100644 100644 1234567 1234567 modified.txt");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "modified.txt");
	CHECK(entries[0].x == 'M');
	CHECK(entries[0].y == ' ');
	CHECK(entries[0].orig_path.empty());
	CHECK(entries[0].staged());
	CHECK_FALSE(entries[0].unmerged());
	CHECK_FALSE(entries[0].untracked());
	CHECK_FALSE(entries[0].ignored());
}

TEST_CASE("porcelain v2: porcelain '.' is normalized to a space", "[unit][status]")
{
	const std::string data = rec("1 .M N... 100644 100644 100644 1234567 1234567 file.txt");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].x == ' ');
	CHECK(entries[0].y == 'M');
	CHECK_FALSE(entries[0].staged());
}

TEST_CASE("porcelain v2: rename record carries the original path", "[unit][status]")
{
	const std::string data = rec("2 R. N... 100644 100644 100644 1111111 2222222 R100 new.txt")
		+ rec("old.txt")
		+ rec("1 A. N... 000000 100644 100644 0000000 1234567 other.txt");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].path == "new.txt");
	CHECK(entries[0].orig_path == "old.txt");
	CHECK(entries[0].x == 'R');
	CHECK(entries[0].y == ' ');
	CHECK(entries[1].path == "other.txt");
	CHECK(entries[1].x == 'A');
	CHECK(entries[1].orig_path.empty());
}

TEST_CASE("porcelain v2: unmerged record", "[unit][status]")
{
	const std::string data = rec("u UU N... 100644 100644 100644 100644 1111111 2222222 3333333 conflicted.txt");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "conflicted.txt");
	CHECK(entries[0].x == 'U');
	CHECK(entries[0].y == 'U');
	CHECK(entries[0].unmerged());
}

TEST_CASE("porcelain v2: both-added conflict", "[unit][status]")
{
	const std::string data = rec("u AA N... 000000 100644 100644 100644 1111111 2222222 3333333 both.txt");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].unmerged());
}

TEST_CASE("porcelain v2: untracked and ignored records", "[unit][status]")
{
	const std::string data = rec("? untracked.txt") + rec("! ignored.log");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].path == "untracked.txt");
	CHECK(entries[0].untracked());
	CHECK(entries[0].x == '?');
	CHECK(entries[0].y == '?');
	CHECK_FALSE(entries[0].staged());
	CHECK(entries[1].path == "ignored.log");
	CHECK(entries[1].ignored());
}

TEST_CASE("porcelain v2: paths with spaces are kept intact", "[unit][status]")
{
	const std::string data = rec("1 M. N... 100644 100644 100644 1111111 2222222 my file with spaces.txt");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "my file with spaces.txt");
}

TEST_CASE("porcelain v2: garbage records are skipped", "[unit][status]")
{
	const std::string data = rec("garbage") + rec("") + rec("xx not a record")
		+ rec("1 M. N... 100644 100644 100644 1111111 2222222 good.txt");
	const auto entries = parse_porcelain_v2_z(data);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "good.txt");
}

TEST_CASE("porcelain v2: mixed worktree and index state flags", "[unit][status]")
{
	SECTION("staged and unstaged changes")
	{
		FileStatusEntry entry{};
		entry.x = 'M';
		entry.y = 'M';
		CHECK(entry.staged());
		CHECK(entry.unmerged() == false);
	}
	SECTION("untracked is neither staged nor unmerged")
	{
		FileStatusEntry entry{};
		entry.x = '?';
		entry.y = '?';
		CHECK_FALSE(entry.staged());
		CHECK_FALSE(entry.unmerged());
		CHECK(entry.untracked());
	}
	SECTION("typechange staged")
	{
		FileStatusEntry entry{};
		entry.x = 'T';
		entry.y = ' ';
		CHECK(entry.staged());
	}
}
