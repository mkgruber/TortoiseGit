// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Minimal JSON output helpers for the `tgit --porcelain` mode. Values are
// written as a JSON array with one compact object per line, so output is
// both valid JSON and line-streamable.

#pragma once

#include "../src/utils.hpp"

#include <cstdio>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tgitcore::cli
{

inline std::string json_escape(std::string_view text)
{
	std::string out;
	out.reserve(text.size());
	for (char ch : text)
	{
		switch (ch)
		{
			case '"':
				out += "\\\"";
				break;
			case '\\':
				out += "\\\\";
				break;
			case '\n':
				out += "\\n";
				break;
			case '\r':
				out += "\\r";
				break;
			case '\t':
				out += "\\t";
				break;
			default:
				if (static_cast<unsigned char>(ch) < 0x20)
				{
					char buffer[8] = {};
					std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(ch)));
					out += buffer;
				}
				else
				{
					out += ch;
				}
				break;
		}
	}
	return out;
}

/// One JSON object in a line, built from key/value pairs.
class JsonObject
{
public:
	void add(const std::string& key, std::string value)
	{
		m_pairs.push_back("\"" + json_escape(key) + "\":\"" + json_escape(value) + "\"");
	}

	void add_int(const std::string& key, long long value)
	{
		m_pairs.push_back("\"" + json_escape(key) + "\":" + std::to_string(value));
	}

	void add_bool(const std::string& key, bool value)
	{
		m_pairs.push_back("\"" + json_escape(key) + "\":" + (value ? "true" : "false"));
	}

	void add_string_array(const std::string& key, const std::vector<std::string>& values)
	{
		std::string out = "\"" + json_escape(key) + "\":[";
		for (std::size_t i = 0; i < values.size(); ++i)
		{
			if (i)
				out += ",";
			out += "\"" + json_escape(values[i]) + "\"";
		}
		out += "]";
		m_pairs.push_back(std::move(out));
	}

	void add_raw(const std::string& key, const std::string& raw_json_value)
	{
		m_pairs.push_back("\"" + json_escape(key) + "\":" + raw_json_value);
	}

	std::string str() const
	{
		return "{" + detail::join(m_pairs, ",") + "}";
	}

private:
	std::vector<std::string> m_pairs;
};

/// Prints a JSON array to the stream: "[" on construction, one object per
/// line (with ",\n" separators) and "]" on destruction. An array without
/// elements prints "[]" followed by a newline.
class JsonArray
{
public:
	explicit JsonArray(std::ostream& stream)
		: m_stream(stream)
	{
		m_stream << "[";
	}

	~JsonArray()
	{
		m_stream << (m_empty ? "" : "\n") << "]\n";
	}

	JsonArray(const JsonArray&) = delete;
	JsonArray& operator=(const JsonArray&) = delete;

	void add(const JsonObject& object)
	{
		m_stream << (m_empty ? "\n  " : ",\n  ") << object.str();
		m_empty = false;
	}

private:
	std::ostream& m_stream;
	bool m_empty = true;
};

} // namespace tgitcore::cli
