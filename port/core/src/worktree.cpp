// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Linked worktree listing via `git worktree list --porcelain`.

#include "tgitcore/worktree.hpp"

#include "tgitcore/process.hpp"
#include "utils.hpp"

namespace tgitcore
{

Result<std::vector<WorktreeEntry>> list_worktrees(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	ProcessResult proc = run_git(repository.cli_dir(), {"worktree", "list", "--porcelain"});
	if (proc.exit_code != 0)
		return Error::process("git worktree list failed: " + proc.err, proc.exit_code);

	// porcelain blocks: "worktree <path>" then attributes, blank line
	// separated (a final block without a blank line is also valid)
	std::vector<WorktreeEntry> worktrees;
	bool in_block = false;
	WorktreeEntry current;
	auto finish_block = [&]() {
		if (in_block)
			worktrees.push_back(std::move(current));
		current = WorktreeEntry{};
		in_block = false;
	};

	for (const std::string& raw_line : detail::split(proc.out, '\n'))
	{
		const std::string line = detail::trim_right(raw_line);
		if (line.empty())
		{
			finish_block();
			continue;
		}
		if (detail::starts_with(line, "worktree "))
		{
			finish_block();
			current.path = line.substr(9);
			in_block = true;
			continue;
		}
		if (!in_block)
			continue; // attribute before any "worktree" line: ignore
		if (detail::starts_with(line, "HEAD "))
			current.head = line.substr(5);
		else if (detail::starts_with(line, "branch "))
			current.branch = line.substr(7);
		else if (line == "detached")
			current.detached = true;
		else if (line == "bare")
			current.bare = true;
		else if (line == "locked" || detail::starts_with(line, "locked "))
			current.locked = true;
		else if (line == "prunable" || detail::starts_with(line, "prunable "))
			current.prunable = true;
	}
	finish_block();
	return worktrees;
}

} // namespace tgitcore
