// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Integration tests: export/archive (directory, tar, zip).

#include "helpers.hpp"

#include "tgitcore/export.hpp"
#include "tgitcore/tag.hpp"

#include <filesystem>
#include <fstream>
#include <string>

using namespace tgitcore;
using namespace tgittest;

namespace
{

std::string read_bytes(const std::filesystem::path& file, std::size_t count)
{
	std::ifstream in{file, std::ios::binary};
	std::string bytes(count, '\0');
	in.read(bytes.data(), static_cast<std::streamsize>(count));
	bytes.resize(static_cast<std::size_t>(in.gcount()));
	return bytes;
}

} // namespace

TEST_CASE("export: extract a revision into a directory", "[integration][export]")
{
	TestRepo repo;
	repo.commit("first", {{"a.txt", "one\n"}});
	repo.commit("second", {{"sub/b.txt", "two\n"}});

	TempDir out;

	// HEAD export: full tree, no temp tar left behind
	REQUIRE(export_archive(repo.repo(), "HEAD", (out.path() / "dir").string()));
	CHECK(std::filesystem::exists(out.path() / "dir" / "a.txt"));
	CHECK(read_bytes(out.path() / "dir" / "a.txt", 4) == "one\n");
	CHECK(std::filesystem::exists(out.path() / "dir" / "sub" / "b.txt"));
	CHECK_FALSE(std::filesystem::exists(out.path() / "dir" / ".tgitcore-export.tar"));

	// rev-selectable: the first commit only
	REQUIRE(export_archive(repo.repo(), "HEAD~1", (out.path() / "first").string()));
	CHECK(std::filesystem::exists(out.path() / "first" / "a.txt"));
	CHECK_FALSE(std::filesystem::exists(out.path() / "first" / "sub"));

	// a tag resolves like any rev
	REQUIRE(create_tag(repo.repo(), "snap"));
	REQUIRE(export_archive(repo.repo(), "snap", (out.path() / "tagged").string()));
	CHECK(std::filesystem::exists(out.path() / "tagged" / "sub" / "b.txt"));

	// unresolvable revisions are errors
	Result<void> bad = export_archive(repo.repo(), "no-such-rev", (out.path() / "x").string());
	CHECK_FALSE(bad);
	CHECK(bad.error().kind == ErrorKind::ProcessError);
	CHECK_FALSE(std::filesystem::exists(out.path() / "x" / ".tgitcore-export.tar"));
}

TEST_CASE("export: tar and zip archives", "[integration][export]")
{
	TestRepo repo;
	repo.commit("first", {{"a.txt", "one\n"}, {"b.bin", "\x00\x01\x02\n"}});

	TempDir out;

	ExportOptions tar_options;
	tar_options.format = ExportFormat::Tar;
	REQUIRE(export_archive(repo.repo(), "HEAD", (out.path() / "snap.tar").string(), tar_options));
	CHECK(std::filesystem::file_size(out.path() / "snap.tar") > 0);

	// the tarball lists both files (binary content intact)
	ProcessResult tar_list = run_process("tar", {"-tf", (out.path() / "snap.tar").string()});
	REQUIRE(tar_list.exit_code == 0);
	CHECK(tar_list.out.find("a.txt") != std::string::npos);
	CHECK(tar_list.out.find("b.bin") != std::string::npos);

	ExportOptions zip_options;
	zip_options.format = ExportFormat::Zip;
	REQUIRE(export_archive(repo.repo(), "HEAD", (out.path() / "snap.zip").string(), zip_options));
	CHECK(std::filesystem::file_size(out.path() / "snap.zip") > 0);
	// a zip starts with the PK magic
	CHECK(read_bytes(out.path() / "snap.zip", 2) == "PK");

	// default format is Directory (creating the dir on demand)
	REQUIRE(export_archive(repo.repo(), "HEAD", (out.path() / "again").string()));
	CHECK(std::filesystem::exists(out.path() / "again" / "a.txt"));
}
