// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// In-process daemon integration tests: a real CacheDaemon bound to a
// temp socket, driven over the real socket protocol (client::send_request)
// against real temporary git repositories. Covers registration,
// equivalence with a direct libtgitcore status, incremental refresh via
// inotify, staleness, bounded memory and restart resilience.

#include "helpers.hpp"

#include "tgitcache/client.hpp"
#include "tgitcache/daemon.hpp"
#include "tgitcache/paths.hpp"
#include "tgitcache/protocol.hpp"
#include "tgitcache/status_format.hpp"

#include <catch2/catch_test_macros.hpp>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <thread>

using namespace tgitcache;
using namespace tgitcache::protocol;
using tgittest::TempDir;
using tgittest::TestRepo;

namespace
{

/// A CacheDaemon bound to a temp socket, run()ning on its own thread.
class DaemonRunner
{
public:
	explicit DaemonRunner(CacheDaemon::Config config)
		: m_daemon{std::move(config)}
	{
		std::string error;
		REQUIRE(m_daemon.bind(&error));
		m_thread = std::thread{[this] { m_exit_code = m_daemon.run(); }};
	}

	~DaemonRunner()
	{
		m_daemon.request_stop();
		if (m_thread.joinable())
			m_thread.join();
	}

	DaemonRunner(const DaemonRunner&) = delete;
	DaemonRunner& operator=(const DaemonRunner&) = delete;

	CacheDaemon& daemon() { return m_daemon; }
	int exit_code() const { return m_exit_code; }

	Response request(Request::Op op, const std::string& path = {})
	{
		Request request;
		request.op = op;
		request.path = path;
		auto result = client::send_request(m_daemon.config().socket_path, request, 2000);
		REQUIRE(result);
		return result.value();
	}

	Response expect_ok(Request::Op op, const std::string& path = {})
	{
		Response response = request(op, path);
		INFO(response.error);
		REQUIRE(response.ok);
		return response;
	}

private:
	CacheDaemon m_daemon;
	std::thread m_thread;
	int m_exit_code = -1;
};

CacheDaemon::Config make_config(const std::string& base)
{
	CacheDaemon::Config config;
	config.socket_path = base + "/daemon.sock";
	config.registry_path = base + "/registry.json";
	config.log_path = base + "/daemon.log";
	config.debounce_ms = 60; // snappy for tests
	config.max_staleness_ms = 60000; // long: tests control freshness via events
	return config;
}

/// Sorts entries by path for comparison.
std::vector<tgitcore::FileStatusEntry> sorted(std::vector<tgitcore::FileStatusEntry> entries)
{
	std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.path < b.path; });
	return entries;
}

/// Field-wise comparison (tgitcore::FileStatusEntry has no operator==).
bool entries_equal(const std::vector<tgitcore::FileStatusEntry>& a, const std::vector<tgitcore::FileStatusEntry>& b)
{
	if (a.size() != b.size())
		return false;
	for (std::size_t i = 0; i < a.size(); ++i)
	{
		if (a[i].path != b[i].path || a[i].x != b[i].x || a[i].y != b[i].y || a[i].orig_path != b[i].orig_path)
			return false;
	}
	return true;
}

void check_equivalence(const std::vector<tgitcore::FileStatusEntry>& actual, const std::vector<tgitcore::FileStatusEntry>& expected)
{
	REQUIRE(actual.size() == expected.size());
	for (std::size_t i = 0; i < actual.size(); ++i)
	{
		INFO("entry " << i << ": " << actual[i].path << " vs " << expected[i].path);
		CHECK(actual[i].path == expected[i].path);
		CHECK(actual[i].x == expected[i].x);
		CHECK(actual[i].y == expected[i].y);
		CHECK(actual[i].orig_path == expected[i].orig_path);
		CHECK(actual[i].staged() == expected[i].staged());
		CHECK(actual[i].unmerged() == expected[i].unmerged());
	}
}

/// Polls the daemon until the status matches the expectation (or the
/// deadline passes — inotify delivery + debounce are asynchronous).
bool wait_for_status(DaemonRunner& runner, const std::string& path, const std::vector<tgitcore::FileStatusEntry>& expected, int timeout_ms = 5000)
{
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{timeout_ms};
	while (std::chrono::steady_clock::now() < deadline)
	{
		Response response = runner.request(Request::Op::Status, path);
		if (response.ok && entries_equal(sorted(to_core_entries(response.entries)), sorted(expected)))
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds{25});
	}
	return false;
}

} // namespace

TEST_CASE("daemon serves registered worktrees over the socket", "[daemon]")
{
	TempDir base;
	TestRepo repo;
	DaemonRunner runner{make_config(base.str())};

	// before registration: NotFound
	Response unregistered = runner.request(Request::Op::Status, repo.root());
	CHECK_FALSE(unregistered.ok);
	CHECK(unregistered.error_kind == "notFound");

	// register: resolves the worktree root
	Response registered = runner.expect_ok(Request::Op::Register, repo.root());
	CHECK(registered.root == repo.root());
	CHECK_FALSE(registered.already);

	// list shows it
	Response list = runner.expect_ok(Request::Op::List);
	REQUIRE(list.worktrees.size() == 1);
	CHECK(list.worktrees[0].path == repo.root());

	// first status: on-demand refresh, then equivalence with direct status
	Response status = runner.expect_ok(Request::Op::Status, repo.root());
	CHECK_FALSE(status.from_cache); // cold
	check_equivalence(to_core_entries(status.entries), repo.direct_status());

	// warm: served from the snapshot without a rescan
	Response warm = runner.expect_ok(Request::Op::Status, repo.root());
	CHECK(warm.from_cache);

	// queries from a subdirectory resolve to the same worktree
	repo.write_file("src/main.cpp", "int main() { return 0; }\n");
	Response from_subdir = runner.expect_ok(Request::Op::Status, repo.root() + "/src");
	CHECK(from_subdir.root == repo.root());

	// unregister: state freed, status fails again
	runner.expect_ok(Request::Op::Unregister, repo.root());
	Response after_unregister = runner.request(Request::Op::Status, repo.root());
	CHECK_FALSE(after_unregister.ok);
	CHECK(after_unregister.error_kind == "notFound");

	// re-register works
	runner.expect_ok(Request::Op::Register, repo.root());
}

TEST_CASE("inotify changes trigger an incremental refresh", "[daemon]")
{
	TempDir base;
	TestRepo repo;
	DaemonRunner runner{make_config(base.str())};

	runner.expect_ok(Request::Op::Register, repo.root());
	REQUIRE(wait_for_status(runner, repo.root(), repo.direct_status()));

	// mutate the worktree outside the daemon: inotify must observe it and
	// the next status must reflect it (equivalence with direct status)
	repo.write_file("notes.txt", "hello");
	REQUIRE(wait_for_status(runner, repo.root(), repo.direct_status()));

	// stage the change (index rewrite under .git)
	repo.stage({});
	REQUIRE(wait_for_status(runner, repo.root(), repo.direct_status()));

	// new nested directory with files
	repo.write_file("deep/nested/dir/file.txt", "data");
	REQUIRE(wait_for_status(runner, repo.root(), repo.direct_status()));

	// delete a tracked file
	repo.delete_file("notes.txt");
	REQUIRE(wait_for_status(runner, repo.root(), repo.direct_status()));
}

TEST_CASE("staleness bound forces an on-demand refresh", "[daemon]")
{
	TempDir base;
	TestRepo repo;

	CacheDaemon::Config config = make_config(base.str());
	config.max_staleness_ms = 0; // every query must rescan
	DaemonRunner runner{config};

	runner.expect_ok(Request::Op::Register, repo.root());
	Response first = runner.expect_ok(Request::Op::Status, repo.root());
	CHECK_FALSE(first.from_cache);
	// let the snapshot age beyond the zero staleness bound
	std::this_thread::sleep_for(std::chrono::milliseconds{5});
	Response second = runner.expect_ok(Request::Op::Status, repo.root());
	CHECK_FALSE(second.from_cache); // snapshot always stale → refresh
}

TEST_CASE("registry survives a daemon restart", "[daemon]")
{
	TempDir base;
	TestRepo repo;
	const CacheDaemon::Config config = make_config(base.str());

	std::string root_id;
	{
		DaemonRunner runner{config};
		Response registered = runner.expect_ok(Request::Op::Register, repo.root());
		root_id = registered.id;
	} // destructor stops the daemon gracefully

	// a fresh daemon on the same socket+registry resumes the registration
	DaemonRunner runner{config};
	Response list = runner.expect_ok(Request::Op::List);
	REQUIRE(list.worktrees.size() == 1);
	CHECK(list.worktrees[0].id == root_id);
	CHECK(list.worktrees[0].path == repo.root());

	Response status = runner.expect_ok(Request::Op::Status, repo.root());
	CHECK_FALSE(status.from_cache); // snapshot memory does not survive (by design)
	check_equivalence(to_core_entries(status.entries), repo.direct_status());
}

TEST_CASE("snapshot LRU keeps memory bounded without losing correctness", "[daemon]")
{
	TempDir base;
	TestRepo repo_a;
	TestRepo repo_b;

	CacheDaemon::Config config = make_config(base.str());
	config.max_snapshots = 1; // only one resident entry vector
	DaemonRunner runner{config};

	runner.expect_ok(Request::Op::Register, repo_a.root());
	runner.expect_ok(Request::Op::Register, repo_b.root());

	// alternating queries evict snapshots transparently
	for (int i = 0; i < 3; ++i)
	{
		Response a = runner.expect_ok(Request::Op::Status, repo_a.root());
		check_equivalence(to_core_entries(a.entries), repo_a.direct_status());
		Response b = runner.expect_ok(Request::Op::Status, repo_b.root());
		check_equivalence(to_core_entries(b.entries), repo_b.direct_status());
	}
}

TEST_CASE("register rejects non-worktrees and bare repositories", "[daemon]")
{
	TempDir base;
	TempDir plain; // a plain directory
	DaemonRunner runner{make_config(base.str())};

	Response not_repo = runner.request(Request::Op::Register, plain.str());
	CHECK_FALSE(not_repo.ok);
	CHECK(not_repo.error_kind == "notFound");

	// bare repository
	TempDir bare;
	std::filesystem::create_directories(bare.str() + "/objects");
	std::filesystem::create_directories(bare.str() + "/refs");
	std::ofstream{bare.str() + "/HEAD"} << "ref: refs/heads/main\n";
	std::ofstream{bare.str() + "/config"} << "[core]\n\tbare = true\n";
	Response bare_response = runner.request(Request::Op::Register, bare.str());
	CHECK_FALSE(bare_response.ok);
}

TEST_CASE("the stop op shuts the daemon down gracefully", "[daemon]")
{
	TempDir base;
	DaemonRunner runner{make_config(base.str())};

	Response stopped = runner.expect_ok(Request::Op::Stop);
	CHECK(stopped.pid != 0);
	// the daemon thread exits; DaemonRunner's join confirms a clean exit
}

TEST_CASE("ping reports pid and version", "[daemon]")
{
	TempDir base;
	CacheDaemon::Config config = make_config(base.str());
	config.version = "test-version";
	DaemonRunner runner{config};

	Response ping = runner.expect_ok(Request::Op::Ping);
	CHECK(ping.pid == static_cast<long long>(::getpid()));
	CHECK(ping.version == "test-version");
}

TEST_CASE("malformed protocol lines get an error response", "[daemon]")
{
	TempDir base;
	DaemonRunner runner{make_config(base.str())};

	// raw socket write of garbage
	const std::string socket = runner.daemon().config().socket_path;
	int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
	struct sockaddr_un address{};
	address.sun_family = AF_UNIX;
	std::strncpy(address.sun_path, socket.c_str(), sizeof(address.sun_path) - 1);
	REQUIRE(::connect(fd, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) == 0);
	const std::string garbage = "this is not json\n";
	REQUIRE(::send(fd, garbage.data(), garbage.size(), 0) == static_cast<ssize_t>(garbage.size()));
	char buffer[512] = {};
	REQUIRE(::recv(fd, buffer, sizeof(buffer) - 1, 0) > 0);
	::close(fd);

	const std::optional<Response> response = decode_response(std::string{buffer});
	REQUIRE(response);
	CHECK_FALSE(response->ok);
	CHECK(response->error_kind == "invalidArgument");
}
