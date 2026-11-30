// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: cleanup (git clean wrapper, dry-run split).

#include "helpers.hpp"

#include "tgitcore/cleanup.hpp"
#include "tgitcore/ignore.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("cleanup: dry-run lists and real run removes", "[integration][cleanup]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});
	repo.write_file("junk.txt", "x\n");
	std::filesystem::create_directories(repo.workdir_path() + "/junkdir");
	repo.write_file("junkdir/inner.txt", "x\n");
	repo.write_file("ignored.log", "x\n");
	REQUIRE(add_ignore_pattern(repo.repo(), "*.log"));
	// track the .gitignore so it does not show up as untracked itself
	repo.commit("track gitignore", {{".gitignore", "*.log\n"}});

	// dry run is the default: lists everything, removes nothing
	CleanResult dry = cleanup(repo.repo(), CleanOptions{}).value();
	REQUIRE(dry.files.size() == 1);
	CHECK(dry.files[0] == "junk.txt");
	REQUIRE(dry.dirs.size() == 1);
	CHECK(dry.dirs[0] == "junkdir");
	CHECK(dry.ignored_files.empty());
	CHECK(repo.file_exists("junk.txt"));
	CHECK(repo.file_exists("junkdir/inner.txt"));

	// with include_ignored the dry run splits ignored entries out
	CleanOptions ignored_options;
	ignored_options.include_ignored = true;
	CleanResult split = cleanup(repo.repo(), ignored_options).value();
	REQUIRE(split.files.size() == 1);
	CHECK(split.files[0] == "junk.txt");
	REQUIRE(split.dirs.size() == 1);
	CHECK(split.dirs[0] == "junkdir");
	REQUIRE(split.ignored_files.size() == 1);
	CHECK(split.ignored_files[0] == "ignored.log");

	// real run without -x: untracked gone, tracked and ignored stay
	CleanOptions real;
	real.dry_run = false;
	CleanResult removed = cleanup(repo.repo(), real).value();
	REQUIRE(removed.files.size() == 1);
	REQUIRE(removed.dirs.size() == 1);
	CHECK(removed.ignored_files.empty());
	CHECK_FALSE(repo.file_exists("junk.txt"));
	CHECK_FALSE(repo.file_exists("junkdir/inner.txt"));
	CHECK(repo.file_exists("a.txt"));
	CHECK(repo.file_exists("ignored.log"));

	// real run with -x removes the ignored leftover
	CleanOptions real_ignored;
	real_ignored.dry_run = false;
	real_ignored.include_ignored = true;
	CleanResult removed_ignored = cleanup(repo.repo(), real_ignored).value();
	REQUIRE(removed_ignored.ignored_files.size() == 1);
	CHECK(removed_ignored.ignored_files[0] == "ignored.log");
	CHECK_FALSE(repo.file_exists("ignored.log"));
	CHECK(removed_ignored.files.empty());

	// nothing left to clean
	CHECK(cleanup(repo.repo(), CleanOptions{}).value().empty());
}

TEST_CASE("cleanup: without -d only files are covered", "[integration][cleanup]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "1\n"}});
	repo.write_file("junk.txt", "x\n");
	std::filesystem::create_directories(repo.workdir_path() + "/junkdir");
	repo.write_file("junkdir/inner.txt", "x\n");

	CleanOptions options;
	options.remove_untracked_dirs = false;
	CleanResult dry = cleanup(repo.repo(), options).value();
	REQUIRE(dry.files.size() == 1);
	CHECK(dry.files[0] == "junk.txt");
	CHECK(dry.dirs.empty()); // the directory is not recursed into

	options.dry_run = false;
	REQUIRE(cleanup(repo.repo(), options).value().files.size() == 1);
	CHECK_FALSE(repo.file_exists("junk.txt"));
	CHECK(repo.file_exists("junkdir/inner.txt")); // untouched without -d
}

TEST_CASE("cleanup: parse_clean_output splits files and dirs", "[unit][cleanup]")
{
	std::vector<std::string> files;
	std::vector<std::string> dirs;

	parse_clean_output("Would remove a.txt\n", files, dirs);
	REQUIRE(files.size() == 1);
	CHECK(files[0] == "a.txt");
	CHECK(dirs.empty());

	parse_clean_output("Would remove build/\nWould remove nested/dir/\n", files, dirs);
	REQUIRE(files.size() == 1);
	REQUIRE(dirs.size() == 2);
	CHECK(dirs[0] == "build");
	CHECK(dirs[1] == "nested/dir");

	parse_clean_output("Removing x.txt\n", files, dirs);
	REQUIRE(files.size() == 2);
	CHECK(files[1] == "x.txt");

	// chatter lines are ignored
	files.clear();
	dirs.clear();
	parse_clean_output("Skipping repository submodule/\n\nwarning: something\n", files, dirs);
	CHECK(files.empty());
	CHECK(dirs.empty());
}
