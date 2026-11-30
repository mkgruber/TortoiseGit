// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the `git diff --numstat -z` parser.

#include "helpers.hpp"

#include "tgitcore/diff.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

/// NUL-terminated token: std::string construction from a literal stops
/// at the first embedded NUL, so tokens are built explicitly.
std::string tok(const char* token)
{
	return std::string{token} + std::string{'\0'};
}

} // namespace

TEST_CASE("numstat: empty input yields no entries", "[unit][diff]")
{
	CHECK(parse_numstat_z("").empty());
	CHECK(parse_numstat_z(std::string{'\0'}).empty());
}

TEST_CASE("numstat: simple record", "[unit][diff]")
{
	const auto entries = parse_numstat_z(tok("12\t34\tsource.cpp"));
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "source.cpp");
	CHECK(entries[0].added == 12);
	CHECK(entries[0].deleted == 34);
	CHECK_FALSE(entries[0].binary);
	CHECK(entries[0].orig_path.empty());
}

TEST_CASE("numstat: binary record", "[unit][diff]")
{
	const auto entries = parse_numstat_z(tok("-\t-\timage.png"));
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "image.png");
	CHECK(entries[0].binary);
	CHECK(entries[0].added == -1);
	CHECK(entries[0].deleted == -1);
}

TEST_CASE("numstat: rename record has the original path as next token", "[unit][diff]")
{
	// rename records in -z mode: empty path in the record, then the
	// ORIGINAL path, then the NEW path (each NUL-separated)
	const auto entries = parse_numstat_z(tok("3\t0\t") + tok("original.txt") + tok("renamed.txt"));
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].path == "renamed.txt");
	CHECK(entries[0].orig_path == "original.txt");
	CHECK(entries[0].added == 3);
	CHECK(entries[0].deleted == 0);
}

TEST_CASE("numstat: multiple records including binary", "[unit][diff]")
{
	const auto entries = parse_numstat_z(tok("1\t2\ta.txt") + tok("0\t0\tb.txt") + tok("-\t-\tbin.dat"));
	REQUIRE(entries.size() == 3);
	CHECK(entries[0].path == "a.txt");
	CHECK(entries[0].added == 1);
	CHECK(entries[0].deleted == 2);
	CHECK(entries[1].path == "b.txt");
	CHECK(entries[1].added == 0);
	CHECK(entries[1].deleted == 0);
	CHECK(entries[2].path == "bin.dat");
	CHECK(entries[2].binary);
}

TEST_CASE("numstat: paths with tabs in the record part are not misparsed", "[unit][diff]")
{
	// a path containing a tab cannot be a record: the first two fields
	// would need to be all digits or '-'
	const auto entries = parse_numstat_z(tok("not\ta\trecord.txt"));
	CHECK(entries.empty());
}

TEST_CASE("numstat: large counts", "[unit][diff]")
{
	const auto entries = parse_numstat_z(tok("123456\t789012\tbig.txt"));
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].added == 123456);
	CHECK(entries[0].deleted == 789012);
}
