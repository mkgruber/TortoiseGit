// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Rename/move: git mv for tracked paths, filesystem rename otherwise
// (see header comment).

#include "tgitcore/mv.hpp"

#include <filesystem>

#include "libgit2.hpp"
#include "tgitcore/process.hpp"
#include "utils.hpp"

namespace tgitcore
{

bool path_is_tracked(const Repository& repository, const std::string& path)
{
	if (!repository.valid() || path.empty())
		return false;
	detail::ensure_libgit2();

	git_index* index_raw = nullptr;
	if (git_repository_index(&index_raw, repository.raw()) != 0)
		return false;
	detail::IndexPtr index{index_raw};

	std::size_t position = 0;
	if (git_index_find(&position, index.get(), path.c_str()) == 0)
		return true;

	// directory move: tracked when anything below it is in the index
	const std::string prefix = path + "/";
	const std::size_t entry_count = git_index_entrycount(index.get());
	for (std::size_t i = 0; i < entry_count; ++i)
	{
		const git_index_entry* entry = git_index_get_byindex(index.get(), i);
		if (entry && entry->path && detail::starts_with(entry->path, prefix))
			return true;
	}
	return false;
}

Result<void> move_untracked(const Repository& repository, const std::string& from, const std::string& to)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (from.empty() || to.empty())
		return Error::invalidArgument("empty path");
	if (repository.is_bare())
		return Error::usage("repository has no worktree");

	namespace fs = std::filesystem;
	auto is_safe_relative = [](const std::string& candidate) {
		if (candidate.empty() || candidate.front() == '/')
			return false;
		for (const fs::path& part : fs::path{candidate})
			if (part == "..")
				return false;
		return true;
	};
	if (!is_safe_relative(from))
		return Error::invalidArgument("path '" + from + "' must be a relative path inside the worktree");
	if (!is_safe_relative(to))
		return Error::invalidArgument("path '" + to + "' must be a relative path inside the worktree");

	const fs::path from_abs = fs::path{repository.workdir()} / from;
	const fs::path to_abs = fs::path{repository.workdir()} / to;

	std::error_code ec;
	if (!fs::exists(from_abs, ec))
		return Error::notFound("path '" + from + "' does not exist");

	if (to_abs.has_parent_path() && !to_abs.parent_path().empty())
	{
		fs::create_directories(to_abs.parent_path(), ec);
		if (ec)
			return Error::io("cannot create '" + to + "' parent directory: " + ec.message());
	}

	fs::rename(from_abs, to_abs, ec);
	if (ec)
		return Error::io("cannot move '" + from + "' to '" + to + "': " + ec.message());
	return {};
}

Result<ProcessResult> move_path(const Repository& repository, const std::string& from, const std::string& to, bool force)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (from.empty() || to.empty())
		return Error::invalidArgument("empty path");
	if (repository.is_bare())
		return Error::usage("repository has no worktree");

	if (!path_is_tracked(repository, from))
	{
		Result<void> moved = move_untracked(repository, from, to);
		if (!moved)
			return moved.error();
		ProcessResult proc;
		proc.exit_code = 0;
		proc.args = {"mv", from, to};
		return proc;
	}

	std::vector<std::string> args{"mv"};
	if (force)
		args.push_back("--force");
	args.push_back(from);
	args.push_back(to);

	ProcessResult proc = run_git(repository.cli_dir(), args);
	if (proc.exit_code != 0)
		return Error::process("git mv " + from + " " + to + " failed: " + proc.err, proc.exit_code);
	return proc;
}

} // namespace tgitcore
