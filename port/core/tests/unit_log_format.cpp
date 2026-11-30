// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the log formatting helpers (date format, subject/body
// split, oneline rendering).

#include "helpers.hpp"

#include "tgitcore/log.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("message splitting follows git conventions", "[unit][log]")
{
	SECTION("subject and body")
	{
		std::string subject;
		std::string body;
		split_message("Fix the thing\n\nThe thing was broken in two ways.\n\nFixes: #42\n", subject, body);
		CHECK(subject == "Fix the thing");
		CHECK(body == "The thing was broken in two ways.\n\nFixes: #42");
	}

	SECTION("single paragraph becomes the subject")
	{
		std::string subject;
		std::string body;
		split_message("one paragraph\nfolded over two lines\n", subject, body);
		CHECK(subject == "one paragraph folded over two lines");
		CHECK(body.empty());
	}

	SECTION("empty message")
	{
		std::string subject;
		std::string body;
		split_message("", subject, body);
		CHECK(subject.empty());
		CHECK(body.empty());
	}

	SECTION("whitespace is trimmed")
	{
		std::string subject;
		std::string body;
		split_message("\n\n  subject line  \n\n  body text \n", subject, body);
		CHECK(subject == "subject line");
		CHECK(body == "body text");
	}
}

TEST_CASE("commit date formatting", "[unit][log]")
{
	CHECK(format_commit_date(0, 0) == "1970-01-01 00:00:00 +0000");
	CHECK(format_commit_date(0, 60) == "1970-01-01 01:00:00 +0100");
	CHECK(format_commit_date(0, -330) == "1969-12-31 18:30:00 -0530");
	CHECK(format_commit_date(1709200000, 60) == "2024-02-29 10:46:40 +0100");
	CHECK(format_commit_date(1709200000, 0) == "2024-02-29 09:46:40 +0000");
}

TEST_CASE("oneline revision formatting", "[unit][log]")
{
	RevisionEntry entry;
	entry.abbrev = "abc1234";
	entry.author = "T Git";
	entry.commit_time = 1709200000;
	entry.tz_offset = 0;
	entry.subject = "Fix the thing";

	SECTION("without refs")
	{
		CHECK(format_revision_oneline(entry) == "abc1234 2024-02-29 09:46:40 +0000 T Git Fix the thing");
	}

	SECTION("with refs, HEAD first")
	{
		entry.refs = {"HEAD", "master"};
		CHECK(format_revision_oneline(entry) == "abc1234 (HEAD, master) 2024-02-29 09:46:40 +0000 T Git Fix the thing");
	}

	SECTION("empty subject is tolerated")
	{
		entry.subject = "";
		entry.refs.clear();
		CHECK(format_revision_oneline(entry) == "abc1234 2024-02-29 09:46:40 +0000 T Git");
	}
}
