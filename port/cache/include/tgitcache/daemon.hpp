// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// The status cache daemon — the TGitCache.exe equivalent as a user-space
// Linux service. Single-threaded event loop:
//
//   poll() ──┬─ listen socket  → accept, read one JSON request line,
//           │                  dispatch, write one JSON response, close
//           ├─ inotify fds    → drain events → mark worktrees dirty
//           ├─ signal pipe   → SIGTERM/SIGINT → graceful shutdown
//           └─ timeout        → due refreshes (coalesced bursts / poll mode)
//
// One request per connection keeps the protocol trivial and matches the
// CLI usage pattern (connect – ask – close), mirroring TGitCache's
// single-request pipe messages.
//
// Single-instance guard: an exclusive flock on <socket>.lock plus a
// connect-probe of an existing socket file (crashed daemons leave a stale
// socket file behind; the probe distinguishes live from stale).
//
// Bounded memory: registered worktrees are capped by the registry LRU;
// resident status snapshots are capped by a snapshot LRU (evicted states
// keep their watcher and refresh on the next query).

#pragma once

#include "tgitcache/protocol.hpp"
#include "tgitcache/registry.hpp"
#include "tgitcache/worktree.hpp"

#include <poll.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace tgitcache
{

class CacheDaemon
{
public:
	struct Config
	{
		std::string socket_path; ///< default: paths::default_socket_path()
		std::string registry_path; ///< default: paths::default_registry_path()
		std::string log_path; ///< default: paths::default_log_path(); "-" = stderr, "" = none
		std::size_t max_worktrees = 128; ///< registry LRU cap
		std::size_t max_snapshots = 16; ///< resident snapshot LRU cap
		std::size_t max_watches = Watcher::default_max_watches; ///< inotify dir budget per worktree
		long debounce_ms = 150; ///< coalescing quiet period
		long max_wait_ms = 2000; ///< coalescing burst cap
		long max_staleness_ms = 30000; ///< serve-from-cache age bound
		long poll_fallback_ms = 2000; ///< degraded (no inotify) rescan period
		bool use_inotify = true;
		std::string version = "0.1.0";
	};

	explicit CacheDaemon(Config config);
	~CacheDaemon();

	CacheDaemon(const CacheDaemon&) = delete;
	CacheDaemon& operator=(const CacheDaemon&) = delete;

	/// Fills in default paths, creates directories, takes the instance
	/// lock and binds the listen socket. Returns an error message when
	/// another daemon owns the socket ("already running: ...") or the
	/// socket cannot be created. Does not start serving.
	bool bind(std::string* error);

	/// Runs the event loop until request_stop() (stop op, SIGTERM/SIGINT).
	/// Returns the process exit code to use (0 = graceful).
	int run();

	/// Async stop request (signal handler / stop op / tests).
	void request_stop();

	const Config& config() const { return m_config; }
	bool stopping() const { return m_stop; }

private:
	/// Handles one decoded request; always fills a response.
	protocol::Response handle(const protocol::Request& request);

	protocol::Response handle_status(const protocol::Request& request);
	protocol::Response handle_register(const protocol::Request& request);
	protocol::Response handle_unregister(const protocol::Request& request);
	protocol::Response handle_list();
	protocol::Response handle_ping();
	protocol::Response handle_stop();

	/// Serves one accepted connection (read line → respond → close).
	void serve_connection(int conn_fd);

	/// State for a registered root, created on demand.
	WorktreeState& worktree_state(const std::string& root);

	/// Drops a worktree's state (unregister / registry eviction).
	void drop_worktree(const std::string& root);

	/// Drops states whose roots a registry LRU eviction removed.
	void prune_unregistered_states();

	/// Longest-prefix match of a canonical query path against the
	/// registry. The daemon is the authority for the registry file.
	const RegistryEntry* find_registered(const std::string& canonical_path);

	/// Runs due refreshes; enforces the snapshot LRU.
	void process_refreshes(long now);

	/// Registers/unregisters watcher fds for the event loop poll set.
	void rebuild_poll_set();

	void log(const std::string& line);
	void log_error(const std::string& line);

	/// Resolves the admin dir to watch in addition to the worktree root
	/// (linked worktrees keep .git elsewhere).
	static std::string resolve_gitdir(const std::string& root);

	Config m_config;
	Registry m_registry;

	int m_lock_fd = -1;
	int m_listen_fd = -1;
	int m_signal_pipe[2] = {-1, -1};
	bool m_stop = false;
	bool m_registry_dirty = false;
	long m_last_registry_flush_ms = 0;

	std::map<std::string, std::unique_ptr<WorktreeState>> m_worktrees;
	std::vector<std::string> m_snapshot_lru; ///< front = most recently used

	struct pollfd_slot
	{
		int fd = -1;
		void* source = nullptr; ///< WorktreeState* for watcher fds
	};
	std::vector<struct pollfd> m_poll_fds;
	std::vector<pollfd_slot> m_poll_slots;
};

} // namespace tgitcache
