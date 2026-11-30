// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// JSON implementation for the socket protocol and registry file.

#include "tgitcache/json.hpp"

#include <cctype>
#include <cstdio>

namespace tgitcache::json
{

namespace
{

/// Byte-identical to libtgitcore's json_escape (port/core/cli/json.hpp):
/// \" \\ \n \r \t, control chars as \u00XX, everything else verbatim.
std::string escape(const std::string& text)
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

class Parser
{
public:
	explicit Parser(const std::string& text)
		: m_text(text)
	{
	}

	std::optional<Value> run()
	{
		skip_whitespace();
		std::optional<Value> value = parse_value();
		if (!value)
			return std::nullopt;
		skip_whitespace();
		if (m_pos != m_text.size())
			return std::nullopt; // trailing garbage
		return value;
	}

private:
	void skip_whitespace()
	{
		while (m_pos < m_text.size())
		{
			char ch = m_text[m_pos];
			if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
				++m_pos;
			else
				break;
		}
	}

	bool consume(char expected)
	{
		if (m_pos < m_text.size() && m_text[m_pos] == expected)
		{
			++m_pos;
			return true;
		}
		return false;
	}

	std::optional<Value> parse_value()
	{
		if (m_pos >= m_text.size())
			return std::nullopt;
		switch (m_text[m_pos])
		{
			case '{':
				return parse_object();
			case '[':
				return parse_array();
			case '"':
			{
				std::optional<std::string> text = parse_string();
				if (!text)
					return std::nullopt;
				return Value{*text};
			}
			case 't':
				if (m_text.compare(m_pos, 4, "true") == 0)
				{
					m_pos += 4;
					return Value{true};
				}
				return std::nullopt;
			case 'f':
				if (m_text.compare(m_pos, 5, "false") == 0)
				{
					m_pos += 5;
					return Value{false};
				}
				return std::nullopt;
			case 'n':
				if (m_text.compare(m_pos, 4, "null") == 0)
				{
					m_pos += 4;
					return Value{nullptr};
				}
				return std::nullopt;
			default:
				return parse_number();
		}
	}

	std::optional<Value> parse_object()
	{
		if (!consume('{'))
			return std::nullopt;
		Value object = Value::object();
		skip_whitespace();
		if (consume('}'))
			return object;
		while (true)
		{
			skip_whitespace();
			std::optional<std::string> key = parse_string();
			if (!key)
				return std::nullopt;
			skip_whitespace();
			if (!consume(':'))
				return std::nullopt;
			skip_whitespace();
			std::optional<Value> value = parse_value();
			if (!value)
				return std::nullopt;
			object.set(*key, std::move(*value));
			skip_whitespace();
			if (consume(','))
				continue;
			if (consume('}'))
				return object;
			return std::nullopt;
		}
	}

	std::optional<Value> parse_array()
	{
		if (!consume('['))
			return std::nullopt;
		Value array = Value::array();
		skip_whitespace();
		if (consume(']'))
			return array;
		while (true)
		{
			skip_whitespace();
			std::optional<Value> value = parse_value();
			if (!value)
				return std::nullopt;
			array.push_back(std::move(*value));
			skip_whitespace();
			if (consume(','))
				continue;
			if (consume(']'))
				return array;
			return std::nullopt;
		}
	}

	std::optional<std::string> parse_string()
	{
		if (!consume('"'))
			return std::nullopt;
		std::string out;
		while (m_pos < m_text.size())
		{
			char ch = m_text[m_pos++];
			if (ch == '"')
				return out;
			if (ch != '\\')
			{
				out += ch;
				continue;
			}
			if (m_pos >= m_text.size())
				return std::nullopt;
			char esc = m_text[m_pos++];
			switch (esc)
			{
				case '"':
					out += '"';
					break;
				case '\\':
					out += '\\';
					break;
				case '/':
					out += '/';
					break;
				case 'b':
					out += '\b';
					break;
				case 'f':
					out += '\f';
					break;
				case 'n':
					out += '\n';
					break;
				case 'r':
					out += '\r';
					break;
				case 't':
					out += '\t';
					break;
				case 'u':
				{
					if (m_pos + 4 > m_text.size())
						return std::nullopt;
					unsigned code = 0;
					for (int i = 0; i < 4; ++i)
					{
						char digit = m_text[m_pos++];
						code *= 16;
						if (digit >= '0' && digit <= '9')
							code += static_cast<unsigned>(digit - '0');
						else if (digit >= 'a' && digit <= 'f')
							code += static_cast<unsigned>(digit - 'a' + 10);
						else if (digit >= 'A' && digit <= 'F')
							code += static_cast<unsigned>(digit - 'A' + 10);
						else
							return std::nullopt;
					}
					// UTF-8 encode (BMP only; surrogate pairs are rejected —
					// the protocol never produces them)
					if (code < 0x80)
						out += static_cast<char>(code);
					else if (code < 0x800)
					{
						out += static_cast<char>(0xC0 | (code >> 6));
						out += static_cast<char>(0x80 | (code & 0x3F));
					}
					else if (code >= 0xD800 && code <= 0xDFFF)
						return std::nullopt;
					else
					{
						out += static_cast<char>(0xE0 | (code >> 12));
						out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
						out += static_cast<char>(0x80 | (code & 0x3F));
					}
					break;
				}
				default:
					return std::nullopt;
			}
		}
		return std::nullopt; // unterminated
	}

	std::optional<Value> parse_number()
	{
		std::size_t start = m_pos;
		if (m_pos < m_text.size() && (m_text[m_pos] == '-' || m_text[m_pos] == '+'))
			++m_pos;
		bool digits = false;
		while (m_pos < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[m_pos])))
		{
			++m_pos;
			digits = true;
		}
		if (!digits)
			return std::nullopt;
		// fractions/exponents are not part of the protocol; reject them so
		// no value is silently truncated
		if (m_pos < m_text.size() && (m_text[m_pos] == '.' || m_text[m_pos] == 'e' || m_text[m_pos] == 'E'))
			return std::nullopt;
		return Value{std::stoll(m_text.substr(start, m_pos - start))};
	}

	const std::string& m_text;
	std::size_t m_pos = 0;
};

void dump_to(const Value& value, std::string& out);

void dump_array(const Value& value, std::string& out)
{
	out += '[';
	bool first = true;
	for (const Value& item : value.items())
	{
		if (!first)
			out += ',';
		first = false;
		dump_to(item, out);
	}
	out += ']';
}

void dump_object(const Value& value, std::string& out)
{
	out += '{';
	bool first = true;
	for (const auto& [key, item] : value.members())
	{
		if (!first)
			out += ',';
		first = false;
		out += quote(key);
		out += ':';
		dump_to(item, out);
	}
	out += '}';
}

void dump_to(const Value& value, std::string& out)
{
	switch (value.type())
	{
		case Value::Type::Null:
			out += "null";
			break;
		case Value::Type::Bool:
			out += value.as_bool() ? "true" : "false";
			break;
		case Value::Type::Int:
			out += std::to_string(value.as_int());
			break;
		case Value::Type::String:
			out += quote(value.as_string());
			break;
		case Value::Type::Array:
			dump_array(value, out);
			break;
		case Value::Type::Object:
			dump_object(value, out);
			break;
	}
}

} // namespace

const Value& Value::at(std::size_t index) const
{
	static const Value null_value;
	if (!is_array() || index >= m_array.size())
		return null_value;
	return m_array[index];
}

const Value& Value::at(const std::string& key) const
{
	static const Value null_value;
	if (!is_object())
		return null_value;
	auto it = m_object.find(key);
	if (it == m_object.end())
		return null_value;
	return it->second;
}

void Value::set(const std::string& key, Value value)
{
	m_type = Type::Object;
	m_object[key] = std::move(value);
}

void Value::push_back(Value value)
{
	m_type = Type::Array;
	m_array.push_back(std::move(value));
}

std::string Value::dump() const
{
	std::string out;
	out.reserve(64);
	dump_to(*this, out);
	return out;
}

std::string quote(const std::string& text)
{
	return "\"" + escape(text) + "\"";
}

std::optional<Value> parse(const std::string& text)
{
	return Parser{text}.run();
}

} // namespace tgitcache::json
