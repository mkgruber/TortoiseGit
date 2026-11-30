// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// The `tgit` CLI exposes libtgitcore over subcommands and doubles as the
// integration-test surface for the library. Human-readable output by
// default, JSON with --porcelain.
//
// Exit codes: 0 success, 1 git/runtime error, 2 usage error.

#include "tgitcore/branch.hpp"
#include "tgitcore/commit.hpp"
#include "tgitcore/config.hpp"
#include "tgitcore/diff.hpp"
#include "tgitcore/error.hpp"
#include "tgitcore/log.hpp"
#include "tgitcore/process.hpp"
#include "tgitcore/repo.hpp"
#include "tgitcore/status.hpp"
#include "tgitcore/stash.hpp"
#include "tgitcore/sync.hpp"

#include "json.hpp"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#ifndef TGITCORE_VERSION
#define TGITCORE_VERSION "0.1.0"
#endif

using namespace tgitcore;

namespace
{

int usage(std::ostream& out = std::cout)
{
	out << "tgit - TortoiseGit cross-platform core CLI (libtgitcore " << TGITCORE_VERSION << ")\n"
	    << "\n"
	    << "Usage: tgit <command> [options] [--] [paths]\n"
	    << "\n"
	    << "Commands:\n"
	    << "  status [path]            working tree and index status\n"
	    << "  log [-n N] [--all] [--range A..B] [-- path]\n"
	    << "                           commit history (newest first)\n"
	    << "  branch [--all]           list branches (local only; --all adds remotes)\n"
	    << "  branch --create <name> [start-ref]\n"
	    << "                           create a branch (default start: HEAD)\n"
	    << "  branch --switch <name> | switch <name>\n"
	    << "                           switch to a branch\n"
	    << "  branch --delete [--force] <name>\n"
	    << "                           delete a branch\n"
	    << "  commit -m <message> [--amend] [--allow-empty] [-- paths]\n"
	    << "                           stage paths (if given) and commit\n"
	    << "  config get <name>        read a config value\n"
	    << "  config set <name> <value> [--global]\n"
	    << "                           write a config value (default: repository)\n"
	    << "  config unset <name> [--global]\n"
	    << "                           remove a config key\n"
	    << "  diff [--cached] [--numstat] [-- paths]\n"
	    << "                           diff as text or per-file statistics\n"
	    << "  stash list | stash push [-k] [-m <msg>] [-- paths] | stash pop|apply|drop [stash@{n}]\n"
	    << "                           stash operations\n"
	    << "  remote                   list configured remotes\n"
	    << "  fetch|pull|push [remote [refspec...]]\n"
	    << "                           network operations via the git CLI\n"
	    << "  version                  print the version\n"
	    << "\n"
	    << "Options:\n"
	    << "  --porcelain              machine-readable JSON output\n"
	    << "  --help, -h               this help\n"
	    << "  --version, -v            print the version\n"
	    << "\n"
	    << "Exit codes: 0 success, 1 git/runtime error, 2 usage error.\n"
	    << "List commands print a JSON array, others a single JSON object.\n";
	return 2;
}

int fail(const Error& error)
{
	std::cerr << "tgit: error: " << error.message << std::endl;
	return 1;
}

int fail_usage(const std::string& message)
{
	std::cerr << "tgit: usage error: " << message << std::endl;
	std::cerr << "Run 'tgit --help' for usage." << std::endl;
	return 2;
}

/// Opens the repository containing `path` (or the current directory).
Result<Repository> open_repo(const std::string& path)
{
	return Repository::open(path.empty() ? "." : path);
}

// ---------------------------------------------------------------------------
// status

int cmd_status(const std::vector<std::string>& args, bool porcelain)
{
	std::string path;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("status: unknown option '" + arg + "'");
		if (path.empty())
			path = arg;
		else
			return fail_usage("status: too many arguments");
	}

	Result<Repository> repository = open_repo(path);
	if (!repository)
		return fail(repository.error());

	Result<std::vector<FileStatusEntry>> entries = status(repository.value());
	if (!entries)
		return fail(entries.error());

	Result<std::string> branch = current_branch(repository.value());
	const std::string branch_name = branch ? branch.value() : (repository.value().head_detached() ? "(detached)" : "");

	if (porcelain)
	{
		cli::JsonArray array{std::cout};
		for (const FileStatusEntry& entry : entries.value())
		{
			cli::JsonObject object;
			object.add("path", entry.path);
			object.add_int("x", entry.x);
			object.add_int("y", entry.y);
			if (!entry.orig_path.empty())
				object.add("origPath", entry.orig_path);
			object.add_bool("staged", entry.staged());
			object.add_bool("unmerged", entry.unmerged());
			array.add(object);
		}
		return 0;
	}

	std::cout << "On branch " << (branch_name.empty() ? "(detached)" : branch_name) << "\n";

	std::vector<const FileStatusEntry*> staged;
	std::vector<const FileStatusEntry*> unstaged;
	std::vector<const FileStatusEntry*> unmerged;
	std::vector<const FileStatusEntry*> untracked;
	for (const FileStatusEntry& entry : entries.value())
	{
		if (entry.unmerged())
			unmerged.push_back(&entry);
		else if (entry.untracked())
			untracked.push_back(&entry);
		else
		{
			if (entry.staged())
				staged.push_back(&entry);
			if (entry.y != ' ')
				unstaged.push_back(&entry);
		}
	}

	auto print_section = [](const char* title, const std::vector<const FileStatusEntry*>& list)
	{
		if (list.empty())
			return;
		std::cout << "\n" << title << ":\n";
		for (const FileStatusEntry* entry : list)
			std::cout << "  " << entry->x << entry->y << "  " << entry->path << "\n";
	};

	print_section("Changes to be committed", staged);
	print_section("Changes not staged for commit", unstaged);
	print_section("Unmerged paths", unmerged);
	print_section("Untracked files", untracked);

	if (staged.empty() && unstaged.empty() && unmerged.empty() && untracked.empty())
		std::cout << "nothing to commit, working tree clean\n";
	else if (staged.empty() && unmerged.empty())
		std::cout << "no changes added to commit\n";
	return 0;
}

// ---------------------------------------------------------------------------
// log

int cmd_log(const std::vector<std::string>& args, bool porcelain)
{
	LogOptions options;
	bool have_path = false;
	bool dashdash = false;

	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (dashdash)
		{
			if (!options.path.empty())
				return fail_usage("log: only one path filter is supported");
			options.path = arg;
			have_path = true;
			continue;
		}
		if (arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (arg == "--porcelain")
			continue;
		if (arg == "--all")
		{
			options.all = true;
			continue;
		}
		if ((arg == "-n" || arg == "--max-count") && i + 1 < args.size())
		{
			options.max_count = std::atoi(args[++i].c_str());
			continue;
		}
		if (arg.rfind("--range=", 0) == 0)
		{
			options.range = arg.substr(8);
			continue;
		}
		if (arg == "--range" && i + 1 < args.size())
		{
			options.range = args[++i];
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("log: unknown option '" + arg + "'");
		if (options.range.empty())
			options.range = arg; // bare revision
		else if (!have_path)
		{
			options.path = arg;
			have_path = true;
		}
		else
			return fail_usage("log: too many arguments");
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<std::vector<RevisionEntry>> revisions = log(repository.value(), options);
	if (!revisions)
		return fail(revisions.error());

	if (porcelain)
	{
		cli::JsonArray array{std::cout};
		for (const RevisionEntry& entry : revisions.value())
		{
			cli::JsonObject object;
			object.add("hash", entry.hash);
			object.add("abbrev", entry.abbrev);
			object.add("author", entry.author);
			object.add("authorEmail", entry.author_email);
			object.add("committer", entry.committer);
			object.add("committerEmail", entry.committer_email);
			object.add_int("date", entry.commit_time);
			object.add("subject", entry.subject);
			object.add("body", entry.body);
			object.add_int("parentCount", entry.parent_count);
			object.add_string_array("refs", entry.refs);
			array.add(object);
		}
		return 0;
	}

	for (const RevisionEntry& entry : revisions.value())
		std::cout << format_revision_oneline(entry) << "\n";
	return 0;
}

// ---------------------------------------------------------------------------
// branch

int cmd_branch(const std::vector<std::string>& args, bool porcelain)
{
	bool all = false;
	std::string create_name;
	std::string switch_name;
	std::string delete_name;
	std::string start_ref;
	bool force_delete = false;

	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (arg == "--porcelain" || arg == "-h" || arg == "--help")
			continue;
		if (arg == "--all" || arg == "-a")
		{
			all = true;
			continue;
		}
		if (arg == "--create" || arg == "-c")
		{
			if (i + 1 >= args.size())
				return fail_usage("branch: --create needs a branch name");
			create_name = args[++i];
			continue;
		}
		if (arg == "--switch")
		{
			if (i + 1 >= args.size())
				return fail_usage("branch: --switch needs a branch name");
			switch_name = args[++i];
			continue;
		}
		if (arg == "--delete" || arg == "-d")
		{
			if (i + 1 >= args.size())
				return fail_usage("branch: --delete needs a branch name");
			delete_name = args[++i];
			continue;
		}
		if (arg == "--force" || arg == "-f")
		{
			force_delete = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("branch: unknown option '" + arg + "'");
		start_ref = arg;
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	if (!create_name.empty())
	{
		Result<std::string> created = create_branch(repository.value(), create_name, start_ref);
		if (!created)
			return fail(created.error());
		std::cout << "Created branch " << created.value() << "\n";
		return 0;
	}

	if (!switch_name.empty())
	{
		Result<ProcessResult> switched = switch_branch(repository.value(), switch_name);
		if (!switched)
			return fail(switched.error());
		std::cout << "Switched to branch '" << switch_name << "'\n";
		return 0;
	}

	if (!delete_name.empty())
	{
		Result<ProcessResult> deleted = delete_branch(repository.value(), delete_name, force_delete);
		if (!deleted)
			return fail(deleted.error());
		std::cout << "Deleted branch " << delete_name << "\n";
		return 0;
	}

	Result<std::vector<BranchEntry>> branches = list_branches(repository.value(), all);
	if (!branches)
		return fail(branches.error());

	Result<std::string> head = current_branch(repository.value());
	const std::string head_name = head ? head.value() : "";

	if (porcelain)
	{
		std::vector<std::string> branch_objects;
		for (const BranchEntry& entry : branches.value())
		{
			cli::JsonObject object;
			object.add("name", entry.name);
			object.add("type", entry.type == BranchType::Remote ? "remote" : "local");
			object.add_bool("current", entry.is_head);
			if (!entry.upstream.empty())
				object.add("upstream", entry.upstream);
			branch_objects.push_back(object.str());
		}
		cli::JsonObject object;
		object.add("current", head_name);
		object.add_raw("branches", "[" + detail::join(branch_objects, ",") + "]");
		std::cout << object.str() << "\n";
		return 0;
	}

	for (const BranchEntry& entry : branches.value())
	{
		std::cout << (entry.is_head ? "* " : "  ");
		if (entry.type == BranchType::Remote)
			std::cout << "remotes/";
		std::cout << entry.name;
		if (!entry.upstream.empty())
			std::cout << " [" << entry.upstream << "]";
		std::cout << "\n";
	}
	return 0;
}

// ---------------------------------------------------------------------------
// commit

int cmd_commit(const std::vector<std::string>& args, bool porcelain)
{
	std::string message;
	CommitOptions options;
	std::vector<std::string> paths;
	bool dashdash = false;

	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (dashdash)
		{
			paths.push_back(arg);
			continue;
		}
		if (arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (arg == "--porcelain")
			continue;
		if ((arg == "-m" || arg == "--message") && i + 1 < args.size())
		{
			message = args[++i];
			continue;
		}
		if (arg.rfind("--message=", 0) == 0)
		{
			message = arg.substr(10);
			continue;
		}
		if (arg == "--amend")
		{
			options.amend = true;
			continue;
		}
		if (arg == "--allow-empty")
		{
			options.allow_empty = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("commit: unknown option '" + arg + "'");
		return fail_usage("commit: use -m <message>; paths must follow '--'");
	}

	if (message.empty())
		return fail_usage("commit: -m <message> is required");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	if (!paths.empty())
	{
		Result<void> staged = stage(repository.value(), paths);
		if (!staged)
			return fail(staged.error());
	}

	Result<std::string> hash = commit(repository.value(), message, options);
	if (!hash)
		return fail(hash.error());

	const std::string abbrev = hash.value().substr(0, 7);
	Result<std::string> branch = current_branch(repository.value());
	const std::string branch_name = branch ? branch.value() : "";

	std::string subject;
	std::string body;
	split_message(message, subject, body);

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("hash", hash.value());
		object.add("abbrev", abbrev);
		object.add("branch", branch_name);
		object.add("subject", subject);
		std::cout << object.str() << "\n";
		return 0;
	}

	std::cout << "[" << (branch_name.empty() ? "(detached)" : branch_name) << " " << abbrev << "] " << subject << "\n";
	return 0;
}

// ---------------------------------------------------------------------------
// config

int cmd_config(const std::vector<std::string>& args, bool porcelain)
{
	bool global = false;
	std::vector<std::string> positional;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (arg == "--global")
		{
			global = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("config: unknown option '" + arg + "'");
		positional.push_back(arg);
	}

	if (positional.empty())
		return fail_usage("config: expected get|set|unset");

	const std::string& action = positional[0];
	Result<Repository> repository = Repository{};
	if (!global)
	{
		repository = open_repo("");
		if (!repository)
			return fail(repository.error());
	}

	if (action == "get")
	{
		if (positional.size() != 2)
			return fail_usage("config get <name>");
		Result<std::optional<std::string>> value =
			global ? get_global_config(positional[1]) : get_config(repository.value(), positional[1]);
		if (!value)
			return fail(value.error());
		if (!value.value().has_value())
		{
			std::cerr << "tgit: config: '" << positional[1] << "' is not set" << std::endl;
			return 1;
		}
		if (porcelain)
		{
			cli::JsonObject object;
			object.add("name", positional[1]);
			object.add("value", value.value().value());
			std::cout << object.str() << "\n";
		}
		else
		{
			std::cout << value.value().value() << "\n";
		}
		return 0;
	}

	if (action == "set")
	{
		if (positional.size() != 3)
			return fail_usage("config set <name> <value> [--global]");
		Result<void> written = global
			? set_config(Repository{}, positional[1], positional[2], ConfigLevel::Global)
			: set_config(std::move(repository.value()), positional[1], positional[2], ConfigLevel::Repository);
		if (!written)
			return fail(written.error());
		if (porcelain)
		{
			cli::JsonObject object;
			object.add("name", positional[1]);
			object.add("value", positional[2]);
			object.add("level", global ? "global" : "repository");
			std::cout << object.str() << "\n";
		}
		return 0;
	}

	if (action == "unset")
	{
		if (positional.size() != 2)
			return fail_usage("config unset <name> [--global]");
		Result<void> removed = global
			? unset_config(Repository{}, positional[1], ConfigLevel::Global)
			: unset_config(std::move(repository.value()), positional[1], ConfigLevel::Repository);
		if (!removed)
			return fail(removed.error());
		if (porcelain)
		{
			cli::JsonObject object;
			object.add("name", positional[1]);
			object.add_bool("removed", true);
			std::cout << object.str() << "\n";
		}
		return 0;
	}

	return fail_usage("config: unknown action '" + action + "' (expected get|set|unset)");
}

// ---------------------------------------------------------------------------
// diff

int cmd_diff(const std::vector<std::string>& args, bool porcelain)
{
	bool cached = false;
	bool numstat = false;
	std::vector<std::string> paths;
	bool dashdash = false;

	for (const std::string& arg : args)
	{
		if (dashdash)
		{
			paths.push_back(arg);
			continue;
		}
		if (arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (arg == "--porcelain")
			continue;
		if (arg == "--cached" || arg == "--staged")
		{
			cached = true;
			continue;
		}
		if (arg == "--numstat")
		{
			numstat = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("diff: unknown option '" + arg + "'");
		paths.push_back(arg);
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	if (numstat)
	{
		Result<std::vector<NumStatEntry>> stats = diff_numstat(repository.value(), cached, paths);
		if (!stats)
			return fail(stats.error());
		if (porcelain)
		{
			cli::JsonArray array{std::cout};
			for (const NumStatEntry& entry : stats.value())
			{
				cli::JsonObject object;
				object.add("path", entry.path);
				if (!entry.orig_path.empty())
					object.add("origPath", entry.orig_path);
				object.add_int("added", entry.added);
				object.add_int("deleted", entry.deleted);
				object.add_bool("binary", entry.binary);
				array.add(object);
			}
			return 0;
		}
		for (const NumStatEntry& entry : stats.value())
		{
			std::cout << (entry.binary ? "-" : std::to_string(entry.added)) << "\t"
			          << (entry.binary ? "-" : std::to_string(entry.deleted)) << "\t" << entry.path;
			if (!entry.orig_path.empty())
				std::cout << "\t" << entry.orig_path;
			std::cout << "\n";
		}
		return 0;
	}

	Result<std::string> text = diff_text(repository.value(), cached, paths);
	if (!text)
		return fail(text.error());
	if (porcelain)
	{
		cli::JsonObject object;
		object.add("diff", text.value());
		std::cout << object.str() << "\n";
		return 0;
	}
	std::cout << text.value();
	return 0;
}

// ---------------------------------------------------------------------------
// stash

int cmd_stash(const std::vector<std::string>& args, bool porcelain)
{
	std::string action = "push";
	std::string message;
	bool keep_index = false;
	std::vector<std::string> rest;
	bool dashdash = false;

	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (dashdash)
		{
			rest.push_back(arg);
			continue;
		}
		if (arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (arg == "--porcelain")
			continue;
		if (arg == "-k" || arg == "--keep-index")
		{
			keep_index = true;
			continue;
		}
		if ((arg == "-m" || arg == "--message") && i + 1 < args.size())
		{
			message = args[++i];
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("stash: unknown option '" + arg + "'");
		if (action == "push" && (arg == "list" || arg == "push" || arg == "pop" || arg == "apply" || arg == "drop"))
		{
			action = arg;
			continue;
		}
		rest.push_back(arg);
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	if (action == "list")
	{
		Result<std::vector<StashEntry>> stashes = stash_list(repository.value());
		if (!stashes)
			return fail(stashes.error());
		if (porcelain)
		{
			cli::JsonArray array{std::cout};
			for (const StashEntry& entry : stashes.value())
			{
				cli::JsonObject object;
				object.add("ref", entry.ref);
				object.add("hash", entry.hash);
				object.add("subject", entry.subject);
				object.add_int("date", entry.date);
				array.add(object);
			}
			return 0;
		}
		for (const StashEntry& entry : stashes.value())
			std::cout << entry.ref << ": " << entry.subject << "\n";
		return 0;
	}

	Result<ProcessResult> proc = [&]() -> Result<ProcessResult> {
		if (action == "push")
			return stash_push(repository.value(), message, keep_index, rest);
		if (action == "pop")
			return stash_pop(repository.value(), rest.empty() ? "" : rest.front());
		if (action == "apply")
			return stash_apply(repository.value(), rest.empty() ? "" : rest.front());
		return stash_drop(repository.value(), rest.empty() ? "" : rest.front());
	}();
	if (!proc)
		return fail(proc.error());

	if (porcelain)
	{
		cli::JsonObject object;
		object.add_int("exitCode", proc.value().exit_code);
		object.add("stdout", proc.value().out);
		object.add("stderr", proc.value().err);
		std::cout << object.str() << "\n";
		return proc.value().exit_code == 0 ? 0 : 1;
	}

	std::cout << proc.value().out;
	std::cerr << proc.value().err;
	return proc.value().exit_code == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// remote / sync

int cmd_remote(const std::vector<std::string>& args, bool porcelain)
{
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		return fail_usage("remote: unexpected argument '" + arg + "'");
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<std::vector<RemoteEntry>> remotes = list_remotes(repository.value());
	if (!remotes)
		return fail(remotes.error());

	if (porcelain)
	{
		cli::JsonArray array{std::cout};
		for (const RemoteEntry& entry : remotes.value())
		{
			cli::JsonObject object;
			object.add("name", entry.name);
			object.add("url", entry.url);
			if (!entry.push_url.empty())
				object.add("pushUrl", entry.push_url);
			array.add(object);
		}
		return 0;
	}

	for (const RemoteEntry& entry : remotes.value())
	{
		std::cout << entry.name << "\t" << entry.url << " (fetch)\n";
		if (!entry.push_url.empty())
			std::cout << entry.name << "\t" << entry.push_url << " (push)\n";
	}
	return 0;
}

int cmd_sync(const std::string& action, const std::vector<std::string>& args, bool porcelain)
{
	std::string remote;
	std::vector<std::string> refspecs;
	bool have_remote = false;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (!have_remote)
		{
			remote = arg;
			have_remote = true;
		}
		else
		{
			refspecs.push_back(arg);
		}
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<ProcessResult> proc = [&]() -> Result<ProcessResult> {
		if (action == "fetch")
			return fetch(repository.value(), remote, refspecs);
		if (action == "pull")
			return pull(repository.value(), remote, refspecs);
		return push(repository.value(), remote, refspecs);
	}();
	if (!proc)
		return fail(proc.error());

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("command", action);
		object.add("remote", remote.empty() ? "origin" : remote);
		object.add_int("exitCode", proc.value().exit_code);
		object.add("stdout", proc.value().out);
		object.add("stderr", proc.value().err);
		std::cout << object.str() << "\n";
		return proc.value().exit_code == 0 ? 0 : 1;
	}

	std::cout << proc.value().out;
	std::cerr << proc.value().err;
	return proc.value().exit_code == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
	std::vector<std::string> args{argv + 1, argv + argc};
	if (args.empty())
		return usage();

	bool porcelain = false;

	// extract the global --porcelain flag anywhere in the arguments
	std::vector<std::string> filtered;
	filtered.reserve(args.size());
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			porcelain = true;
		else
			filtered.push_back(arg);
	}
	args = filtered;

	if (args.empty())
		return fail_usage("no command given");

	// copy, not a reference: args.erase below would invalidate it
	const std::string command = args.front();
	args.erase(args.begin());

	if (command == "--help" || command == "-h")
	{
		usage();
		return 0;
	}
	if (command == "--version" || command == "-v" || command == "version")
	{
		std::cout << "tgit (libtgitcore) " << TGITCORE_VERSION << "\n";
		return 0;
	}
	if (command == "status")
		return cmd_status(args, porcelain);
	if (command == "log")
		return cmd_log(args, porcelain);
	if (command == "branch")
		return cmd_branch(args, porcelain);
	if (command == "switch")
	{
		if (args.empty())
			return fail_usage("switch: branch name required");
		return cmd_branch({"--switch", args.front()}, porcelain);
	}
	if (command == "commit")
		return cmd_commit(args, porcelain);
	if (command == "config")
		return cmd_config(args, porcelain);
	if (command == "diff")
		return cmd_diff(args, porcelain);
	if (command == "stash")
		return cmd_stash(args, porcelain);
	if (command == "remote")
		return cmd_remote(args, porcelain);
	if (command == "fetch" || command == "pull" || command == "push")
		return cmd_sync(command, args, porcelain);

	return fail_usage("unknown command '" + command + "'");
}
