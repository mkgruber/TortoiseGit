// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: tags (list/create/delete/verify).

#include "helpers.hpp"

#include "tgitcore/clone.hpp"
#include "tgitcore/tag.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

TEST_CASE("tags: lightweight and annotated tags round trip", "[integration][tags]")
{
	TestRepo repo;
	const std::string first_hash = repo.commit("first", {{"a.txt", "one\n"}});
	const std::string second_hash = repo.commit("second", {{"b.txt", "two\n"}});

	// lightweight: no message, points directly at the commit
	Result<std::string> lightweight = create_tag(repo.repo(), "v1.0");
	REQUIRE(lightweight);
	CHECK(lightweight.value() == "v1.0");

	// annotated: tag object with message + tagger
	Result<std::string> annotated = create_tag(repo.repo(), "v2.0", "release two");
	REQUIRE(annotated);
	CHECK(annotated.value() == "v2.0");

	auto tags = list_tags(repo.repo()).value();
	REQUIRE(tags.size() == 2);
	CHECK(tags[0].name == "v1.0");
	CHECK_FALSE(tags[0].annotated);
	CHECK(tags[0].target == second_hash);
	CHECK(tags[0].peeled == second_hash);
	CHECK(tags[0].message.empty());

	CHECK(tags[1].name == "v2.0");
	CHECK(tags[1].annotated);
	CHECK(tags[1].target != second_hash); // the tag object, not the commit
	CHECK(tags[1].peeled == second_hash); // peels to the commit
	CHECK(tags[1].message == "release two");
	CHECK(tags[1].tagger == "T Git");
	CHECK(tags[1].tagger_email == "tgit@example.com");
	CHECK(tags[1].date > 0);
}

TEST_CASE("tags: create at a specific target, list order, delete", "[integration][tags]")
{
	TestRepo repo;
	const std::string first_hash = repo.commit("first", {{"a.txt", "one\n"}});
	repo.commit("second", {{"b.txt", "two\n"}});

	// target ref selection
	REQUIRE(create_tag(repo.repo(), "old", "", "HEAD~1"));
	auto tags = list_tags(repo.repo()).value();
	REQUIRE(tags.size() == 1);
	CHECK(tags[0].name == "old");
	CHECK(tags[0].target == first_hash);

	// duplicate names are rejected
	Result<std::string> duplicate = create_tag(repo.repo(), "old");
	CHECK_FALSE(duplicate);
	CHECK(duplicate.error().kind == ErrorKind::InvalidArgument);

	// invalid target is a git error
	Result<std::string> bad_target = create_tag(repo.repo(), "ghost", "", "no-such-rev");
	CHECK_FALSE(bad_target);

	// delete removes the tag; deleting again fails with NotFound
	REQUIRE(delete_tag(repo.repo(), "old"));
	CHECK(list_tags(repo.repo()).value().empty());
	Result<void> deleted_again = delete_tag(repo.repo(), "old");
	CHECK_FALSE(deleted_again);
	CHECK(deleted_again.error().kind == ErrorKind::NotFound);
}

TEST_CASE("tags: appear in a clone fetched from a bare origin", "[integration][tags]")
{
	TestRepo repo;
	repo.commit("first", {{"a.txt", "one\n"}});
	REQUIRE(create_tag(repo.repo(), "v1.0", "annotated one"));

	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");
	repo.run_git_expect_ok({"remote", "add", "origin", bare});
	repo.run_git_expect_ok({"push", "origin", "master", "--tags"});

	// a fresh clone sees the tag (annotated, peeled to the commit)
	Result<std::string> cloned = clone(bare, (dir.path() / "clone").string());
	REQUIRE(cloned);
	Result<Repository> opened = Repository::open(cloned.value());
	REQUIRE(opened);
	auto tags = list_tags(opened.value()).value();
	REQUIRE(tags.size() == 1);
	CHECK(tags[0].name == "v1.0");
	CHECK(tags[0].annotated);
	CHECK(tags[0].message == "annotated one");
}

TEST_CASE("tags: verifying an unsigned tag fails (gpg path)", "[integration][tags]")
{
	TestRepo repo;
	repo.commit("first", {{"a.txt", "one\n"}});
	REQUIRE(create_tag(repo.repo(), "v1.0"));

	// no signature -> `git tag -v` fails; surfaced as an error result
	Result<ProcessResult> verified = verify_tag(repo.repo(), "v1.0");
	CHECK_FALSE(verified);
	CHECK(verified.error().kind == ErrorKind::ProcessError);

	Result<ProcessResult> missing = verify_tag(repo.repo(), "no-such-tag");
	CHECK_FALSE(missing);
}
