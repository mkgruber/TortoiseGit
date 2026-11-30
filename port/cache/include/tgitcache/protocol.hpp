// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// The tgitcache socket protocol: one JSON request line per connection,
// one JSON response line back, then the connection closes. Newline- = \n-
// delimited UTF-8, compact objects. See README.md "Protocol" for the full
// specification.
//
// Requests:
//   {"op":"status","path":"/abs"}     status of the registered worktree
//                                     containing path (may be a subdir)
//   {"op":"register","path":"/abs"}   register a worktree (starts watching)
//   {"op":"unregister","path":"/abs"} stop watching + free state
//   {"op":"list"}                     registered worktrees
//   {"op":"ping"}                     liveness/version probe
//   {"op":"stop"}                     graceful shutdown
//
// Responses ({"ok":true,...} or {"ok":false,"kind":...,"error":...}); the
// status response carries the raw entry fields so the CLI can render the
// contract JSON with its own copy of the shared renderer.

#pragma once

#include "tgitcore/error.hpp"
#include "tgitcore/status.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tgitcache::protocol
{

struct Request
{
	enum class Op
	{
		Status,
		Register,
		Unregister,
		List,
		Ping,
		Stop,
	};

	Op op = Op::Ping;
	std::string path;
};

struct WorktreeInfo
{
	std::string id;
	std::string path;
	long long added_at = 0;
	long long last_used = 0;
};

struct StatusEntryData
{
	std::string path;
	int x = 0; ///< ASCII code of the porcelain x field (32 == ' ')
	int y = 0; ///< ASCII code of the porcelain y field
	std::string orig_path;
	bool staged = false;
	bool unmerged = false;
};

struct Response
{
	bool ok = false;
	std::string op; ///< echoed op name ("status", "register", …)
	std::string error_kind; ///< "generic"|"notFound"|… (tgitcore error kinds)
	std::string error;

	// status/register/unregister
	std::string root;
	std::string id;
	bool already = false; ///< register: worktree was already registered

	// status
	std::vector<StatusEntryData> entries;
	bool from_cache = false; ///< served from a fresh snapshot (no rescan)
	long long age_ms = 0; ///< age of the served snapshot
	long long refresh_ms = 0; ///< duration of the refresh, when one ran

	// list
	std::vector<WorktreeInfo> worktrees;

	// ping
	long long pid = 0;
	std::string version;
};

/// Serializes a request to its protocol line (without trailing newline).
std::string encode_request(const Request& request);

/// Parses a request line; nullopt on malformed input or unknown op.
std::optional<Request> decode_request(const std::string& line);

/// Serializes a response to its protocol line (without trailing newline).
std::string encode_response(const Response& response);

/// Parses a response line; nullopt on malformed input.
std::optional<Response> decode_response(const std::string& line);

/// op name helpers
const char* op_name(Request::Op op);
std::string error_kind_name(tgitcore::ErrorKind kind);
tgitcore::ErrorKind error_kind_from_name(const std::string& name);

/// Fills response entries from libtgitcore status entries.
void set_entries(Response& response, const std::vector<tgitcore::FileStatusEntry>& entries);

/// Converts protocol entry data back into tgitcore entries (CLI side
/// rendering, tests).
std::vector<tgitcore::FileStatusEntry> to_core_entries(const std::vector<StatusEntryData>& data);

} // namespace tgitcache::protocol
