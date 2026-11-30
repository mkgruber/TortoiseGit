// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Internal string helpers. Not installed with the public headers.

#pragma once

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace tgitcore::detail
{

inline bool starts_with(std::string_view text, std::string_view prefix)
{
	return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

inline bool ends_with(std::string_view text, std::string_view suffix)
{
	return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

inline std::string trim_right(std::string_view text, std::string_view chars = " \t\r\n")
{
	std::string result{text};
	while (!result.empty() && chars.find(result.back()) != std::string::npos)
		result.pop_back();
	return result;
}

inline std::string trim(std::string_view text)
{
	constexpr std::string_view whitespace{" \t\r\n"};
	std::string_view view{text};
	while (!view.empty() && whitespace.find(view.front()) != std::string_view::npos)
		view.remove_prefix(1);
	while (!view.empty() && whitespace.find(view.back()) != std::string_view::npos)
		view.remove_suffix(1);
	return std::string{view};
}

/// Splits at most max_parts pieces; the last piece receives the remainder.
inline std::vector<std::string> split_max(std::string_view text, char sep, std::size_t max_parts)
{
	std::vector<std::string> parts;
	std::size_t start = 0;
	while (parts.size() + 1 < max_parts)
	{
		std::size_t pos = text.find(sep, start);
		if (pos == std::string_view::npos)
			break;
		parts.emplace_back(text.substr(start, pos - start));
		start = pos + 1;
	}
	parts.emplace_back(text.substr(start));
	return parts;
}

inline std::vector<std::string> split(std::string_view text, char sep)
{
	return split_max(text, sep, std::string::npos);
}

inline std::string join(const std::vector<std::string>& parts, std::string_view sep)
{
	std::string result;
	for (std::size_t i = 0; i < parts.size(); ++i)
	{
		if (i)
			result += sep;
		result += parts[i];
	}
	return result;
}

/// Replaces all occurrences of find with replace in-place text copy.
inline std::string replace_all(std::string text, std::string_view find, std::string_view replace)
{
	std::string result;
	result.reserve(text.size());
	std::size_t start = 0;
	for (;;)
	{
		std::size_t pos = text.find(find, start);
		if (pos == std::string::npos)
		{
			result += text.substr(start);
			break;
		}
		result += text.substr(start, pos - start);
		result += replace;
		start = pos + find.size();
	}
	return result;
}

} // namespace tgitcore::detail
