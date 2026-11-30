// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/protocol.hpp"

#include "tgitcache/json.hpp"

namespace tgitcache::protocol
{

namespace
{

json::Value entries_to_json(const std::vector<StatusEntryData>& entries)
{
	json::Value array = json::Value::array();
	for (const StatusEntryData& entry : entries)
	{
		json::Value object = json::Value::object();
		object.set("path", json::Value{entry.path});
		object.set("x", json::Value{entry.x});
		object.set("y", json::Value{entry.y});
		if (!entry.orig_path.empty())
			object.set("origPath", json::Value{entry.orig_path});
		object.set("staged", json::Value{entry.staged});
		object.set("unmerged", json::Value{entry.unmerged});
		array.push_back(std::move(object));
	}
	return array;
}

std::vector<StatusEntryData> entries_from_json(const json::Value& array)
{
	std::vector<StatusEntryData> entries;
	for (const json::Value& item : array.items())
	{
		StatusEntryData entry;
		entry.path = item.at("path").as_string();
		entry.x = static_cast<int>(item.at("x").as_int());
		entry.y = static_cast<int>(item.at("y").as_int());
		entry.orig_path = item.at("origPath").as_string();
		entry.staged = item.at("staged").as_bool();
		entry.unmerged = item.at("unmerged").as_bool();
		entries.push_back(std::move(entry));
	}
	return entries;
}

} // namespace

const char* op_name(Request::Op op)
{
	switch (op)
	{
		case Request::Op::Status:
			return "status";
		case Request::Op::Register:
			return "register";
		case Request::Op::Unregister:
			return "unregister";
		case Request::Op::List:
			return "list";
		case Request::Op::Stop:
			return "stop";
		case Request::Op::Ping:
			return "ping";
	}
	return "ping";
}

std::string error_kind_name(tgitcore::ErrorKind kind)
{
	switch (kind)
	{
		case tgitcore::ErrorKind::NotFound:
			return "notFound";
		case tgitcore::ErrorKind::InvalidArgument:
			return "invalidArgument";
		case tgitcore::ErrorKind::IoError:
			return "io";
		case tgitcore::ErrorKind::GitError:
			return "git";
		case tgitcore::ErrorKind::ProcessError:
			return "process";
		case tgitcore::ErrorKind::UsageError:
			return "usage";
		case tgitcore::ErrorKind::Generic:
			break;
	}
	return "generic";
}

tgitcore::ErrorKind error_kind_from_name(const std::string& name)
{
	if (name == "notFound")
		return tgitcore::ErrorKind::NotFound;
	if (name == "invalidArgument")
		return tgitcore::ErrorKind::InvalidArgument;
	if (name == "io")
		return tgitcore::ErrorKind::IoError;
	if (name == "git")
		return tgitcore::ErrorKind::GitError;
	if (name == "process")
		return tgitcore::ErrorKind::ProcessError;
	if (name == "usage")
		return tgitcore::ErrorKind::UsageError;
	return tgitcore::ErrorKind::Generic;
}

std::string encode_request(const Request& request)
{
	json::Value object = json::Value::object();
	object.set("op", json::Value{op_name(request.op)});
	if (!request.path.empty())
		object.set("path", json::Value{request.path});
	return object.dump();
}

std::optional<Request> decode_request(const std::string& line)
{
	std::optional<json::Value> parsed = json::parse(line);
	if (!parsed || !parsed->is_object())
		return std::nullopt;

	const std::string& op = parsed->at("op").as_string();
	Request request;
	if (op == "status")
		request.op = Request::Op::Status;
	else if (op == "register")
		request.op = Request::Op::Register;
	else if (op == "unregister")
		request.op = Request::Op::Unregister;
	else if (op == "list")
		request.op = Request::Op::List;
	else if (op == "stop")
		request.op = Request::Op::Stop;
	else if (op == "ping")
		request.op = Request::Op::Ping;
	else
		return std::nullopt;

	request.path = parsed->at("path").as_string();
	return request;
}

std::string encode_response(const Response& response)
{
	json::Value object = json::Value::object();
	object.set("ok", json::Value{response.ok});
	object.set("op", json::Value{response.op});
	if (!response.ok)
	{
		object.set("kind", json::Value{response.error_kind.empty() ? std::string{"generic"} : response.error_kind});
		object.set("error", json::Value{response.error});
		return object.dump();
	}

	if (!response.root.empty())
		object.set("root", json::Value{response.root});
	if (!response.id.empty())
		object.set("id", json::Value{response.id});
	if (response.op == "register")
		object.set("already", json::Value{response.already});
	if (response.op == "status")
	{
		object.set("count", json::Value{static_cast<long long>(response.entries.size())});
		object.set("fromCache", json::Value{response.from_cache});
		object.set("ageMs", json::Value{response.age_ms});
		object.set("refreshMs", json::Value{response.refresh_ms});
		object.set("entries", entries_to_json(response.entries));
	}
	if (response.op == "list")
	{
		json::Value worktrees = json::Value::array();
		for (const WorktreeInfo& info : response.worktrees)
		{
			json::Value item = json::Value::object();
			item.set("id", json::Value{info.id});
			item.set("path", json::Value{info.path});
			item.set("addedAt", json::Value{info.added_at});
			item.set("lastUsed", json::Value{info.last_used});
			worktrees.push_back(std::move(item));
		}
		object.set("worktrees", std::move(worktrees));
	}
	if (response.op == "ping" || response.op == "stop")
	{
		object.set("pid", json::Value{response.pid});
	}
	if (response.op == "ping")
	{
		object.set("version", json::Value{response.version});
	}
	return object.dump();
}

std::optional<Response> decode_response(const std::string& line)
{
	std::optional<json::Value> parsed = json::parse(line);
	if (!parsed || !parsed->is_object())
		return std::nullopt;

	Response response;
	response.ok = parsed->at("ok").as_bool();
	response.op = parsed->at("op").as_string();
	if (!response.ok)
	{
		response.error_kind = parsed->at("kind").as_string();
		response.error = parsed->at("error").as_string();
		return response;
	}

	response.root = parsed->at("root").as_string();
	response.id = parsed->at("id").as_string();
	response.already = parsed->at("already").as_bool();
	if (response.op == "status")
	{
		response.from_cache = parsed->at("fromCache").as_bool();
		response.age_ms = parsed->at("ageMs").as_int();
		response.refresh_ms = parsed->at("refreshMs").as_int();
		response.entries = entries_from_json(parsed->at("entries"));
	}
	if (response.op == "list")
	{
		for (const json::Value& item : parsed->at("worktrees").items())
		{
			WorktreeInfo info;
			info.id = item.at("id").as_string();
			info.path = item.at("path").as_string();
			info.added_at = item.at("addedAt").as_int();
			info.last_used = item.at("lastUsed").as_int();
			response.worktrees.push_back(std::move(info));
		}
	}
	if (response.op == "ping" || response.op == "stop")
	{
		response.pid = parsed->at("pid").as_int();
	}
	if (response.op == "ping")
	{
		response.version = parsed->at("version").as_string();
	}
	return response;
}

void set_entries(Response& response, const std::vector<tgitcore::FileStatusEntry>& entries)
{
	response.entries.clear();
	response.entries.reserve(entries.size());
	for (const tgitcore::FileStatusEntry& entry : entries)
	{
		StatusEntryData data;
		data.path = entry.path;
		data.x = static_cast<int>(static_cast<unsigned char>(entry.x));
		data.y = static_cast<int>(static_cast<unsigned char>(entry.y));
		data.orig_path = entry.orig_path;
		data.staged = entry.staged();
		data.unmerged = entry.unmerged();
		response.entries.push_back(std::move(data));
	}
}

std::vector<tgitcore::FileStatusEntry> to_core_entries(const std::vector<StatusEntryData>& data)
{
	std::vector<tgitcore::FileStatusEntry> entries;
	entries.reserve(data.size());
	for (const StatusEntryData& item : data)
	{
		tgitcore::FileStatusEntry entry;
		entry.path = item.path;
		entry.x = static_cast<char>(item.x);
		entry.y = static_cast<char>(item.y);
		entry.orig_path = item.orig_path;
		entries.push_back(std::move(entry));
	}
	return entries;
}

} // namespace tgitcache::protocol
