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
#include "tgitcore/cleanup.hpp"
#include "tgitcore/clone.hpp"
#include "tgitcore/commit.hpp"
#include "tgitcore/config.hpp"
#include "tgitcore/diff.hpp"
#include "tgitcore/error.hpp"
#include "tgitcore/export.hpp"
#include "tgitcore/ignore.hpp"
#include "tgitcore/index.hpp"
#include "tgitcore/log.hpp"
#include "tgitcore/mergestate.hpp"
#include "tgitcore/mv.hpp"
#include "tgitcore/process.hpp"
#include "tgitcore/reflog.hpp"
#include "tgitcore/refs.hpp"
#include "tgitcore/repo.hpp"
#include "tgitcore/status.hpp"
#include "tgitcore/stash.hpp"
#include "tgitcore/submodule.hpp"
#include "tgitcore/sync.hpp"
#include "tgitcore/tag.hpp"
#include "tgitcore/worktree.hpp"

#include "json.hpp"

#include <charconv>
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
	    << "  init [path] [--bare] [--initial-branch <name>]\n"
	    << "                           create a repository\n"
	    << "  add --all | add [--] <path>...\n"
	    << "                           stage new, modified and deleted paths\n"
	    << "  remove [--cached] [--force] [--recursive] [--] <path>...\n"
	    << "                           remove paths from the index and worktree\n"
	    << "  reset [--soft|--mixed|--hard] [target] [-- <path>...]\n"
	    << "                           reset HEAD/index/worktree (default: mixed HEAD)\n"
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
	    << "  tag [list] | tag create <name> [-m <message>] [target] | tag delete <name>... | tag verify <name>\n"
	    << "                           tag management (annotated with -m, else lightweight)\n"
	    << "  reflog [ref] [-n N]     reflog of HEAD or a ref, newest first\n"
	    << "  ref list                list all refs with kind and peeled targets\n"
	    << "  mv <from> <to> [--force] move/rename (git mv; untracked paths move on the filesystem)\n"
	    << "  ignore add <pattern> [--exclude] | ignore list [--exclude] | ignore remove <pattern> [--exclude] | ignore check <path>...\n"
	    << "                           ignore patterns (.gitignore, or .git/info/exclude with --exclude)\n"
	    << "  export [--format dir|tar|zip] --output <path> [rev]\n"
	    << "                           export a revision (git archive)\n"
	    << "  clone <url> <path> [--recursive] [--branch b] [--depth n]\n"
	    << "                           clone a repository\n"
	    << "  conflicts                in-progress operation state and conflict list\n"
	    << "  cleanup [-n|-f] [-d] [-x]  remove untracked files (dry-run by default)\n"
	    << "  submodule list|status [--recursive] | summary | update [--init] [--recursive] | init [path]\n"
	    << "                           submodule basics\n"
	    << "  worktree list            list the main and linked worktrees\n"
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
// init

int cmd_init(const std::vector<std::string>& args, bool porcelain)
{
	repo::InitOptions options;
	std::string path = ".";
	bool have_path = false;
	bool dashdash = false;

	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (!dashdash && arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (!dashdash && arg == "--bare")
		{
			options.bare = true;
			continue;
		}
		if (!dashdash && arg == "--initial-branch")
		{
			if (i + 1 >= args.size())
				return fail_usage("init: --initial-branch requires a name");
			options.initial_branch = args[++i];
			if (options.initial_branch.empty())
				return fail_usage("init: --initial-branch requires a non-empty name");
			continue;
		}
		if (!dashdash && arg.rfind("--initial-branch=", 0) == 0)
		{
			options.initial_branch = arg.substr(17);
			if (options.initial_branch.empty())
				return fail_usage("init: --initial-branch requires a non-empty name");
			continue;
		}
		if (!dashdash && !arg.empty() && arg[0] == '-')
			return fail_usage("init: unknown option '" + arg + "'");
		if (have_path)
			return fail_usage("init: too many arguments");
		path = arg;
		have_path = true;
	}

	Result<Repository> initialized = repo::init(path, options);
	if (!initialized)
	{
		if (initialized.error().kind == ErrorKind::InvalidArgument)
			return fail_usage(initialized.error().message);
		return fail(initialized.error());
	}

	Result<std::string> branch = current_branch(initialized.value());
	const std::string branch_name = branch ? branch.value() : "";
	if (porcelain)
	{
		cli::JsonObject object;
		object.add("path", initialized.value().is_bare() ? initialized.value().gitdir() : initialized.value().workdir());
		object.add("gitDir", initialized.value().gitdir());
		object.add("workdir", initialized.value().workdir());
		object.add_bool("bare", initialized.value().is_bare());
		object.add("branch", branch_name);
		std::cout << object.str() << "\n";
	}
	else
	{
		std::cout << "Initialized Git repository in " << initialized.value().gitdir() << "\n";
	}
	return 0;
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
// add / remove / reset

int cmd_add(const std::vector<std::string>& args, bool porcelain)
{
	std::vector<std::string> paths;
	bool all = false;
	bool dashdash = false;
	for (const std::string& arg : args)
	{
		if (!dashdash && arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (!dashdash && (arg == "--all" || arg == "-A"))
		{
			all = true;
			continue;
		}
		if (!dashdash && !arg.empty() && arg[0] == '-')
			return fail_usage("add: unknown option '" + arg + "'");
		paths.push_back(arg);
	}
	if (paths.empty() && !all)
		return fail_usage("add: provide at least one path or --all");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());
	Result<ProcessResult> added = add_paths(repository.value(), paths);
	if (!added)
	{
		if (added.error().kind == ErrorKind::InvalidArgument)
			return fail_usage(added.error().message);
		return fail(added.error());
	}

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("command", "add");
		object.add_bool("all", all);
		object.add_string_array("paths", paths);
		std::cout << object.str() << "\n";
	}
	else if (paths.empty())
	{
		std::cout << "Staged all changes\n";
	}
	else
	{
		for (const std::string& path : paths)
			std::cout << "Staged " << path << "\n";
	}
	return 0;
}

int cmd_remove(const std::vector<std::string>& args, bool porcelain)
{
	RemoveOptions options;
	std::vector<std::string> paths;
	bool dashdash = false;
	for (const std::string& arg : args)
	{
		if (!dashdash && arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (!dashdash && arg == "--cached")
		{
			options.index_only = true;
			continue;
		}
		if (!dashdash && (arg == "--force" || arg == "-f"))
		{
			options.force = true;
			continue;
		}
		if (!dashdash && (arg == "--recursive" || arg == "-r"))
		{
			options.recursive = true;
			continue;
		}
		if (!dashdash && !arg.empty() && arg[0] == '-')
			return fail_usage("remove: unknown option '" + arg + "'");
		paths.push_back(arg);
	}
	if (paths.empty())
		return fail_usage("remove: at least one path is required");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());
	Result<ProcessResult> removed = remove_paths(repository.value(), paths, options);
	if (!removed)
	{
		if (removed.error().kind == ErrorKind::InvalidArgument)
			return fail_usage(removed.error().message);
		return fail(removed.error());
	}

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("command", "remove");
		object.add_string_array("paths", paths);
		object.add_bool("cached", options.index_only);
		object.add_bool("force", options.force);
		object.add_bool("recursive", options.recursive);
		std::cout << object.str() << "\n";
	}
	else
	{
		std::cout << removed.value().out;
		if (removed.value().out.empty())
			std::cout << "Removed " << paths.size() << " path(s)\n";
	}
	return 0;
}

int cmd_reset(const std::vector<std::string>& args, bool porcelain)
{
	ResetMode mode = ResetMode::Mixed;
	bool mode_selected = false;
	bool dashdash = false;
	bool have_target = false;
	std::string target = "HEAD";
	std::vector<std::string> paths;

	for (const std::string& arg : args)
	{
		if (!dashdash && arg == "--")
		{
			dashdash = true;
			continue;
		}
		if (dashdash)
		{
			paths.push_back(arg);
			continue;
		}
		ResetMode selected = mode;
		bool is_mode = true;
		if (arg == "--soft")
			selected = ResetMode::Soft;
		else if (arg == "--mixed")
			selected = ResetMode::Mixed;
		else if (arg == "--hard")
			selected = ResetMode::Hard;
		else
			is_mode = false;
		if (is_mode)
		{
			if (mode_selected && mode != selected)
				return fail_usage("reset: choose only one of --soft, --mixed or --hard");
			mode = selected;
			mode_selected = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("reset: unknown option '" + arg + "'");
		if (have_target)
			return fail_usage("reset: path filters must follow '--'");
		target = arg;
		have_target = true;
	}
	if (have_target && target.empty())
		return fail_usage("reset: target must not be empty");
	if (dashdash && paths.empty())
		return fail_usage("reset: expected at least one path after '--'");
	if (mode != ResetMode::Mixed && !paths.empty())
		return fail_usage("reset: only --mixed accepts path filters");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());
	Result<ProcessResult> reset = reset_repository(repository.value(), mode, target, paths);
	if (!reset)
	{
		if (reset.error().kind == ErrorKind::InvalidArgument)
			return fail_usage(reset.error().message);
		return fail(reset.error());
	}

	const char* mode_name = mode == ResetMode::Soft ? "soft" : (mode == ResetMode::Hard ? "hard" : "mixed");
	if (porcelain)
	{
		cli::JsonObject object;
		object.add("command", "reset");
		object.add("mode", mode_name);
		object.add("target", target);
		object.add_string_array("paths", paths);
		std::cout << object.str() << "\n";
	}
	else
	{
		std::cout << reset.value().out;
		if (reset.value().out.empty())
			std::cout << "Reset " << mode_name << " to " << target << "\n";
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

// ---------------------------------------------------------------------------
// tag / reflog / ref / mv / ignore / export / clone / conflicts / cleanup /
// submodule / worktree  (phase 2 additions)

const char* ref_kind_name(RefKind kind)
{
	switch (kind)
	{
		case RefKind::Branch:
			return "branch";
		case RefKind::Remote:
			return "remote";
		case RefKind::Tag:
			return "tag";
		case RefKind::Other:
			break;
	}
	return "other";
}

const char* operation_name(RepoOperation operation)
{
	switch (operation)
	{
		case RepoOperation::None:
			return "none";
		case RepoOperation::Merge:
			return "merge";
		case RepoOperation::Rebase:
			return "rebase";
		case RepoOperation::RebaseApply:
			return "rebase-apply";
		case RepoOperation::CherryPick:
			return "cherry-pick";
		case RepoOperation::Revert:
			return "revert";
		case RepoOperation::Bisect:
			return "bisect";
	}
	return "none";
}

const char* export_format_name(ExportFormat format)
{
	switch (format)
	{
		case ExportFormat::Tar:
			return "tar";
		case ExportFormat::Zip:
			return "zip";
		case ExportFormat::Directory:
			break;
	}
	return "dir";
}

int cmd_tag(const std::vector<std::string>& args, bool porcelain)
{
	std::vector<std::string> positional;
	std::string message;
	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (arg == "--porcelain" || arg == "-h" || arg == "--help")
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
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("tag: unknown option '" + arg + "'");
		positional.push_back(arg);
	}

	std::string action = "list";
	if (!positional.empty() && (positional[0] == "list" || positional[0] == "create" || positional[0] == "delete" || positional[0] == "verify"))
	{
		action = positional[0];
		positional.erase(positional.begin());
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	if (action == "list")
	{
		if (!positional.empty())
			return fail_usage("tag list: unexpected argument '" + positional[0] + "'");
		Result<std::vector<TagEntry>> tags = list_tags(repository.value());
		if (!tags)
			return fail(tags.error());
		if (porcelain)
		{
			cli::JsonArray array{std::cout};
			for (const TagEntry& tag : tags.value())
			{
				cli::JsonObject object;
				object.add("name", tag.name);
				object.add("target", tag.target);
				object.add("peeled", tag.peeled);
				object.add_bool("annotated", tag.annotated);
				if (!tag.message.empty())
					object.add("message", tag.message);
				if (!tag.tagger.empty())
				{
					object.add("tagger", tag.tagger);
					object.add("taggerEmail", tag.tagger_email);
				}
				object.add_int("date", tag.date);
				array.add(object);
			}
			return 0;
		}
		for (const TagEntry& tag : tags.value())
		{
			std::cout << tag.name << "\t" << tag.target;
			if (tag.annotated)
				std::cout << "\tannotated" << (tag.message.empty() ? "" : " (" + tag.message + ")");
			if (!tag.peeled.empty() && tag.peeled != tag.target)
				std::cout << "\t-> " << tag.peeled;
			std::cout << "\n";
		}
		return 0;
	}

	if (action == "create")
	{
		if (positional.empty())
			return fail_usage("tag create: tag name required");
		if (positional.size() > 2)
			return fail_usage("tag create: expected <name> [target]");
		const std::string target = positional.size() == 2 ? positional[1] : "";
		Result<std::string> created = create_tag(repository.value(), positional[0], message, target);
		if (!created)
			return fail(created.error());
		if (porcelain)
		{
			cli::JsonObject object;
			object.add("name", created.value());
			object.add_bool("annotated", !message.empty());
			std::cout << object.str() << "\n";
			return 0;
		}
		std::cout << (message.empty() ? "Created lightweight tag " : "Created annotated tag ") << created.value() << "\n";
		return 0;
	}

	if (action == "delete")
	{
		if (positional.empty())
			return fail_usage("tag delete: tag name required");
		for (const std::string& tag_name : positional)
		{
			Result<void> removed = delete_tag(repository.value(), tag_name);
			if (!removed)
				return fail(removed.error());
			if (porcelain)
			{
				cli::JsonObject object;
				object.add("deleted", tag_name);
				std::cout << object.str() << "\n";
			}
			else
			{
				std::cout << "Deleted tag " << tag_name << "\n";
			}
		}
		return 0;
	}

	// verify
	if (positional.empty())
		return fail_usage("tag verify: tag name required");
	if (positional.size() > 1)
		return fail_usage("tag verify: expected one tag");
	Result<ProcessResult> verified = verify_tag(repository.value(), positional[0]);
	if (!verified)
		return fail(verified.error());
	if (porcelain)
	{
		cli::JsonObject object;
		object.add("tag", positional[0]);
		object.add_bool("verified", verified.value().exit_code == 0);
		object.add("output", verified.value().out + verified.value().err);
		std::cout << object.str() << "\n";
	}
	else
	{
		std::cout << verified.value().out;
		std::cerr << verified.value().err;
		if (verified.value().exit_code == 0)
			std::cout << "Tag " << positional[0] << " verified\n";
	}
	return verified.value().exit_code == 0 ? 0 : 1;
}

// Strict parse for reflog's -n/--max-count value: the whole argument must
// be a non-negative decimal number — atoi() silently treated garbage as 0.
bool parse_reflog_max(const std::string& text, int& value)
{
	int parsed = 0;
	const char* begin = text.data();
	const char* end = begin + text.size();
	const std::from_chars_result result = std::from_chars(begin, end, parsed);
	if (result.ec != std::errc{} || result.ptr != end || parsed < 0)
		return false;
	value = parsed;
	return true;
}

int cmd_reflog(const std::vector<std::string>& args, bool porcelain)
{
	std::string ref = "HEAD";
	bool have_ref = false;
	int max_entries = -1;
	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (arg == "--porcelain")
			continue;
		if ((arg == "-n" || arg == "--max-count") && i + 1 < args.size())
		{
			const std::string& value_text = args[++i];
			if (!parse_reflog_max(value_text, max_entries))
				return fail_usage("reflog: -n/--max-count expects a non-negative number, got '" + value_text + "'");
			continue;
		}
		if (arg.rfind("--max-count=", 0) == 0)
		{
			const std::string value_text = arg.substr(12);
			if (!parse_reflog_max(value_text, max_entries))
				return fail_usage("reflog: --max-count expects a non-negative number, got '" + value_text + "'");
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("reflog: unknown option '" + arg + "'");
		if (!have_ref)
		{
			ref = arg;
			have_ref = true;
		}
		else
		{
			return fail_usage("reflog: too many arguments");
		}
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<std::vector<ReflogEntry>> entries = reflog(repository.value(), ref, max_entries);
	if (!entries)
		return fail(entries.error());

	if (porcelain)
	{
		cli::JsonArray array{std::cout};
		int index = 0;
		for (const ReflogEntry& entry : entries.value())
		{
			cli::JsonObject object;
			object.add("ref", entry.ref);
			object.add_int("index", index++);
			object.add("hash", entry.new_hash);
			if (!entry.old_hash.empty())
				object.add("oldHash", entry.old_hash);
			object.add("action", entry.action);
			object.add("summary", entry.summary);
			object.add("committer", entry.committer);
			object.add("committerEmail", entry.committer_email);
			object.add_int("date", entry.date);
			array.add(object);
		}
		return 0;
	}

	int index = 0;
	for (const ReflogEntry& entry : entries.value())
	{
		std::cout << entry.new_hash << " " << entry.ref << "@{" << index++ << "}: ";
		if (!entry.action.empty())
			std::cout << entry.action << ": ";
		std::cout << entry.summary << "\n";
	}
	return 0;
}

int cmd_ref(const std::vector<std::string>& args, bool porcelain)
{
	std::vector<std::string> positional;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain" || arg == "-h" || arg == "--help")
			continue;
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("ref: unknown option '" + arg + "'");
		positional.push_back(arg);
	}
	if (!positional.empty())
	{
		if (positional[0] != "list")
			return fail_usage("ref: unknown action '" + positional[0] + "' (expected list)");
		positional.erase(positional.begin());
	}
	if (!positional.empty())
		return fail_usage("ref list: unexpected argument '" + positional[0] + "'");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<std::vector<RefEntry>> refs = list_refs(repository.value(), true);
	if (!refs)
		return fail(refs.error());

	if (porcelain)
	{
		cli::JsonArray array{std::cout};
		for (const RefEntry& entry : refs.value())
		{
			cli::JsonObject object;
			object.add("name", entry.name);
			object.add("shorthand", entry.shorthand);
			object.add("kind", ref_kind_name(entry.kind));
			object.add("target", entry.target);
			if (!entry.symbolic_target.empty())
				object.add("symbolicTarget", entry.symbolic_target);
			if (!entry.peeled.empty())
				object.add("peeled", entry.peeled);
			object.add_bool("isHead", entry.is_head);
			array.add(object);
		}
		return 0;
	}
	for (const RefEntry& entry : refs.value())
	{
		std::cout << ref_kind_name(entry.kind) << "\t" << entry.name;
		if (!entry.target.empty())
			std::cout << "\t" << entry.target;
		if (!entry.symbolic_target.empty())
			std::cout << "\t-> " << entry.symbolic_target;
		if (!entry.peeled.empty())
			std::cout << "\t(peeled: " << entry.peeled << ")";
		std::cout << "\n";
	}
	return 0;
}

int cmd_mv(const std::vector<std::string>& args, bool porcelain)
{
	std::vector<std::string> positional;
	bool force = false;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (arg == "--force" || arg == "-f")
		{
			force = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("mv: unknown option '" + arg + "'");
		positional.push_back(arg);
	}
	if (positional.size() != 2)
		return fail_usage("mv: expected <from> <to>");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	const std::string& from = positional[0];
	const std::string& to = positional[1];
	const bool tracked = path_is_tracked(repository.value(), from);

	Result<ProcessResult> moved = move_path(repository.value(), from, to, force);
	if (!moved)
		return fail(moved.error());

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("from", from);
		object.add("to", to);
		object.add_bool("tracked", tracked);
		std::cout << object.str() << "\n";
		return 0;
	}
	std::cout << (tracked ? "Moved (git mv) " : "Moved ") << from << " -> " << to << "\n";
	return 0;
}

int cmd_ignore(const std::vector<std::string>& args, bool porcelain)
{
	std::string action;
	bool exclude = false;
	std::vector<std::string> positional;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (arg == "--exclude" || arg == "-e")
		{
			exclude = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("ignore: unknown option '" + arg + "'");
		if (action.empty() && (arg == "add" || arg == "list" || arg == "remove" || arg == "check"))
		{
			action = arg;
			continue;
		}
		positional.push_back(arg);
	}
	if (action.empty())
		action = "list";
	const IgnoreLocation location = exclude ? IgnoreLocation::RepoExclude : IgnoreLocation::WorktreeGitignore;
	const char* location_name = exclude ? ".git/info/exclude" : ".gitignore";

	if (action == "check")
	{
		if (positional.empty())
			return fail_usage("ignore check: at least one path required");
		Result<Repository> repository = open_repo("");
		if (!repository)
			return fail(repository.error());
		Result<std::vector<IgnoredPath>> ignored = check_ignore(repository.value(), positional);
		if (!ignored)
			return fail(ignored.error());
		if (porcelain)
		{
			cli::JsonArray array{std::cout};
			for (const IgnoredPath& entry : ignored.value())
			{
				cli::JsonObject object;
				object.add("path", entry.path);
				object.add("source", entry.source);
				object.add_int("line", entry.line);
				object.add("pattern", entry.pattern);
				array.add(object);
			}
			return 0;
		}
		for (const IgnoredPath& entry : ignored.value())
			std::cout << entry.path << "\t" << entry.source << ":" << entry.line << ": " << entry.pattern << "\n";
		return 0;
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	if (action == "add")
	{
		if (positional.size() != 1)
			return fail_usage("ignore add: expected one pattern");
		Result<void> added = add_ignore_pattern(repository.value(), positional[0], location);
		if (!added)
			return fail(added.error());
		if (porcelain)
		{
			cli::JsonObject object;
			object.add("pattern", positional[0]);
			object.add("location", location_name);
			std::cout << object.str() << "\n";
		}
		else
		{
			std::cout << "Added pattern '" << positional[0] << "' to " << location_name << "\n";
		}
		return 0;
	}

	if (action == "remove")
	{
		if (positional.size() != 1)
			return fail_usage("ignore remove: expected one pattern");
		Result<bool> removed = remove_ignore_pattern(repository.value(), positional[0], location);
		if (!removed)
			return fail(removed.error());
		if (porcelain)
		{
			cli::JsonObject object;
			object.add("pattern", positional[0]);
			object.add_bool("removed", removed.value());
			std::cout << object.str() << "\n";
			return 0;
		}
		std::cout << (removed.value() ? "Removed pattern '" : "Pattern not found: '") << positional[0] << "'\n";
		return removed.value() ? 0 : 1;
	}

	// list
	if (!positional.empty())
		return fail_usage("ignore list: unexpected argument '" + positional[0] + "'");
	Result<std::vector<std::string>> patterns = list_ignore_patterns(repository.value(), location);
	if (!patterns)
		return fail(patterns.error());
	if (porcelain)
	{
		cli::JsonArray array{std::cout};
		for (const std::string& pattern : patterns.value())
		{
			cli::JsonObject object;
			object.add("pattern", pattern);
			object.add("location", location_name);
			array.add(object);
		}
		return 0;
	}
	for (const std::string& pattern : patterns.value())
		std::cout << pattern << "\n";
	return 0;
}

int cmd_export(const std::vector<std::string>& args, bool porcelain)
{
	std::string rev = "HEAD";
	std::string output;
	std::string format_arg;
	bool have_rev = false;
	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (arg == "--porcelain")
			continue;
		if ((arg == "-o" || arg == "--output") && i + 1 < args.size())
		{
			output = args[++i];
			continue;
		}
		if (arg.rfind("--output=", 0) == 0)
		{
			output = arg.substr(9);
			continue;
		}
		if (arg == "--format" && i + 1 < args.size())
		{
			format_arg = args[++i];
			continue;
		}
		if (arg.rfind("--format=", 0) == 0)
		{
			format_arg = arg.substr(9);
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("export: unknown option '" + arg + "'");
		if (have_rev)
			return fail_usage("export: too many arguments");
		rev = arg;
		have_rev = true;
	}
	if (output.empty())
		return fail_usage("export: --output <path> is required");

	ExportOptions options;
	if (!format_arg.empty())
	{
		if (format_arg == "dir" || format_arg == "directory")
			options.format = ExportFormat::Directory;
		else if (format_arg == "tar")
			options.format = ExportFormat::Tar;
		else if (format_arg == "zip")
			options.format = ExportFormat::Zip;
		else
			return fail_usage("export: unknown format '" + format_arg + "' (expected dir|tar|zip)");
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<void> exported = export_archive(repository.value(), rev, output, options);
	if (!exported)
		return fail(exported.error());

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("rev", rev);
		object.add("output", output);
		object.add("format", export_format_name(options.format));
		std::cout << object.str() << "\n";
		return 0;
	}
	std::cout << "Exported " << rev << " to " << output << "\n";
	return 0;
}

int cmd_clone(const std::vector<std::string>& args, bool porcelain)
{
	CloneOptions options;
	std::vector<std::string> positional;
	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		if (arg == "--porcelain")
			continue;
		if (arg == "--recursive" || arg == "--recurse-submodules")
		{
			options.recursive = true;
			continue;
		}
		if ((arg == "--branch" || arg == "-b") && i + 1 < args.size())
		{
			options.branch = args[++i];
			continue;
		}
		if (arg.rfind("--branch=", 0) == 0)
		{
			options.branch = arg.substr(9);
			continue;
		}
		if (arg == "--depth" && i + 1 < args.size())
		{
			options.depth = std::atoi(args[++i].c_str());
			continue;
		}
		if (arg.rfind("--depth=", 0) == 0)
		{
			options.depth = std::atoi(arg.substr(8).c_str());
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("clone: unknown option '" + arg + "'");
		positional.push_back(arg);
	}
	if (positional.size() != 2)
		return fail_usage("clone: expected <url> <path>");

	Result<std::string> cloned = clone(positional[0], positional[1], options);
	if (!cloned)
		return fail(cloned.error());

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("url", positional[0]);
		object.add("path", cloned.value());
		object.add_bool("recursive", options.recursive);
		std::cout << object.str() << "\n";
		return 0;
	}
	std::cout << "Cloned " << positional[0] << " into " << cloned.value() << "\n";
	return 0;
}

int cmd_conflicts(const std::vector<std::string>& args, bool porcelain)
{
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		return fail_usage("conflicts: unexpected argument '" + arg + "'");
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<RepoState> state = repo_state(repository.value());
	if (!state)
		return fail(state.error());
	Result<std::vector<ConflictEntry>> list = conflicts(repository.value());
	if (!list)
		return fail(list.error());

	if (porcelain)
	{
		std::vector<std::string> conflict_objects;
		for (const ConflictEntry& entry : list.value())
		{
			cli::JsonObject object;
			object.add("path", entry.path);
			object.add("base", entry.base_hash);
			object.add("ours", entry.ours_hash);
			object.add("theirs", entry.theirs_hash);
			conflict_objects.push_back(object.str());
		}
		cli::JsonObject object;
		object.add("operation", operation_name(state.value().operation));
		object.add_bool("inMerge", state.value().in_merge);
		object.add_bool("inRebase", state.value().in_rebase);
		object.add_bool("rebaseInteractive", state.value().rebase_interactive);
		object.add_bool("inCherryPick", state.value().in_cherry_pick);
		object.add_bool("inRevert", state.value().in_revert);
		object.add_bool("inBisect", state.value().in_bisect);
		if (!state.value().head_name.empty())
			object.add("headName", state.value().head_name);
		if (!state.value().orig_head.empty())
			object.add("origHead", state.value().orig_head);
		object.add_raw("conflicts", "[" + detail::join(conflict_objects, ",") + "]");
		std::cout << object.str() << "\n";
		return 0;
	}

	if (list.value().empty())
	{
		if (state.value().in_progress())
			std::cout << "No conflicts; operation in progress: " << operation_name(state.value().operation) << "\n";
		else
			std::cout << "No operation in progress\n";
		return 0;
	}

	std::cout << "Operation in progress: " << operation_name(state.value().operation) << "\n";
	std::cout << "Conflicted files:\n";
	for (const ConflictEntry& entry : list.value())
		std::cout << "  " << entry.path << " (base " << (entry.base_hash.empty() ? "-" : entry.base_hash.substr(0, 7))
		          << ", ours " << (entry.ours_hash.empty() ? "-" : entry.ours_hash.substr(0, 7))
		          << ", theirs " << (entry.theirs_hash.empty() ? "-" : entry.theirs_hash.substr(0, 7)) << ")\n";
	return 0;
}

int cmd_cleanup(const std::vector<std::string>& args, bool porcelain)
{
	CleanOptions options;
	std::vector<std::string> positional;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (arg == "-n" || arg == "--dry-run")
		{
			options.dry_run = true;
			continue;
		}
		if (arg == "-f" || arg == "--force")
		{
			options.dry_run = false;
			continue;
		}
		if (arg == "-d" || arg == "--dirs")
		{
			options.remove_untracked_dirs = true;
			continue;
		}
		if (arg == "-x" || arg == "--ignored")
		{
			options.include_ignored = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("cleanup: unknown option '" + arg + "'");
		positional.push_back(arg);
	}
	if (!positional.empty())
		return fail_usage("cleanup: path filters are not supported; the whole worktree is cleaned");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<CleanResult> cleaned = cleanup(repository.value(), options);
	if (!cleaned)
		return fail(cleaned.error());

	if (porcelain)
	{
		cli::JsonObject object;
		object.add_bool("dryRun", options.dry_run);
		object.add_string_array("files", cleaned.value().files);
		object.add_string_array("dirs", cleaned.value().dirs);
		object.add_string_array("ignoredFiles", cleaned.value().ignored_files);
		object.add_string_array("ignoredDirs", cleaned.value().ignored_dirs);
		std::cout << object.str() << "\n";
		return 0;
	}

	const char* verb = options.dry_run ? "Would remove" : "Removed";
	for (const std::string& file : cleaned.value().files)
		std::cout << verb << " " << file << "\n";
	for (const std::string& dir : cleaned.value().dirs)
		std::cout << verb << " " << dir << "/\n";
	for (const std::string& file : cleaned.value().ignored_files)
		std::cout << verb << " " << file << " (ignored)\n";
	for (const std::string& dir : cleaned.value().ignored_dirs)
		std::cout << verb << " " << dir << "/ (ignored)\n";
	if (cleaned.value().empty())
		std::cout << "Nothing to clean\n";
	return 0;
}

int cmd_submodule(const std::vector<std::string>& args, bool porcelain)
{
	std::string action = "list";
	bool recursive = false;
	bool init = false;
	std::vector<std::string> positional;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (arg == "--recursive")
		{
			recursive = true;
			continue;
		}
		if (arg == "--init")
		{
			init = true;
			continue;
		}
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("submodule: unknown option '" + arg + "'");
		if (action == "list" && (arg == "list" || arg == "status" || arg == "summary" || arg == "update" || arg == "init"))
		{
			action = arg;
			continue;
		}
		positional.push_back(arg);
	}

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	if (action == "list" || action == "status")
	{
		if (!positional.empty())
			return fail_usage("submodule " + action + ": unexpected argument '" + positional[0] + "'");
		Result<std::vector<SubmoduleEntry>> entries = submodule_list(repository.value(), recursive);
		if (!entries)
			return fail(entries.error());
		if (porcelain)
		{
			cli::JsonArray array{std::cout};
			for (const SubmoduleEntry& entry : entries.value())
			{
				cli::JsonObject object;
				object.add("hash", entry.hash);
				object.add("path", entry.path);
				object.add("status", std::string{entry.status});
				object.add("describe", entry.describe);
				array.add(object);
			}
			return 0;
		}
		for (const SubmoduleEntry& entry : entries.value())
			std::cout << entry.status << " " << entry.hash << " " << entry.path
			          << (entry.describe.empty() ? "" : " (" + entry.describe + ")") << "\n";
		return 0;
	}

	Result<ProcessResult> proc = [&]() -> Result<ProcessResult> {
		if (action == "summary")
		{
			if (!positional.empty())
				return Error::usage("submodule summary: unexpected argument '" + positional[0] + "'");
			return submodule_summary(repository.value());
		}
		if (action == "update")
		{
			if (positional.size() > 1)
				return Error::usage("submodule update: at most one path");
			return submodule_update(repository.value(), init, recursive, positional.empty() ? "" : positional[0]);
		}
		// init
		if (positional.size() > 1)
			return Error::usage("submodule init: at most one path");
		return submodule_init(repository.value(), positional.empty() ? "" : positional[0]);
	}();
	if (!proc)
		return fail(proc.error());

	if (porcelain)
	{
		cli::JsonObject object;
		object.add("command", action);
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

int cmd_worktree(const std::vector<std::string>& args, bool porcelain)
{
	std::vector<std::string> positional;
	for (const std::string& arg : args)
	{
		if (arg == "--porcelain")
			continue;
		if (!arg.empty() && arg[0] == '-')
			return fail_usage("worktree: unknown option '" + arg + "'");
		if (arg == "add" || arg == "remove" || arg == "prune")
			return fail_usage("worktree: action '" + arg + "' is not supported yet (list only)");
		positional.push_back(arg);
	}
	if (!positional.empty() && positional[0] != "list")
		return fail_usage("worktree: unknown action '" + positional[0] + "' (expected list)");
	if (positional.size() > 1)
		return fail_usage("worktree list: unexpected argument '" + positional[1] + "'");

	Result<Repository> repository = open_repo("");
	if (!repository)
		return fail(repository.error());

	Result<std::vector<WorktreeEntry>> worktrees = list_worktrees(repository.value());
	if (!worktrees)
		return fail(worktrees.error());

	if (porcelain)
	{
		cli::JsonArray array{std::cout};
		for (const WorktreeEntry& entry : worktrees.value())
		{
			cli::JsonObject object;
			object.add("path", entry.path);
			object.add("head", entry.head);
			if (!entry.branch.empty())
				object.add("branch", entry.branch);
			object.add_bool("detached", entry.detached);
			object.add_bool("bare", entry.bare);
			object.add_bool("locked", entry.locked);
			object.add_bool("prunable", entry.prunable);
			array.add(object);
		}
		return 0;
	}
	for (const WorktreeEntry& entry : worktrees.value())
	{
		std::cout << entry.path << "\t" << entry.head;
		if (!entry.branch.empty())
			std::cout << "\t[" << entry.branch << "]";
		else if (entry.bare)
			std::cout << "\t(bare)";
		else if (entry.detached)
			std::cout << "\t(detached)";
		std::cout << "\n";
	}
	return 0;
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
	if (command == "init")
		return cmd_init(args, porcelain);
	if (command == "add")
		return cmd_add(args, porcelain);
	if (command == "remove" || command == "rm")
		return cmd_remove(args, porcelain);
	if (command == "reset")
		return cmd_reset(args, porcelain);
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
	if (command == "tag")
		return cmd_tag(args, porcelain);
	if (command == "reflog")
		return cmd_reflog(args, porcelain);
	if (command == "ref" || command == "refs")
		return cmd_ref(args, porcelain);
	if (command == "mv" || command == "rename")
		return cmd_mv(args, porcelain);
	if (command == "ignore")
		return cmd_ignore(args, porcelain);
	if (command == "export")
		return cmd_export(args, porcelain);
	if (command == "clone")
		return cmd_clone(args, porcelain);
	if (command == "conflicts")
		return cmd_conflicts(args, porcelain);
	if (command == "cleanup")
		return cmd_cleanup(args, porcelain);
	if (command == "submodule")
		return cmd_submodule(args, porcelain);
	if (command == "worktree")
		return cmd_worktree(args, porcelain);

	return fail_usage("unknown command '" + command + "'");
}
