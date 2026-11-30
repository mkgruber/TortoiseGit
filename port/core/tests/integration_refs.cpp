// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: ref browsing (kinds, targets, peeling).

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/refs.hpp"
#include "tgitcore/stash.hpp"
#include "tgitcore/tag.hpp"

#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

const RefEntry* find_ref(const std::vector<RefEntry>& refs, const std::string& name)
{
	for (const RefEntry& entry : refs)
		if (entry.name == name)
			return &entry;
	return nullptr;
}

} // namespace

TEST_CASE("refs: kinds, targets and peeling", "[integration][refs]")
{
	TestRepo repo;
	repo.commit("first", {{"a.txt", "one\n"}});
	const std::string second_hash = repo.commit("second", {{"b.txt", "two\n"}});

	REQUIRE(create_tag(repo.repo(), "light")); // lightweight at HEAD
	REQUIRE(create_tag(repo.repo(), "annot", "annotated")); // annotated at HEAD

	auto refs = list_refs(repo.repo()).value();

	// HEAD comes first, symbolic to the branch
	REQUIRE(refs.size() >= 4);
	CHECK(refs[0].name == "HEAD");
	CHECK(refs[0].shorthand == "HEAD");
	CHECK(refs[0].is_head);
	CHECK(refs[0].kind == RefKind::Other);
	CHECK(refs[0].symbolic_target == "refs/heads/master");
	CHECK(refs[0].target.empty());

	// branch
	const RefEntry* master = find_ref(refs, "refs/heads/master");
	REQUIRE(master);
	CHECK(master->shorthand == "master");
	CHECK(master->kind == RefKind::Branch);
	CHECK(master->target == second_hash);
	CHECK(master->peeled.empty());

	// lightweight tag: target is the commit, nothing to peel
	const RefEntry* light = find_ref(refs, "refs/tags/light");
	REQUIRE(light);
	CHECK(light->kind == RefKind::Tag);
	CHECK(light->shorthand == "light");
	CHECK(light->target == second_hash);
	CHECK(light->peeled.empty());

	// annotated tag: target is the tag object, peeled is the commit
	const RefEntry* annot = find_ref(refs, "refs/tags/annot");
	REQUIRE(annot);
	CHECK(annot->kind == RefKind::Tag);
	CHECK(annot->target != second_hash);
	CHECK(annot->peeled == second_hash);
	CHECK(annot->symbolic_target.empty());

	// kind classification of unknown prefixes
	CHECK(ref_kind_of("refs/heads/x") == RefKind::Branch);
	CHECK(ref_kind_of("refs/remotes/origin/master") == RefKind::Remote);
	CHECK(ref_kind_of("refs/tags/v1") == RefKind::Tag);
	CHECK(ref_kind_of("refs/stash") == RefKind::Other);
	CHECK(ref_kind_of("HEAD") == RefKind::Other);
}

TEST_CASE("refs: remote-tracking refs, stash and detached HEAD", "[integration][refs]")
{
	TestRepo repo;
	const std::string hash = repo.commit("base", {{"a.txt", "one\n"}});

	TempDir dir;
	const std::string bare = init_bare_repo(dir.path() / "origin.git");
	repo.run_git_expect_ok({"remote", "add", "origin", bare});
	repo.run_git_expect_ok({"push", "origin", "master"});
	repo.run_git_expect_ok({"fetch", "origin"});

	// refs/remotes/origin/master shows up as kind Remote
	auto refs = list_refs(repo.repo()).value();
	const RefEntry* remote = find_ref(refs, "refs/remotes/origin/master");
	REQUIRE(remote);
	CHECK(remote->kind == RefKind::Remote);
	CHECK(remote->shorthand == "origin/master");
	CHECK(remote->target == hash);

	// refs/stash is kind Other
	repo.write_file("a.txt", "dirty\n");
	REQUIRE(stash_push(repo.repo()));
	refs = list_refs(repo.repo()).value();
	const RefEntry* stash = find_ref(refs, "refs/stash");
	REQUIRE(stash);
	CHECK(stash->kind == RefKind::Other);
	REQUIRE(stash_drop(repo.repo()));

	// detached HEAD: direct ref with a target
	repo.run_git_expect_ok({"checkout", "--detach"});
	refs = list_refs(repo.repo(), true).value();
	REQUIRE(!refs.empty());
	CHECK(refs[0].name == "HEAD");
	CHECK(refs[0].target == hash);
	CHECK(refs[0].symbolic_target.empty());

	// without HEAD, only refs/ remain
	refs = list_refs(repo.repo(), false).value();
	CHECK(find_ref(refs, "HEAD") == nullptr);
	REQUIRE(!refs.empty());
	CHECK(refs[0].name.rfind("refs/", 0) == 0);
}

TEST_CASE("refs: ordering groups by kind", "[integration][refs]")
{
	TestRepo repo;
	repo.commit("base", {{"a.txt", "one\n"}});
	REQUIRE(create_tag(repo.repo(), "ztag"));
	REQUIRE(create_branch(repo.repo(), "zbranch"));

	auto refs = list_refs(repo.repo(), false).value(); // no HEAD
	REQUIRE(refs.size() == 3);
	CHECK(refs[0].kind == RefKind::Branch); // master, zbranch sorted by name
	CHECK(refs[1].kind == RefKind::Branch);
	CHECK(refs[2].kind == RefKind::Tag);
	CHECK(refs[0].name == "refs/heads/master");
	CHECK(refs[1].name == "refs/heads/zbranch");
	CHECK(refs[2].name == "refs/tags/ztag");
}
