// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Byte-identical twin of the rendering in port/core/cli/tgit.cpp
// (cmd_status, --porcelain branch) — kept in sync by the unit tests in
// tests/unit_status_format.cpp, which pin the exact expected output.

#include "tgitcache/status_format.hpp"

#include "tgitcache/json.hpp"

#include <string>
#include <vector>

namespace tgitcache::status_format
{

std::string entry_to_line(const tgitcore::FileStatusEntry& entry)
{
	json::Value object = json::Value::object();
	// key order matters: path, x, y, [origPath], staged, unmerged.
	// json::Object is a std::map (sorted keys), so assemble the line
	// manually to preserve tgit's insertion order.
	std::string out = "{";
	out += json::quote("path") + ":" + json::quote(entry.path);
	out += "," + json::quote("x") + ":" + std::to_string(static_cast<long long>(static_cast<unsigned char>(entry.x)));
	out += "," + json::quote("y") + ":" + std::to_string(static_cast<long long>(static_cast<unsigned char>(entry.y)));
	if (!entry.orig_path.empty())
		out += "," + json::quote("origPath") + ":" + json::quote(entry.orig_path);
	out += "," + json::quote("staged") + ":" + (entry.staged() ? "true" : "false");
	out += "," + json::quote("unmerged") + ":" + (entry.unmerged() ? "true" : "false");
	out += "}";
	return out;
}

std::string render_array(const std::vector<tgitcore::FileStatusEntry>& entries)
{
	std::string out = "[";
	for (const tgitcore::FileStatusEntry& entry : entries)
		out += "\n  " + entry_to_line(entry) + ",";
	if (!entries.empty())
		out.back() = '\n'; // replace the trailing comma of the last entry
	out += "]\n";
	return out;
}

} // namespace tgitcache::status_format
