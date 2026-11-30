// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Cleanup via `git clean` (see header comment).

#include "tgitcore/cleanup.hpp"

#include <algorithm>

#include "tgitcore/process.hpp"
#include "utils.hpp"

namespace tgitcore
{

void parse_clean_output(const std::string& output, std::vector<std::string>& files, std::vector<std::string>& dirs)
{
	for (const std::string& raw_line : detail::split(output, '\n'))
	{
		const std::string line = detail::trim_right(raw_line);

		std::string path;
		if (detail::starts_with(line, "Would remove "))
			path = line.substr(13);
		else if (detail::starts_with(line, "Removing "))
			path = line.substr(9);
		else
			continue; // "Skipping repository …" and other chatter
		if (path.empty())
			continue;

		if (!path.empty() && path.back() == '/')
		{
			path.pop_back();
			if (!path.empty())
				dirs.push_back(path);
		}
		else
		{
			files.push_back(path);
		}
	}
}

Result<CleanResult> cleanup(const Repository& repository, const CleanOptions& options)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	auto run_pass = [&repository, &options](bool with_ignored, bool dry_run) -> Result<ProcessResult> {
		std::vector<std::string> args{"clean"};
		args.push_back(dry_run ? "--dry-run" : "-f");
		if (options.remove_untracked_dirs)
			args.push_back("-d");
		if (with_ignored)
			args.push_back("-x");
		ProcessResult proc = run_git(repository.cli_dir(), args);
		if (proc.exit_code != 0)
			return Error::process("git clean failed: " + proc.err, proc.exit_code);
		return proc;
	};

	CleanResult result;

	// untracked pass always runs
	Result<ProcessResult> untracked = run_pass(false, options.dry_run);
	if (!untracked)
		return untracked.error();
	parse_clean_output(untracked.value().out, result.files, result.dirs);

	if (!options.include_ignored)
		return result;

	if (options.dry_run)
	{
		// -x listing is a superset: ignored = all minus untracked
		Result<ProcessResult> all = run_pass(true, true);
		if (!all)
			return all.error();

		std::vector<std::string> all_files;
		std::vector<std::string> all_dirs;
		parse_clean_output(all.value().out, all_files, all_dirs);

		std::sort(result.files.begin(), result.files.end());
		std::sort(result.dirs.begin(), result.dirs.end());
		for (const std::string& path : all_files)
			if (!std::binary_search(result.files.begin(), result.files.end(), path))
				result.ignored_files.push_back(path);
		for (const std::string& path : all_dirs)
			if (!std::binary_search(result.dirs.begin(), result.dirs.end(), path))
				result.ignored_dirs.push_back(path);
		return result;
	}

	// real run: after the untracked pass everything left over is ignored
	Result<ProcessResult> ignored = run_pass(true, false);
	if (!ignored)
		return ignored.error();
	parse_clean_output(ignored.value().out, result.ignored_files, result.ignored_dirs);
	return result;
}

} // namespace tgitcore
