// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Stash handling via the git CLI (see header comment for the rationale).

#include "tgitcore/stash.hpp"

#include "tgitcore/process.hpp"
#include "utils.hpp"

#include <cstdlib>

namespace tgitcore
{

namespace
{

constexpr char FIELD_SEP = '\x1f';

} // namespace

Result<std::vector<StashEntry>> stash_list(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	// %gd = ref ("stash@{0}"), %H = hash, %s = subject, %ct = committer time
	ProcessResult proc = run_git(repository.cli_dir(),
		{"stash", "list", "--format=%gd\x1f%H\x1f%s\x1f%ct"});
	if (proc.exit_code != 0)
		return Error::process("git stash list failed: " + proc.err, proc.exit_code);

	std::vector<StashEntry> stashes;
	std::vector<std::string> lines = detail::split(proc.out, '\n');
	for (std::string& line : lines)
	{
		line = detail::trim_right(line);
		if (line.empty())
			continue;

		auto fields = detail::split(line, FIELD_SEP);
		if (fields.size() != 4)
			continue;

		StashEntry entry;
		entry.ref = fields[0];
		entry.hash = fields[1];
		entry.subject = fields[2];
		entry.date = std::strtoll(fields[3].c_str(), nullptr, 10);
		stashes.push_back(std::move(entry));
	}
	return stashes;
}

Result<ProcessResult> stash_push(const Repository& repository, const std::string& message, bool keep_index, const std::vector<std::string>& paths)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	std::vector<std::string> args{"stash", "push"};
	if (keep_index)
		args.push_back("--keep-index");
	if (!message.empty())
	{
		args.push_back("-m");
		args.push_back(message);
	}
	if (!paths.empty())
	{
		args.push_back("--");
		args.insert(args.end(), paths.begin(), paths.end());
	}

	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git stash push failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> stash_pop(const Repository& repository, const std::string& stash_ref)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	ProcessResult proc = run_git(repository.cli_dir(), {"stash", "pop", stash_ref.empty() ? "stash@{0}" : stash_ref});
	if (proc.exit_code != 0)
		return Error::process("git stash pop failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> stash_apply(const Repository& repository, const std::string& stash_ref)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	ProcessResult proc = run_git(repository.cli_dir(), {"stash", "apply", stash_ref.empty() ? "stash@{0}" : stash_ref});
	if (proc.exit_code != 0)
		return Error::process("git stash apply failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> stash_drop(const Repository& repository, const std::string& stash_ref)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	ProcessResult proc = run_git(repository.cli_dir(), {"stash", "drop", stash_ref.empty() ? "stash@{0}" : stash_ref});
	if (proc.exit_code != 0)
		return Error::process("git stash drop failed: " + proc.err, proc.exit_code);
	return proc;
}

} // namespace tgitcore
