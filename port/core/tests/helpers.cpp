// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "helpers.hpp"

#include "tgitcore/branch.hpp"
#include "tgitcore/config.hpp"

#include <git2.h>

#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace tgittest
{

namespace
{

/// Redirects HOME to a temp dir and isolates the tests from the user's
/// real git config: created before main() runs (static initialization),
/// removed after main() returns. Both libgit2 and the git CLI (spawned
/// by the library and by tests) honor these variables.
struct HermeticEnv
{
	std::filesystem::path home;

	HermeticEnv()
	{
		std::filesystem::path base = std::filesystem::temp_directory_path();
		static std::atomic<unsigned long> counter{0};
		home = base / ("tgitcore-test-home-" + std::to_string(static_cast<long>(getpid())) + "-" + std::to_string(counter.fetch_add(1)));
		std::filesystem::create_directories(home);

		// set the environment BEFORE git_libgit2_init(): libgit2 caches the
		// global config search path at init time, so initializing before
		// HOME is redirected would pin the real user's ~/.gitconfig
		::setenv("HOME", home.c_str(), 1);
		::setenv("GIT_CONFIG_NOSYSTEM", "1", 1);
		::setenv("GIT_TERMINAL_PROMPT", "0", 1);
		::setenv("LC_ALL", "C", 1);
		::unsetenv("XDG_CONFIG_HOME");
		::unsetenv("XDG_CONFIG_DIRS");

		// the phase-2 submodule/clone fixtures clone submodules from
		// local paths; git >= 2.38.3 refuses the file transport for
		// submodules unless it is explicitly allowed. This global config
		// exists only inside the hermetic test HOME — production code
		// never sets it.
		{
			std::ofstream global_config{home / ".gitconfig", std::ios::binary};
			global_config << "[protocol \"file\"]\n\tdisable = false\n\tallow = always\n";
		}

		// libgit2 1.9 requires git_libgit2_init() before ANY library call
		// (the fixtures below use libgit2 directly, e.g. git_repository_init)
		git_libgit2_init();
	}

	~HermeticEnv()
	{
		git_libgit2_shutdown();
		std::error_code ec;
		std::filesystem::remove_all(home, ec);
	}
};

const HermeticEnv g_hermetic_env;

std::filesystem::path unique_dir(const char* prefix)
{
	static std::atomic<unsigned long> counter{0};
	std::filesystem::path base = std::filesystem::temp_directory_path();
	return base / (std::string{prefix} + "-" + std::to_string(static_cast<long>(getpid())) + "-" + std::to_string(counter.fetch_add(1)));
}

} // namespace

std::string test_home()
{
	return g_hermetic_env.home.string();
}

TempDir::TempDir()
	: m_path{unique_dir("tgitcore-test")}
{
	std::filesystem::create_directories(m_path);
}

TempDir::~TempDir()
{
	std::error_code ec;
	std::filesystem::remove_all(m_path, ec);
}

TestRepo::TestRepo()
{
	git_repository* raw = nullptr;
	const int rc = git_repository_init(&raw, m_dir.str().c_str(), 0);
	REQUIRE(rc == 0); // libgit2 initialized by the library's first use
	REQUIRE(raw != nullptr);
	git_repository_free(raw);

	tgitcore::Result<tgitcore::Repository> opened = tgitcore::Repository::open(m_dir.str());
	REQUIRE(opened);
	m_repo = std::move(opened.value());

	// repo-local identity so commits never depend on the environment
	REQUIRE(tgitcore::set_config(m_repo, "user.name", "T Git", tgitcore::ConfigLevel::Repository));
	REQUIRE(tgitcore::set_config(m_repo, "user.email", "tgit@example.com", tgitcore::ConfigLevel::Repository));
	REQUIRE(tgitcore::set_config(m_repo, "commit.gpgsign", "false", tgitcore::ConfigLevel::Repository));
}

TestRepo::~TestRepo() = default;

void TestRepo::write_file(const std::string& relpath, const std::string& content)
{
	std::filesystem::path full = std::filesystem::path(m_dir.path()) / relpath;
	std::filesystem::create_directories(full.parent_path());
	std::ofstream file{full, std::ios::binary};
	file << content;
	REQUIRE(file.good());
}

void TestRepo::delete_file(const std::string& relpath)
{
	std::error_code ec;
	REQUIRE(std::filesystem::remove(std::filesystem::path(m_dir.path()) / relpath, ec));
}

bool TestRepo::file_exists(const std::string& relpath) const
{
	return std::filesystem::exists(std::filesystem::path(m_dir.path()) / relpath);
}

std::string TestRepo::read_file(const std::string& relpath) const
{
	std::ifstream file{std::filesystem::path(m_dir.path()) / relpath, std::ios::binary};
	return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

std::string TestRepo::commit(const std::string& message, const std::vector<std::pair<std::string, std::string>>& files)
{
	std::vector<std::string> paths;
	paths.reserve(files.size());
	for (const auto& [relpath, content] : files)
	{
		write_file(relpath, content);
		paths.push_back(relpath);
	}

	REQUIRE(tgitcore::stage(m_repo, paths));
	tgitcore::Result<std::string> hash = tgitcore::commit(m_repo, message);
	REQUIRE(hash);
	return hash.value();
}

tgitcore::ProcessResult TestRepo::run_git_expect_ok(const std::vector<std::string>& args)
{
	tgitcore::ProcessResult proc = tgitcore::run_process(tgitcore::git_binary_name(), args, m_dir.str());
	std::string cmdline = "git";
	for (const auto& arg : args)
		cmdline += " " + arg;
	INFO(cmdline << " -> exit " << proc.exit_code << "\nstdout: " << proc.out << "\nstderr: " << proc.err);
	REQUIRE(proc.exit_code == 0);
	return proc;
}

std::string TestRepo::current_branch_name()
{
	tgitcore::Result<std::string> branch = tgitcore::current_branch(m_repo);
	REQUIRE(branch);
	return branch.value();
}

std::string init_bare_repo(const std::filesystem::path& dir)
{
	std::filesystem::create_directories(dir);
	tgitcore::ProcessResult proc = tgitcore::run_process(tgitcore::git_binary_name(), {"init", "--bare", dir.string()}, std::filesystem::temp_directory_path().string());
	REQUIRE(proc.exit_code == 0);
	return dir.string();
}

std::string cli_binary()
{
	if (const char* env = std::getenv("TGITCORE_CLI_PATH"))
		if (*env)
			return env;
	// absolute: the tests chdir into per-test temp directories before
	// spawning the CLI, so a relative "./tgit" would not resolve there
	return (std::filesystem::current_path() / "tgit").string();
}

} // namespace tgittest
