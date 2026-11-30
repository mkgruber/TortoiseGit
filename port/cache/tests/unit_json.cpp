// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the JSON value used by the protocol and registry:
// parsing, serialization, escaping (byte-identical to libtgitcore's
// writer), and rejection of malformed documents.

#include "tgitcache/json.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace tgitcache;

TEST_CASE("json value defaults to null", "[json]")
{
	json::Value value;
	CHECK(value.type() == json::Value::Type::Null);
	CHECK(value.is_null());
	CHECK(value.dump() == "null");
}

TEST_CASE("json scalars round-trip", "[json]")
{
	CHECK(json::Value{true}.dump() == "true");
	CHECK(json::Value{false}.dump() == "false");
	CHECK(json::Value{42}.dump() == "42");
	CHECK(json::Value{-7LL}.dump() == "-7");
	CHECK(json::Value{std::string{"hello"}}.dump() == "\"hello\"");
	CHECK(json::parse("17").value().as_int() == 17);
	CHECK(json::parse("\"txt\"").value().as_string() == "txt");
	CHECK(json::parse("true").value().as_bool() == true);
}

TEST_CASE("json escaping matches libtgitcore byte for byte", "[json]")
{
	CHECK(json::quote("plain") == "\"plain\"");
	CHECK(json::quote("a\"b") == "\"a\\\"b\"");
	CHECK(json::quote("back\\slash") == "\"back\\\\slash\"");
	CHECK(json::quote("line\nfeed") == "\"line\\nfeed\"");
	CHECK(json::quote("car\rriage") == "\"car\\rriage\"");
	CHECK(json::quote("tab\t") == "\"tab\\t\"");
	CHECK(json::quote(std::string{"ctrl\001"}) == "\"ctrl\\u0001\"");
	CHECK(json::quote("utf8 …café") == "\"utf8 …café\""); // bytes >= 0x20 pass through
}

TEST_CASE("json parse rejects malformed documents", "[json]")
{
	CHECK_FALSE(json::parse("").has_value());
	CHECK_FALSE(json::parse("{").has_value());
	CHECK_FALSE(json::parse("{\"a\":}").has_value());
	CHECK_FALSE(json::parse("[1,2,").has_value());
	CHECK_FALSE(json::parse("01x").has_value());
	CHECK_FALSE(json::parse("1.5").has_value()); // protocol uses integers only
	CHECK_FALSE(json::parse("nul").has_value());
	CHECK_FALSE(json::parse("{} trailing").has_value());
	CHECK_FALSE(json::parse("\"unterminated").has_value());
	CHECK_FALSE(json::parse("{\"k\":\"\\q\"}").has_value()); // bad escape
}

TEST_CASE("json objects and arrays parse and dump canonically", "[json]")
{
	std::optional<json::Value> parsed = json::parse("{\"b\":1,\"a\":[true,null,\"x\"]}");
	REQUIRE(parsed);
	REQUIRE(parsed->is_object());
	CHECK(parsed->at("a").at(0).as_bool() == true);
	CHECK(parsed->at("a").at(1).is_null());
	CHECK(parsed->at("a").at(2).as_string() == "x");
	CHECK(parsed->at("missing").is_null());
	CHECK(parsed->at("b").as_int() == 1);

	// object keys serialize sorted (std::map), arrays keep order
	CHECK(parsed->dump() == "{\"a\":[true,null,\"x\"],\"b\":1}");

	json::Value array = json::Value::array();
	array.push_back(json::Value{1});
	array.push_back(json::Value{std::string{"two"}});
	CHECK(array.dump() == "[1,\"two\"]");
}

TEST_CASE("json parse handles escapes", "[json]")
{
	std::optional<json::Value> parsed = json::parse("\"a\\nb\\u0041\\t\\\"\\\\\"");
	REQUIRE(parsed);
	CHECK(parsed->as_string() == "a\nbA\t\"\\");
}

TEST_CASE("json set and push_back mutate type", "[json]")
{
	json::Value value;
	value.set("k", json::Value{5});
	CHECK(value.is_object());
	CHECK(value.at("k").as_int() == 5);
	value.push_back(json::Value{std::string{"v"}});
	CHECK(value.is_array());
	CHECK(value.at(0).as_string() == "v");
}
