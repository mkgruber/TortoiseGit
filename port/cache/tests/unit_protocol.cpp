// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the socket protocol: request/response round-trips, entry
// data conversion, and malformed-input rejection.

#include "helpers.hpp"

#include "tgitcache/protocol.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace tgitcache;
using namespace tgitcache::protocol;

namespace
{

Request make_request(Request::Op op, const std::string& path = {})
{
	Request request;
	request.op = op;
	request.path = path;
	return request;
}

} // namespace

TEST_CASE("requests round-trip through their protocol lines", "[protocol]")
{
	for (Request::Op op : {Request::Op::Status, Request::Op::Register, Request::Op::Unregister, Request::Op::List, Request::Op::Ping, Request::Op::Stop})
	{
		const Request request = make_request(op, "/repo");
		const std::string line = encode_request(request);
		CHECK(line.find('\n') == std::string::npos); // one line
		const std::optional<Request> decoded = decode_request(line);
		REQUIRE(decoded);
		CHECK(decoded->op == op);
		CHECK(decoded->path == "/repo");
	}

	// ping without a path stays path-less
	const std::string ping_line = encode_request(make_request(Request::Op::Ping));
	CHECK(ping_line == R"({"op":"ping"})");
}

TEST_CASE("decode_request rejects malformed input", "[protocol]")
{
	CHECK_FALSE(decode_request("").has_value());
	CHECK_FALSE(decode_request("not json").has_value());
	CHECK_FALSE(decode_request(R"({"op":"teleport"})").has_value());
	CHECK_FALSE(decode_request(R"({"path":"/x"})").has_value()); // no op
	CHECK_FALSE(decode_request(R"({"op":42})").has_value());
}

TEST_CASE("status responses round-trip with entries", "[protocol]")
{
	Response response;
	response.ok = true;
	response.op = "status";
	response.root = "/repo";
	response.id = "abc123";
	response.from_cache = true;
	response.age_ms = 42;
	response.refresh_ms = 7;

	tgitcore::FileStatusEntry entry;
	entry.path = "src/main.cpp";
	entry.x = 'M';
	entry.y = ' ';
	set_entries(response, {entry});
	REQUIRE(response.entries.size() == 1);
	CHECK(response.entries[0].x == static_cast<int>('M'));
	CHECK(response.entries[0].staged == true);

	const std::string line = encode_response(response);
	const std::optional<Response> decoded = decode_response(line);
	REQUIRE(decoded);
	REQUIRE(decoded->ok);
	CHECK(decoded->op == "status");
	CHECK(decoded->root == "/repo");
	CHECK(decoded->from_cache == true);
	CHECK(decoded->age_ms == 42);
	REQUIRE(decoded->entries.size() == 1);
	CHECK(decoded->entries[0].path == "src/main.cpp");
	CHECK(decoded->entries[0].x == static_cast<int>('M'));
	CHECK(decoded->entries[0].staged == true);
	CHECK(decoded->entries[0].unmerged == false);

	// and back into core entries for the CLI renderer
	const std::vector<tgitcore::FileStatusEntry> core = to_core_entries(decoded->entries);
	REQUIRE(core.size() == 1);
	CHECK(core[0].path == "src/main.cpp");
	CHECK(core[0].x == 'M');
	CHECK(core[0].staged() == true);
}

TEST_CASE("error responses carry a mapped error kind", "[protocol]")
{
	Response response;
	response.ok = false;
	response.op = "status";
	response.error_kind = error_kind_name(tgitcore::ErrorKind::NotFound);
	response.error = "not a registered worktree";

	const std::optional<Response> decoded = decode_response(encode_response(response));
	REQUIRE(decoded);
	REQUIRE_FALSE(decoded->ok);
	CHECK(decoded->error == "not a registered worktree");
	CHECK(error_kind_from_name(decoded->error_kind) == tgitcore::ErrorKind::NotFound);

	CHECK(error_kind_name(tgitcore::ErrorKind::GitError) == "git");
	CHECK(error_kind_from_name("git") == tgitcore::ErrorKind::GitError);
	CHECK(error_kind_from_name("nonsense") == tgitcore::ErrorKind::Generic);
}

TEST_CASE("list responses round-trip", "[protocol]")
{
	Response response;
	response.ok = true;
	response.op = "list";
	WorktreeInfo info;
	info.id = "0011223344556677";
	info.path = "/repo";
	info.added_at = 1700000000;
	info.last_used = 1700000100;
	response.worktrees.push_back(info);

	const std::optional<Response> decoded = decode_response(encode_response(response));
	REQUIRE(decoded);
	REQUIRE(decoded->ok);
	REQUIRE(decoded->worktrees.size() == 1);
	CHECK(decoded->worktrees[0].id == "0011223344556677");
	CHECK(decoded->worktrees[0].path == "/repo");
	CHECK(decoded->worktrees[0].added_at == 1700000000);
}

TEST_CASE("decode_response rejects malformed responses", "[protocol]")
{
	CHECK_FALSE(decode_response("").has_value());
	CHECK_FALSE(decode_response("}{").has_value());
	// ok responses must be objects
	CHECK_FALSE(decode_response(R"([1,2])").has_value());
}

TEST_CASE("op names and ping/stop shapes", "[protocol]")
{
	CHECK(std::string{op_name(Request::Op::Status)} == "status");
	CHECK(std::string{op_name(Request::Op::Stop)} == "stop");

	Response ping;
	ping.ok = true;
	ping.op = "ping";
	ping.pid = 4242;
	ping.version = "0.1.0";
	const std::optional<Response> decoded = decode_response(encode_response(ping));
	REQUIRE(decoded);
	CHECK(decoded->pid == 4242);
	CHECK(decoded->version == "0.1.0");
}
