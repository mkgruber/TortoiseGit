// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the CLI JSON writer.

#include "helpers.hpp"

#include "../cli/json.hpp"

#include <sstream>
#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("json escaping", "[unit][json]")
{
	CHECK(cli::json_escape("plain") == "plain");
	CHECK(cli::json_escape("a\"b") == "a\\\"b");
	CHECK(cli::json_escape("a\\b") == "a\\\\b");
	CHECK(cli::json_escape("line1\nline2") == "line1\\nline2");
	CHECK(cli::json_escape("tab\there") == "tab\\there");
	CHECK(cli::json_escape("cr\rlf") == "cr\\rlf");
	// note: "\x01" would swallow the following 'c' (hex escape), so the
	// control character is constructed explicitly
	CHECK(cli::json_escape("ctl" + std::string{'\x01'} + "char") == "ctl\\u0001char");
	CHECK(cli::json_escape("unicode äöü stays") == "unicode äöü stays");
}

TEST_CASE("json object rendering", "[unit][json]")
{
	cli::JsonObject object;
	object.add("name", "value");
	object.add_int("count", 42);
	object.add_bool("ok", true);
	object.add_bool("off", false);
	object.add_string_array("list", {"a", "b"});
	CHECK(object.str() == "{\"name\":\"value\",\"count\":42,\"ok\":true,\"off\":false,\"list\":[\"a\",\"b\"]}");
}

TEST_CASE("json array rendering", "[unit][json]")
{
	SECTION("empty array")
	{
		std::ostringstream stream;
		{
			cli::JsonArray array{stream};
		}
		CHECK(stream.str() == "[]\n");
	}

	SECTION("one element")
	{
		std::ostringstream stream;
		{
			cli::JsonArray array{stream};
			cli::JsonObject object;
			object.add("path", "a.txt");
			array.add(object);
		}
		CHECK(stream.str() == "[\n  {\"path\":\"a.txt\"}\n]\n");
	}

	SECTION("two elements")
	{
		std::ostringstream stream;
		{
			cli::JsonArray array{stream};
			cli::JsonObject a;
			a.add_int("n", 1);
			array.add(a);
			cli::JsonObject b;
			b.add_int("n", 2);
			array.add(b);
		}
		CHECK(stream.str() == "[\n  {\"n\":1},\n  {\"n\":2}\n]\n");
	}
}

TEST_CASE("json object with raw value", "[unit][json]")
{
	cli::JsonObject object;
	object.add("current", "master");
	object.add_raw("branches", "[{\"name\":\"master\"}]");
	CHECK(object.str() == "{\"current\":\"master\",\"branches\":[{\"name\":\"master\"}]}");
}
