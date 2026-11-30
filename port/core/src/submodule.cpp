// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Submodule basics via the git CLI (see header comment).

#include "tgitcore/submodule.hpp"

#include "libgit2.hpp"
#include "tgitcore/process.hpp"
#include "utils.hpp"

namespace tgitcore
{

bool parse_submodule_status_line(const std::string& line_in, SubmoduleEntry& entry)
{
	const std::string line = detail::trim_right(line_in);
	if (line.empty())
		return false;

	// format: "<prefix><40-hex> <path>[ (<describe>)], prefix one of " -+U"
	const char prefix = line[0];
	if (prefix != ' ' && prefix != '-' && prefix != '+' && prefix != 'U')
		return false;

	const std::size_t space = line.find(' ', 1);
	if (space == std::string::npos)
		return false;

	entry.status = prefix;
	entry.hash = detail::trim(line.substr(1, space - 1));
	if (entry.hash.empty())
		return false;

	const std::size_t describe_at = line.find(" (", space + 1);
	if (describe_at != std::string::npos && !line.empty() && line.back() == ')')
	{
		entry.path = line.substr(space + 1, describe_at - space - 1);
		entry.describe = line.substr(describe_at + 2, line.size() - describe_at - 3);
	}
	else
	{
		entry.path = line.substr(space + 1);
		entry.describe.clear();
	}
	return !entry.path.empty();
}

Result<std::vector<SubmoduleEntry>> submodule_list(const Repository& repository, bool recursive)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	std::vector<std::string> args{"submodule", "status"};
	if (recursive)
		args.push_back("--recursive");
	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git submodule status failed: " + proc.err, proc.exit_code);

	std::vector<SubmoduleEntry> entries;
	for (const std::string& raw_line : detail::split(proc.out, '\n'))
	{
		SubmoduleEntry entry;
		if (parse_submodule_status_line(raw_line, entry))
			entries.push_back(std::move(entry));
	}
	return entries;
}

Result<ProcessResult> submodule_summary(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	ProcessResult proc = run_git(repository.cli_dir(), {"submodule", "summary"});
	if (proc.exit_code != 0)
		return Error::process("git submodule summary failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> submodule_update(const Repository& repository, bool init, bool recursive, const std::string& path)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	std::vector<std::string> args{"submodule", "update"};
	if (init)
		args.push_back("--init");
	if (recursive)
		args.push_back("--recursive");
	if (!path.empty())
	{
		args.push_back("--");
		args.push_back(path);
	}
	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git submodule update failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> submodule_init(const Repository& repository, const std::string& path)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	std::vector<std::string> args{"submodule", "init"};
	if (!path.empty())
		args.push_back(path);
	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git submodule init failed: " + proc.err, proc.exit_code);
	return proc;
}

} // namespace tgitcore
