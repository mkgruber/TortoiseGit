// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Minimal self-contained JSON value used for the socket protocol and the
// worktree registry file. Deliberately small: no external dependency, the
// same byte-for-byte string escaping as libtgitcore's CLI writer
// (port/core/cli/json.hpp) so rendered status objects are identical.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace tgitcache::json
{

class Value;

using Array = std::vector<Value>;
using Object = std::map<std::string, Value>; ///< keys sorted (canonical form)

/// A JSON value: null, boolean, signed integer, string, array or object.
/// Doubles are not needed by the protocol; numbers are 64-bit integers
/// (timestamps, counts, ASCII status codes).
class Value
{
public:
	enum class Type
	{
		Null,
		Bool,
		Int,
		String,
		Array,
		Object,
	};

	Value() = default;
	Value(std::nullptr_t) {}
	Value(bool value)
		: m_type(Type::Bool)
		, m_bool(value)
	{
	}
	Value(int value)
		: m_type(Type::Int)
		, m_int(value)
	{
	}
	Value(long value)
		: m_type(Type::Int)
		, m_int(value)
	{
	}
	Value(long long value)
		: m_type(Type::Int)
		, m_int(value)
	{
	}
	Value(unsigned int value)
		: m_type(Type::Int)
		, m_int(static_cast<long long>(value))
	{
	}
	Value(std::string value)
		: m_type(Type::String)
		, m_string(std::move(value))
	{
	}
	Value(const char* value)
		: m_type(Type::String)
		, m_string(value)
	{
	}
	Value(Array value)
		: m_type(Type::Array)
		, m_array(std::move(value))
	{
	}
	Value(Object value)
		: m_type(Type::Object)
		, m_object(std::move(value))
	{
	}

	static Value object() { return Value{Object{}}; }
	static Value array() { return Value{Array{}}; }

	Type type() const { return m_type; }
	bool is_null() const { return m_type == Type::Null; }
	bool is_bool() const { return m_type == Type::Bool; }
	bool is_int() const { return m_type == Type::Int; }
	bool is_string() const { return m_type == Type::String; }
	bool is_array() const { return m_type == Type::Array; }
	bool is_object() const { return m_type == Type::Object; }

	bool as_bool(bool fallback = false) const { return is_bool() ? m_bool : fallback; }
	long long as_int(long long fallback = 0) const { return is_int() ? m_int : fallback; }
	const std::string& as_string() const
	{
		static const std::string empty;
		return is_string() ? m_string : empty;
	}

	/// Array access; out-of-range yields a null value.
	const Value& at(std::size_t index) const;

	/// Object member access; missing members yield a null value.
	const Value& at(const std::string& key) const;

	/// Sets a member (objects only).
	void set(const std::string& key, Value value);

	/// Appends an element (arrays only).
	void push_back(Value value);

	const Array& items() const
	{
		static const Array empty;
		return is_array() ? m_array : empty;
	}

	const Object& members() const
	{
		static const Object empty;
		return is_object() ? m_object : empty;
	}

	/// Compact serialization (no whitespace). String escaping matches
	/// libtgitcore's json_escape byte for byte.
	std::string dump() const;

private:
	Type m_type = Type::Null;
	bool m_bool = false;
	long long m_int = 0;
	std::string m_string;
	Array m_array;
	Object m_object;
};

/// Serializes a string to a JSON string literal (with quotes).
std::string quote(const std::string& text);

/// Parses a complete JSON document. Returns nullopt on malformed input
/// (no partial results; trailing garbage is an error).
std::optional<Value> parse(const std::string& text);

} // namespace tgitcache::json
