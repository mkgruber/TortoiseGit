// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Remotes (libgit2) and network operations (git CLI, never libgit2 —
// see the header comment for the rationale).

#include "tgitcore/sync.hpp"

#include "libgit2.hpp"
#include "tgitcore/process.hpp"

#include <algorithm>

namespace tgitcore
{

Result<std::vector<RemoteEntry>> list_remotes(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	git_strarray names{};
	const int rc = git_remote_list(&names, repository.raw());
	if (rc != 0)
	{
		git_strarray_dispose(&names);
		return detail::make_git_error("git_remote_list", rc);
	}

	std::vector<RemoteEntry> remotes;
	remotes.reserve(names.count);
	for (std::size_t i = 0; i < names.count; ++i)
	{
		git_remote* remote_raw = nullptr;
		if (git_remote_lookup(&remote_raw, repository.raw(), names.strings[i]) != 0)
			continue;
		detail::RemotePtr remote{remote_raw};

		RemoteEntry entry;
		const char* name = git_remote_name(remote.get());
		entry.name = name ? name : names.strings[i];
		const char* url = git_remote_url(remote.get());
		entry.url = url ? url : "";
		const char* push_url = git_remote_pushurl(remote.get());
		entry.push_url = push_url ? push_url : "";
		remotes.push_back(std::move(entry));
	}

	git_strarray_dispose(&names);
	std::sort(remotes.begin(), remotes.end(), [](const RemoteEntry& a, const RemoteEntry& b) { return a.name < b.name; });
	return remotes;
}

namespace
{

Result<ProcessResult> run_remote_command(const Repository& repository, const char* command, const std::string& remote, const std::vector<std::string>& refspecs)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	std::vector<std::string> args{command, remote};
	args.insert(args.end(), refspecs.begin(), refspecs.end());

	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process(std::string("git ") + command + " " + remote + " failed: " + proc.err, proc.exit_code);
	return proc;
}

} // namespace

Result<ProcessResult> fetch(const Repository& repository, const std::string& remote, const std::vector<std::string>& refspecs)
{
	return run_remote_command(repository, "fetch", remote.empty() ? "origin" : remote, refspecs);
}

Result<ProcessResult> pull(const Repository& repository, const std::string& remote, const std::vector<std::string>& refspecs)
{
	return run_remote_command(repository, "pull", remote.empty() ? "origin" : remote, refspecs);
}

Result<ProcessResult> push(const Repository& repository, const std::string& remote, const std::vector<std::string>& refspecs)
{
	return run_remote_command(repository, "push", remote.empty() ? "origin" : remote, refspecs);
}

} // namespace tgitcore
