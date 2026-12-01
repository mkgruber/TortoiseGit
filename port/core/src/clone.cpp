// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Clone: libgit2 for local sources, git CLI otherwise (see header).

#include "tgitcore/clone.hpp"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "libgit2.hpp"
#include "tgitcore/process.hpp"
#include "utils.hpp"

namespace tgitcore
{

bool is_local_clone_url(const std::string& url)
{
	if (detail::starts_with(url, "file://"))
		return true;

	// any URL scheme makes it remote
	if (url.find("://") != std::string::npos)
		return false;

	// scp-like syntax (host:path) is remote; the colon precedes any slash
	const std::size_t colon = url.find(':');
	if (colon != std::string::npos)
	{
		const std::size_t slash = url.find('/');
		if (slash == std::string::npos || colon < slash)
			return false;
	}
	return true; // plain local path (relative or absolute)
}

Result<std::string> clone_local(const std::string& url_in, const std::string& path, const CloneOptions& options)
{
	if (url_in.empty() || path.empty())
		return Error::invalidArgument("empty url or path");

	// libgit2 does not support shallow fetches on the local transport on any
	// version ("shallow fetch is not supported by the local transport"), and
	// git_fetch_options.depth does not even exist before libgit2 1.8. Route
	// depth-restricted clones through the git CLI instead, which honors
	// --depth for file:// URLs and warns+ignores it for plain local paths
	// (same behavior as upstream TortoiseGit, which always clones via git.exe).
	if (options.depth > 0)
	{
		Result<ProcessResult> proc = clone_via_cli(url_in, path, options);
		if (!proc)
			return proc.error();
		return path;
	}

	detail::ensure_libgit2();

	std::string url = url_in;
	if (detail::starts_with(url, "file://"))
		url = url.substr(7); // plain paths avoid host-parsing surprises

	// payload for the transfer progress callbacks; lives until git_clone returns
	struct ProgressPayload
	{
		const CloneOptions* options;
	};

	auto transfer_progress = [](const git_transfer_progress* stats, void* payload) -> int {
		const ProgressPayload* data = static_cast<const ProgressPayload*>(payload);
		if (!data || !data->options->progress)
			return 0;
		char buffer[128];
		std::snprintf(buffer, sizeof(buffer), "receiving objects: %u/%u",
			static_cast<unsigned>(stats->received_objects), static_cast<unsigned>(stats->total_objects));
		data->options->progress(buffer);
		return 0;
	};

	// local clones do not stream transfer progress; the per-ref updates
	// give the caller a signal that work is happening
	auto update_tips = [](const char* refname, const git_oid*, const git_oid*, void* payload) -> int {
		const ProgressPayload* data = static_cast<const ProgressPayload*>(payload);
		if (!data || !data->options->progress)
			return 0;
		data->options->progress(std::string{"updating ref: "} + refname);
		return 0;
	};

	git_clone_options clone_opts = GIT_CLONE_OPTIONS_INIT;
	if (!options.branch.empty())
		clone_opts.checkout_branch = options.branch.c_str();

	git_repository* cloned_raw = nullptr;
	int rc = 0;
	if (options.progress)
	{
		ProgressPayload payload{&options};
		clone_opts.fetch_opts.callbacks.transfer_progress = transfer_progress;
		clone_opts.fetch_opts.callbacks.update_tips = update_tips;
		clone_opts.fetch_opts.callbacks.payload = &payload;
		rc = git_clone(&cloned_raw, url.c_str(), path.c_str(), &clone_opts);
	}
	else
	{
		rc = git_clone(&cloned_raw, url.c_str(), path.c_str(), &clone_opts);
	}
	if (rc != 0)
		return detail::make_git_error("clone of '" + url_in + "' failed", rc);
	detail::RepositoryPtr cloned{cloned_raw};

	if (options.recursive)
	{
		ProcessResult proc = run_process(git_binary_name(), {"-C", path, "submodule", "update", "--init", "--recursive"}, {});
		if (proc.exit_code != 0)
			return Error::process("git submodule update --init --recursive failed: " + proc.err, proc.exit_code);
	}
	return path;
}

Result<ProcessResult> clone_via_cli(const std::string& url, const std::string& path, const CloneOptions& options)
{
	if (url.empty() || path.empty())
		return Error::invalidArgument("empty url or path");

	std::vector<std::string> args{"clone"};
	if (!options.branch.empty())
	{
		args.push_back("--branch");
		args.push_back(options.branch);
	}
	if (options.depth > 0)
	{
		args.push_back("--depth");
		args.push_back(std::to_string(options.depth));
	}
	if (options.recursive)
		args.push_back("--recurse-submodules");
	args.push_back("--");
	args.push_back(url);
	args.push_back(path);

	ProcessResult proc = run_process(git_binary_name(), args, {});
	if (proc.exit_code != 0)
		return Error::process("git clone " + url + " failed: " + proc.err, proc.exit_code);
	return proc;
}

Result<std::string> clone(const std::string& url, const std::string& path, const CloneOptions& options)
{
	if (url.empty() || path.empty())
		return Error::invalidArgument("empty url or path");
	if (is_local_clone_url(url))
		return clone_local(url, path, options);

	Result<ProcessResult> proc = clone_via_cli(url, path, options);
	if (!proc)
		return proc.error();
	return path;
}

} // namespace tgitcore
