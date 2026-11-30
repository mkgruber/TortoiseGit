// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Status: libgit2 implementation plus the porcelain-v2 -z parser used for
// the CLI-backed fallback (cf. upstream src/Git/GitStatus.cpp).

#include "tgitcore/status.hpp"

#include "libgit2.hpp"
#include "tgitcore/process.hpp"
#include "utils.hpp"

#include <algorithm>

namespace tgitcore
{

namespace
{

char delta_to_char(git_delta_t delta)
{
	switch (delta)
	{
		case GIT_DELTA_ADDED:
			return 'A';
		case GIT_DELTA_DELETED:
			return 'D';
		case GIT_DELTA_MODIFIED:
			return 'M';
		case GIT_DELTA_RENAMED:
			return 'R';
		case GIT_DELTA_COPIED:
			return 'C';
		case GIT_DELTA_TYPECHANGE:
			return 'T';
		case GIT_DELTA_CONFLICTED:
			return 'U';
		case GIT_DELTA_UNTRACKED:
			return '?';
		case GIT_DELTA_IGNORED:
			return '!';
		default:
			return ' ';
	}
}

} // namespace

std::vector<FileStatusEntry> parse_porcelain_v2_z(const std::string& data)
{
	std::vector<FileStatusEntry> entries;

	// Records are NUL-separated; rename records carry a second
	// NUL-separated token holding the original path.
	std::vector<std::string_view> tokens;
	std::size_t start = 0;
	while (start <= data.size())
	{
		std::size_t pos = data.find('\0', start);
		if (pos == std::string::npos)
		{
			if (start < data.size())
				tokens.emplace_back(data.data() + start, data.size() - start);
			break;
		}
		tokens.emplace_back(data.data() + start, pos - start);
		start = pos + 1;
	}

	std::size_t i = 0;
	while (i < tokens.size())
	{
		std::string_view token = tokens[i];
		if (token.empty())
		{
			++i;
			continue;
		}

		FileStatusEntry entry;
		bool valid = false;
		bool rename = false;

		switch (token[0])
		{
			case '1':
			{
				// 1 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <path>
				auto parts = detail::split_max(token, ' ', 9);
				if (parts.size() == 9 && parts[1].size() == 2)
				{
					entry.x = parts[1][0];
					entry.y = parts[1][1];
					entry.path = parts[8];
					valid = true;
				}
				break;
			}
			case '2':
			{
				// 2 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <X><score> <path>\0<origPath>
				auto parts = detail::split_max(token, ' ', 10);
				if (parts.size() == 10 && parts[1].size() == 2)
				{
					entry.x = parts[1][0];
					entry.y = parts[1][1];
					entry.path = parts[9];
					valid = true;
					rename = true;
				}
				break;
			}
			case 'u':
			{
				// u <XY> <sub> <m1> <m2> <m3> <mW> <h1> <h2> <h3> <path>
				auto parts = detail::split_max(token, ' ', 11);
				if (parts.size() == 11 && parts[1].size() == 2)
				{
					entry.x = parts[1][0];
					entry.y = parts[1][1];
					entry.path = parts[10];
					valid = true;
				}
				break;
			}
			case '?':
			case '!':
			{
				entry.x = token[0];
				entry.y = token[0];
				if (token.size() > 2 && token[1] == ' ')
				{
					entry.path = std::string{token.substr(2)};
					valid = true;
				}
				break;
			}
			default:
				break;
		}

		if (valid)
		{
			// porcelain v2 marks "unchanged" with '.', while the libgit2
			// path (and the FileStatusEntry contract) uses a space
			if (entry.x == '.')
				entry.x = ' ';
			if (entry.y == '.')
				entry.y = ' ';

			if (rename && i + 1 < tokens.size() && !tokens[i + 1].empty() && tokens[i + 1][0] != '1' && tokens[i + 1][0] != '2' && tokens[i + 1][0] != 'u' && tokens[i + 1][0] != '?' && tokens[i + 1][0] != '!')
			{
				entry.orig_path = std::string{tokens[i + 1]};
				++i;
			}
			entries.push_back(std::move(entry));
		}
		++i;
	}

	return entries;
}

Result<std::vector<FileStatusEntry>> status(const Repository& repository, const StatusOptions& options)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	git_status_options opts{};	opts.version = GIT_STATUS_OPTIONS_VERSION;
	opts.show = GIT_STATUS_SHOW_INDEX_AND_WORKDIR;
	opts.flags = GIT_STATUS_OPT_EXCLUDE_SUBMODULES;
	if (options.include_untracked)
		opts.flags |= GIT_STATUS_OPT_INCLUDE_UNTRACKED;
	if (options.include_untracked && options.recurse_untracked_dirs)
		opts.flags |= GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS;
	if (options.include_ignored)
		opts.flags |= GIT_STATUS_OPT_INCLUDE_IGNORED;

	git_status_list* list_raw = nullptr;
	const int rc = git_status_list_new(&list_raw, repository.raw(), &opts);
	if (rc != 0)
		return detail::make_git_error("git_status_list_new", rc);
	detail::StatusListPtr list{list_raw};

	std::vector<FileStatusEntry> entries;
	const std::size_t count = detail::status_entry_count(list.get());
	entries.reserve(count);
	for (std::size_t i = 0; i < count; ++i)
	{
		const git_status_entry* entry = git_status_byindex(list.get(), i);
		if (!entry)
			continue;

		FileStatusEntry result;
		if (entry->index_to_workdir && entry->index_to_workdir->status == GIT_DELTA_CONFLICTED)
		{
			result.x = 'U';
			result.y = 'U';
			result.path = entry->index_to_workdir->new_file.path ? entry->index_to_workdir->new_file.path : "";
		}
		else
		{
			if (entry->head_to_index)
			{
				result.x = delta_to_char(entry->head_to_index->status);
				if (entry->head_to_index->status == GIT_DELTA_RENAMED || entry->head_to_index->status == GIT_DELTA_COPIED)
					result.orig_path = entry->head_to_index->old_file.path ? entry->head_to_index->old_file.path : "";
			}
			if (entry->index_to_workdir)
			{
				result.y = delta_to_char(entry->index_to_workdir->status);
				if (!entry->head_to_index && (entry->index_to_workdir->status == GIT_DELTA_RENAMED || entry->index_to_workdir->status == GIT_DELTA_COPIED))
					result.orig_path = entry->index_to_workdir->old_file.path ? entry->index_to_workdir->old_file.path : "";
				if (result.path.empty())
					result.path = entry->index_to_workdir->new_file.path ? entry->index_to_workdir->new_file.path : "";
			}
			if (result.path.empty() && entry->head_to_index)
				result.path = entry->head_to_index->new_file.path ? entry->head_to_index->new_file.path : "";

			// git shows untracked/ignored entries as "??" / "!!"
			if (!entry->head_to_index && entry->index_to_workdir &&
				(entry->index_to_workdir->status == GIT_DELTA_UNTRACKED || entry->index_to_workdir->status == GIT_DELTA_IGNORED))
			{
				result.x = result.y = delta_to_char(entry->index_to_workdir->status);
			}
		}
		entries.push_back(std::move(result));
	}

	std::sort(entries.begin(), entries.end(), [](const FileStatusEntry& a, const FileStatusEntry& b) { return a.path < b.path; });
	return entries;
}

Result<std::vector<FileStatusEntry>> status_via_cli(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	ProcessResult proc = run_git(repository.cli_dir(), {"status", "--porcelain=v2", "-z", "--untracked-files=all"});
	if (proc.exit_code != 0)
		return Error::process("git status failed: " + proc.err, proc.exit_code);
	return parse_porcelain_v2_z(proc.out);
}

} // namespace tgitcore
