// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Error model used across the whole libtgitcore API (see also
// port/core/README.md, section "Error model").
//
// libtgit2core deliberately does not throw for expected failures. Every
// operation that can fail returns tgitcore::Result<T>. The only exceptions
// that can escape are std::bad_alloc and defensive std::logic_error from
// accessing a Result's value in the wrong state (programmer error).

#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace tgitcore
{

enum class ErrorKind
{
	Generic, ///< anything that does not fit the other categories
	NotFound, ///< requested entity (repo, branch, config key, …) does not exist
	InvalidArgument, ///< caller passed an unusable argument value
	IoError, ///< file system / IO problem
	GitError, ///< libgit2 reported an error
	ProcessError, ///< an external `git` process failed
	UsageError, ///< the library was used in an invalid way
};

struct Error
{
	ErrorKind kind = ErrorKind::Generic;
	int code = 0; ///< libgit2 error code, process exit code, or errno — depending on kind
	std::string message;

	Error() = default;
	Error(ErrorKind kindIn, int codeIn, std::string messageIn)
		: kind(kindIn)
		, code(codeIn)
		, message(std::move(messageIn))
	{
	}

	static Error generic(std::string message, int code = 0) { return {ErrorKind::Generic, code, std::move(message)}; }
	static Error notFound(std::string message, int code = 0) { return {ErrorKind::NotFound, code, std::move(message)}; }
	static Error invalidArgument(std::string message) { return {ErrorKind::InvalidArgument, 0, std::move(message)}; }
	static Error io(std::string message, int code = 0) { return {ErrorKind::IoError, code, std::move(message)}; }
	static Error git(std::string message, int code = 0) { return {ErrorKind::GitError, code, std::move(message)}; }
	static Error process(std::string message, int code = 0) { return {ErrorKind::ProcessError, code, std::move(message)}; }
	static Error usage(std::string message) { return {ErrorKind::UsageError, 0, std::move(message)}; }
};

/// Result<T> — holds either a T value or an Error. Never throws for expected
/// failures; value()/operator* throw std::logic_error when called on an error
/// (a programming bug, not a runtime condition).
template <typename T>
class [[nodiscard]] Result
{
public:
	Result(T valueIn)
		: m_value(std::move(valueIn))
	{
	}
	Result(Error errorIn)
		: m_error(std::move(errorIn))
	{
	}

	bool ok() const { return m_value.has_value(); }
	explicit operator bool() const { return ok(); }

	const T& value() const&
	{
		check();
		return *m_value;
	}
	T& value() &
	{
		check();
		return *m_value;
	}
	T&& value() &&
	{
		check();
		return std::move(*m_value);
	}

	const T* operator->() const
	{
		check();
		return &*m_value;
	}
	T* operator->()
	{
		check();
		return &*m_value;
	}
	const T& operator*() const&
	{
		check();
		return *m_value;
	}

	bool has_error() const { return m_error.has_value(); }
	const Error& error() const { return *m_error; }

private:
	void check() const
	{
		if (!m_value)
			throw std::logic_error("tgitcore::Result: value() called on error result (" + m_error->message + ")");
	}

	std::optional<T> m_value;
	std::optional<Error> m_error;
};

/// Result<void> — success or Error, no payload.
template <>
class [[nodiscard]] Result<void>
{
public:
	Result() = default; ///< constructs a success value
	Result(Error errorIn)
		: m_ok(false)
		, m_error(std::move(errorIn))
	{
	}

	bool ok() const { return m_ok; }
	explicit operator bool() const { return m_ok; }
	const Error& error() const { return m_error; }

private:
	bool m_ok = true;
	Error m_error;
};

} // namespace tgitcore
