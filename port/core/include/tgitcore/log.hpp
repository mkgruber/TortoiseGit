// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Commit history queries (libgit2 revwalk).
//
// RevisionEntry mirrors upstream src/Git/GitRev.h (author/committer, dates,
// subject/body split of the commit message, hash, parent count), extended
// with the short hash and the refs pointing at a commit.

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tgitcore
{

struct RevisionEntry
{
	std::string hash; ///< full object id (40 hex chars for SHA-1)
	std::string abbrev; ///< abbreviated object id
	std::string author;
	std::string author_email;
	std::string committer;
	std::string committer_email;
	std::int64_t commit_time = 0; ///< unix timestamp of the commit
	int tz_offset = 0; ///< timezone offset in minutes, like git
	std::string subject; ///< first paragraph of the message
	std::string body; ///< rest of the message after the subject
	int parent_count = 0;
	std::vector<std::string> refs; ///< shorthand refs pointing at this commit ("HEAD" first)
};

struct LogOptions
{
	std::string range; ///< rev range or single ref; empty = HEAD ("A..B", "HEAD", "master~2", …)
	bool all = false; ///< walk all refs (git log --all)
	int max_count = -1; ///< limit number of commits (< 0 = unlimited)
	std::string path; ///< only commits touching this path (repository-relative)
};

/// Commit history via libgit2 revwalk, newest first.
Result<std::vector<RevisionEntry>> log(const Repository& repository, const LogOptions& options = {});

/// Formats a commit date like "2025-03-01 12:34:56 +0100" (git style),
/// honoring the timezone offset that git recorded.
std::string format_commit_date(std::int64_t unix_time, int tz_offset_minutes);

/// One-line log formatting: "<abbrev> (<refs>) <date> <author> <subject>",
/// omitting parts that are empty. Mirrors git log --oneline --date=short
/// combined with the branch decorations TortoiseGit's log list shows.
std::string format_revision_oneline(const RevisionEntry& entry);

/// Splits a commit message into subject (first paragraph, newlines folded
/// to spaces) and body (rest, trimmed). Mirrors the subject/body split of
/// upstream GitRev (which follows git's conventions).
void split_message(const std::string& message, std::string& subject, std::string& body);

} // namespace tgitcore
