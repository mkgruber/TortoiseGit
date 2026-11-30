// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Ignore pattern files (direct writes) + effective-ignore queries via
// `git check-ignore` (see header comment).

#include "tgitcore/ignore.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>

#include <cstdlib>

#include "tgitcore/process.hpp"
#include "utils.hpp"

namespace tgitcore
{

std::string ignore_file_path(const Repository& repository, IgnoreLocation location)
{
	namespace fs = std::filesystem;
	if (!repository.valid())
		return {};
	if (location == IgnoreLocation::RepoExclude)
		return (fs::path{repository.gitdir()} / "info" / "exclude").string();
	return (fs::path{repository.workdir()} / ".gitignore").string();
}

namespace
{

Result<std::string> read_file_or_empty(const std::filesystem::path& file)
{
	std::error_code ec;
	if (!std::filesystem::exists(file, ec))
		return std::string{};

	std::ifstream in{file, std::ios::binary};
	if (!in)
		return Error::io("cannot read " + file.string());
	return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

Result<void> write_file(const std::filesystem::path& file, const std::string& content)
{
	std::ofstream out{file, std::ios::binary | std::ios::trunc};
	if (!out)
		return Error::io("cannot write " + file.string());
	out << content;
	out.flush();
	if (!out.good())
		return Error::io("failed writing " + file.string());
	return {};
}

} // namespace

Result<void> add_ignore_pattern(const Repository& repository, const std::string& pattern, IgnoreLocation location)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (pattern.empty())
		return Error::invalidArgument("empty pattern");
	if (location == IgnoreLocation::WorktreeGitignore && repository.is_bare())
		return Error::usage("repository has no worktree");

	namespace fs = std::filesystem;
	const fs::path file = ignore_file_path(repository, location);
	if (file.empty())
		return Error::usage("no ignore file for this location");

	std::error_code ec;
	if (file.has_parent_path())
	{
		fs::create_directories(file.parent_path(), ec);
		if (ec)
			return Error::io("cannot create " + file.parent_path().string() + ": " + ec.message());
	}

	Result<std::string> existing = read_file_or_empty(file);
	if (!existing)
		return existing.error();

	std::string content = existing.value();
	if (!content.empty() && content.back() != '\n')
		content += '\n';
	content += pattern;
	content += '\n';
	return write_file(file, content);
}

Result<std::vector<std::string>> list_ignore_patterns(const Repository& repository, IgnoreLocation location)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	namespace fs = std::filesystem;
	const fs::path file = ignore_file_path(repository, location);
	if (file.empty())
		return Error::usage("no ignore file for this location");

	Result<std::string> existing = read_file_or_empty(file);
	if (!existing)
		return existing.error();

	std::vector<std::string> patterns;
	for (const std::string& line : detail::split(existing.value(), '\n'))
	{
		std::string trimmed = detail::trim_right(line);
		if (!trimmed.empty())
			patterns.push_back(std::move(trimmed));
	}
	return patterns;
}

Result<bool> remove_ignore_pattern(const Repository& repository, const std::string& pattern, IgnoreLocation location)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (pattern.empty())
		return Error::invalidArgument("empty pattern");

	namespace fs = std::filesystem;
	const fs::path file = ignore_file_path(repository, location);
	if (file.empty())
		return Error::usage("no ignore file for this location");

	Result<std::string> existing = read_file_or_empty(file);
	if (!existing)
		return existing.error();

	// drop every line exactly equal to the pattern; keep the rest
	// (and the file's other content, interior blank lines included)
	std::vector<std::string> lines = detail::split(existing.value(), '\n');
	if (!lines.empty() && lines.back().empty())
		lines.pop_back(); // artifact of the trailing newline

	std::string kept;
	bool removed = false;
	for (const std::string& line : lines)
	{
		if (detail::trim_right(line) == pattern)
		{
			removed = true;
			continue;
		}
		kept += line;
		kept += '\n';
	}
	if (!removed)
		return false;
	Result<void> written = write_file(file, kept);
	if (!written)
		return written.error();
	return true;
}

Result<std::vector<IgnoredPath>> check_ignore(const Repository& repository, const std::vector<std::string>& paths)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (paths.empty())
		return std::vector<IgnoredPath>{};

	// `git check-ignore -v` prints one line per ignored path:
	//   "<source>:<linenum>:<pattern>\t<path>"
	// (-z is only valid with --stdin; run_git disables path quoting, so
	// the plain output splits cleanly at the tab)
	std::vector<std::string> args{"check-ignore", "--verbose", "--"};
	args.insert(args.end(), paths.begin(), paths.end());
	ProcessResult proc = run_git(repository.cli_dir(), args);

	// git check-ignore exits 0 when something matched, 1 when nothing
	// matched; anything else is a real failure
	if (proc.exit_code != 0 && proc.exit_code != 1)
		return Error::process("git check-ignore failed: " + proc.err, proc.exit_code);

	std::vector<IgnoredPath> ignored;
	for (const std::string& raw_line : detail::split(proc.out, '\n'))
	{
		const std::string line = detail::trim_right(raw_line);
		const std::size_t tab = line.find('\t');
		if (tab == std::string::npos)
			continue; // chatter, never expected with -v

		IgnoredPath entry;
		entry.path = line.substr(tab + 1);
		const auto fields = detail::split_max(line.substr(0, tab), ':', 3);
		if (fields.size() == 3)
		{
			entry.source = fields[0];
			entry.line = std::atoi(fields[1].c_str());
			entry.pattern = fields[2];
		}
		if (!entry.path.empty())
			ignored.push_back(std::move(entry));
	}
	return ignored;
}

Result<bool> is_ignored(const Repository& repository, const std::string& path)
{
	Result<std::vector<IgnoredPath>> ignored = check_ignore(repository, {path});
	if (!ignored)
		return ignored.error();
	return !ignored.value().empty();
}

} // namespace tgitcore
