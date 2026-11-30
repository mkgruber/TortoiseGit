// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests pinning the contract output: tgitcache status must render
// byte-identical JSON to `tgit status --porcelain` (ROADMAP-PHASE2.md
// §5.2) — the exact strings below mirror port/core/cli/tgit.cpp.

#include "helpers.hpp"

#include "tgitcache/status_format.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace tgitcache;
using tgitcore::FileStatusEntry;

namespace
{

FileStatusEntry make_entry(const std::string& path, char x, char y, const std::string& orig = {})
{
	FileStatusEntry entry;
	entry.path = path;
	entry.x = x;
	entry.y = y;
	entry.orig_path = orig;
	return entry;
}

} // namespace

TEST_CASE("status entries render like tgit --porcelain objects", "[status_format]")
{
	// {"path":"a.txt","x":32,"y":77,"staged":false,"unmerged":false}
	// x/y are the ASCII codes (' '=32, 'M'=77, 'A'=65, 'D'=68, '?'=63, 'U'=85)
	CHECK(status_format::entry_to_line(make_entry("a.txt", ' ', 'M'))
		== R"({"path":"a.txt","x":32,"y":77,"staged":false,"unmerged":false})");
	CHECK(status_format::entry_to_line(make_entry("b.txt", 'A', ' '))
		== R"({"path":"b.txt","x":65,"y":32,"staged":true,"unmerged":false})");
	CHECK(status_format::entry_to_line(make_entry("c.txt", '?', '?'))
		== R"({"path":"c.txt","x":63,"y":63,"staged":false,"unmerged":false})");
	// conflicts: x='U' counts as staged per FileStatusEntry::staged()
	// (x not in ' !?'), unmerged is set — identical to tgit's rendering
	CHECK(status_format::entry_to_line(make_entry("d.txt", 'U', 'U'))
		== R"({"path":"d.txt","x":85,"y":85,"staged":true,"unmerged":true})");

	// origPath appears only when non-empty, between y and staged
	CHECK(status_format::entry_to_line(make_entry("new.txt", 'R', ' ', "old.txt"))
		== R"({"path":"new.txt","x":82,"y":32,"origPath":"old.txt","staged":true,"unmerged":false})");
}

TEST_CASE("status arrays render the tgit JsonArray shape", "[status_format]")
{
	// empty status prints "[]\n" — identical to tgit
	CHECK(status_format::render_array({}) == "[]\n");

	const std::string two = status_format::render_array({
		make_entry("a.txt", ' ', 'M'),
		make_entry("b.txt", 'A', ' '),
	});
	CHECK(two ==
		"[\n"
		"  {\"path\":\"a.txt\",\"x\":32,\"y\":77,\"staged\":false,\"unmerged\":false},\n"
		"  {\"path\":\"b.txt\",\"x\":65,\"y\":32,\"staged\":true,\"unmerged\":false}\n"
		"]\n");
}

TEST_CASE("status rendering escapes paths like tgit", "[status_format]")
{
	// quotes, backslashes, control characters — json escaping identical
	// to libtgitcore (port/core/cli/json.hpp)
	CHECK(status_format::entry_to_line(make_entry("wei\"rd\\name", 'M', ' '))
		== R"({"path":"wei\"rd\\name","x":77,"y":32,"staged":true,"unmerged":false})");
	CHECK(status_format::entry_to_line(make_entry(std::string{"tab\tchar"}, ' ', 'M'))
		== R"({"path":"tab\tchar","x":32,"y":77,"staged":false,"unmerged":false})");
}

TEST_CASE("unmerged entries map per the FileStatusEntry contract", "[status_format]")
{
	CHECK(make_entry("x", 'U', 'U').unmerged());
	CHECK(make_entry("x", 'A', 'A').unmerged());
	CHECK(make_entry("x", 'D', 'D').unmerged());
	CHECK(make_entry("x", 'D', 'U').unmerged());
	CHECK_FALSE(make_entry("x", 'M', ' ').unmerged());
	CHECK_FALSE(make_entry("x", '?', '?').unmerged());
}
