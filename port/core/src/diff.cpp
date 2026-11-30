// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Text diffs via the git CLI (like upstream runs git.exe), numstat
// parsing of `git diff --numstat -z`.

#include "tgitcore/diff.hpp"

#include "tgitcore/process.hpp"
#include "utils.hpp"

#include <cstdlib>

namespace tgitcore
{

namespace
{

bool is_record_token(const std::string_view token)
{
	// numstat records start with "<added>\t<deleted>\t<path>"; with -z,
	// rename records are followed by one extra token holding the
	// original path
	if (token.size() < 4)
		return false;
	std::size_t first_tab = token.find('\t');
	if (first_tab == std::string_view::npos || first_tab > 19)
		return false;
	std::size_t second_tab = token.find('\t', first_tab + 1);
	if (second_tab == std::string_view::npos || second_tab - first_tab > 19)
		return false;
	for (std::size_t i = 0; i < first_tab; ++i)
		if (token[i] != '-' && (token[i] < '0' || token[i] > '9'))
			return false;
	for (std::size_t i = first_tab + 1; i < second_tab; ++i)
		if (token[i] != '-' && (token[i] < '0' || token[i] > '9'))
			return false;
	return true;
}

} // namespace

std::vector<NumStatEntry> parse_numstat_z(const std::string& data)
{
	std::vector<NumStatEntry> entries;

	std::vector<std::string_view> tokens;
	std::size_t start = 0;
	while (start <= data.size())
	{
		std::size_t pos = data.find('\0', start);
		if (pos == std::string::npos)
		{
			if (start < data.size())
				tokens.emplace_back(data.data() + start, data.size() - start);
			break;
		}
		tokens.emplace_back(data.data() + start, pos - start);
		start = pos + 1;
	}

	std::size_t i = 0;
	while (i < tokens.size())
	{
		std::string_view token = tokens[i];
		if (!is_record_token(token))
		{
			// continuation token: original path of a rename record
			if (!entries.empty() && !token.empty())
				entries.back().orig_path = std::string{token};
			++i;
			continue;
		}

		auto parts = detail::split_max(token, '\t', 3);
		if (parts.size() != 3)
		{
			++i;
			continue;
		}

		NumStatEntry entry;
		entry.binary = parts[0] == "-" || parts[1] == "-";
		entry.added = entry.binary ? -1 : std::strtoll(parts[0].c_str(), nullptr, 10);
		entry.deleted = entry.binary ? -1 : std::strtoll(parts[1].c_str(), nullptr, 10);
		entry.path = parts[2];
		entries.push_back(std::move(entry));
		++i;

		// rename/copy records in -z mode have an EMPTY path in the record
		// itself, followed by two NUL-separated tokens: the ORIGINAL path
		// first, then the NEW path
		if (entries.back().path.empty() && i + 1 < tokens.size())
		{
			entries.back().orig_path = std::string{tokens[i]};
			entries.back().path = std::string{tokens[i + 1]};
			i += 2;
		}
	}

	return entries;
}

Result<std::string> diff_text(const Repository& repository, bool cached, const std::vector<std::string>& paths)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	std::vector<std::string> args{"diff", "--no-color"};
	if (cached)
		args.push_back("--cached");
	if (!paths.empty())
	{
		args.push_back("--");
		args.insert(args.end(), paths.begin(), paths.end());
	}

	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git diff failed: " + proc.err, proc.exit_code);
	return proc.out;
}

Result<std::vector<NumStatEntry>> diff_numstat(const Repository& repository, bool cached, const std::vector<std::string>& paths)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	std::vector<std::string> args{"diff", "--numstat", "-z"};
	if (cached)
		args.push_back("--cached");
	if (!paths.empty())
	{
		args.push_back("--");
		args.insert(args.end(), paths.begin(), paths.end());
	}

	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git diff --numstat failed: " + proc.err, proc.exit_code);
	return parse_numstat_z(proc.out);
}

} // namespace tgitcore
