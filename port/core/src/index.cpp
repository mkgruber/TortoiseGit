// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcore/index.hpp"

#include <filesystem>

namespace tgitcore
{

namespace
{

Result<void> validate_paths(const std::vector<std::string>& paths)
{
	for (const std::string& candidate : paths)
	{
		const std::filesystem::path path{candidate};
		bool unsafe = candidate.empty() || candidate.find('\0') != std::string::npos || path.is_absolute();
		for (const std::filesystem::path& part : path)
		{
			if (part == ".." || part == ".git")
				unsafe = true;
		}
		if (unsafe)
			return Error::invalidArgument("path '" + candidate + "' must stay inside the worktree");
	}
	return {};
}

const char* reset_mode_name(ResetMode mode)
{
	switch (mode)
	{
	case ResetMode::Soft:
		return "soft";
	case ResetMode::Mixed:
		return "mixed";
	case ResetMode::Hard:
		return "hard";
	}
	return "mixed";
}

} // namespace

Result<ProcessResult> add_paths(const Repository& repository, const std::vector<std::string>& paths)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (repository.is_bare())
		return Error::usage("repository has no worktree");
	Result<void> valid_paths = validate_paths(paths);
	if (!valid_paths)
		return valid_paths.error();

	std::vector<std::string> args{"add", "--all"};
	if (!paths.empty())
	{
		args.push_back("--");
		args.insert(args.end(), paths.begin(), paths.end());
	}
	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git add failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> remove_paths(const Repository& repository, const std::vector<std::string>& paths,
		const RemoveOptions& options)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (repository.is_bare())
		return Error::usage("repository has no worktree");
	if (paths.empty())
		return Error::invalidArgument("remove requires at least one path");
	Result<void> valid_paths = validate_paths(paths);
	if (!valid_paths)
		return valid_paths.error();

	std::vector<std::string> args{"rm"};
	if (options.index_only)
		args.push_back("--cached");
	if (options.force)
		args.push_back("--force");
	if (options.recursive)
		args.push_back("-r");
	args.push_back("--");
	args.insert(args.end(), paths.begin(), paths.end());

	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git rm failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<ProcessResult> reset_repository(const Repository& repository, ResetMode mode,
		const std::string& target, const std::vector<std::string>& paths)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (mode != ResetMode::Mixed && !paths.empty())
		return Error::invalidArgument("only mixed reset accepts path filters");
	if (repository.is_bare() && !paths.empty())
		return Error::usage("repository has no worktree");
	Result<void> valid_paths = validate_paths(paths);
	if (!valid_paths)
		return valid_paths.error();

	const std::string revision = target.empty() ? "HEAD" : target;
	if (revision.front() == '-')
		return Error::invalidArgument("invalid reset target '" + revision + "'");

	std::vector<std::string> args{"reset", std::string{"--"} + reset_mode_name(mode), revision};
	if (!paths.empty())
	{
		args.push_back("--");
		args.insert(args.end(), paths.begin(), paths.end());
	}

	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git reset --" + std::string{reset_mode_name(mode)} + " " + revision
			+ " failed: " + proc.err, proc.exit_code);
	return proc;
}

} // namespace tgitcore
