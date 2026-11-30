// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/daemon.hpp"

#include "tgitcache/paths.hpp"
#include "tgitcache/protocol.hpp"

#include "tgitcore/repo.hpp"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>

namespace tgitcache
{

namespace
{

constexpr long registry_flush_interval_ms = 30000;
constexpr std::size_t max_request_bytes = 1024 * 1024;
constexpr int connection_timeout_seconds = 10;

/// The daemon that currently receives SIGTERM/SIGINT (at most one live
/// daemon per process; tests run daemons sequentially).
CacheDaemon* g_active_daemon = nullptr;

void on_termination_signal(int)
{
	if (g_active_daemon)
		g_active_daemon->request_stop();
}

/// Opens (appending) the daemon log; truncates an oversized file first.
FILE* open_log(const std::string& path)
{
	if (path.empty())
		return nullptr;
	if (path == "-")
		return stderr;
	struct stat st{};
	if (::stat(path.c_str(), &st) == 0 && st.st_size > 4 * 1024 * 1024)
		::truncate(path.c_str(), 0);
	return std::fopen(path.c_str(), "a");
}

std::string timestamp()
{
	std::time_t now = std::time(nullptr);
	char buffer[32] = {};
	std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
	return buffer;
}

} // namespace

CacheDaemon::CacheDaemon(Config config)
	: m_config(std::move(config))
	, m_registry(m_config.registry_path.empty() ? paths::default_registry_path() : m_config.registry_path, m_config.max_worktrees)
{
	if (m_config.socket_path.empty())
		m_config.socket_path = paths::default_socket_path();
	if (m_config.registry_path.empty())
		m_config.registry_path = paths::default_registry_path();
	if (m_config.log_path.empty())
		m_config.log_path = paths::default_log_path();
}

CacheDaemon::~CacheDaemon()
{
	request_stop();
	if (m_listen_fd >= 0)
	{
		::close(m_listen_fd);
		m_listen_fd = -1;
		::unlink(m_config.socket_path.c_str());
	}
	if (m_lock_fd >= 0)
	{
		::flock(m_lock_fd, LOCK_UN);
		::close(m_lock_fd);
		m_lock_fd = -1;
	}
	if (m_signal_pipe[0] >= 0)
	{
		::close(m_signal_pipe[0]);
		m_signal_pipe[0] = -1;
	}
	if (m_signal_pipe[1] >= 0)
	{
		::close(m_signal_pipe[1]);
		m_signal_pipe[1] = -1;
	}
	if (g_active_daemon == this)
		g_active_daemon = nullptr;
}

bool CacheDaemon::bind(std::string* error)
{
	auto fail = [&](const std::string& message)
	{
		if (error)
			*error = message;
		return false;
	};

	if (!paths::ensure_parent_dirs(m_config.socket_path, error))
		return false;

	// Single-instance guard: an exclusive lock on <socket>.lock. A second
	// daemon fails here; the CLI autostart waits for the socket instead of
	// spawning a duplicate (autostart.cpp retries the connect).
	const std::string lock_path = m_config.socket_path + ".lock";
	m_lock_fd = ::open(lock_path.c_str(), O_CREAT | O_CLOEXEC | O_RDWR, 0644);
	if (m_lock_fd < 0)
		return fail("cannot open " + lock_path + ": " + std::string{std::strerror(errno)});
	if (::flock(m_lock_fd, LOCK_EX | LOCK_NB) != 0)
		return fail("another tgitcached instance owns " + lock_path);

	// Live-daemon probe: if something accepts on the socket path, refuse
	// to start (the lock is held, so this cannot race a starting peer).
	struct sockaddr_un address{};
	address.sun_family = AF_UNIX;
	if (m_config.socket_path.size() >= sizeof(address.sun_path))
		return fail("socket path too long: " + m_config.socket_path);
	std::strncpy(address.sun_path, m_config.socket_path.c_str(), sizeof(address.sun_path) - 1);
	int probe = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (probe >= 0)
	{
		const bool live = ::connect(probe, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) == 0;
		::close(probe);
		if (live)
			return fail("tgitcached is already running on " + m_config.socket_path);
	}

	// Stale socket file from a crashed daemon: safe to replace (the lock
	// proves no live daemon can be using it).
	::unlink(m_config.socket_path.c_str());

	// Non-blocking: run()'s accept loop drains the backlog and returns to
	// poll() — a blocking accept would sleep inside the loop and miss
	// inotify events and the stop signal.
	m_listen_fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (m_listen_fd < 0)
		return fail("socket() failed: " + std::string{std::strerror(errno)});
	if (::bind(m_listen_fd, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0)
		return fail("bind(" + m_config.socket_path + ") failed: " + std::string{std::strerror(errno)});
	if (::listen(m_listen_fd, 64) != 0)
		return fail("listen() failed: " + std::string{std::strerror(errno)});

	// Signals: SIGTERM/SIGINT request a graceful stop via the self-pipe.
	if (::pipe2(m_signal_pipe, O_NONBLOCK | O_CLOEXEC) != 0)
		return fail("pipe2() failed: " + std::string{std::strerror(errno)});
	g_active_daemon = this;
	std::signal(SIGTERM, on_termination_signal);
	std::signal(SIGINT, on_termination_signal);
	std::signal(SIGPIPE, SIG_IGN); // a client closing early must not kill us

	return true;
}

void CacheDaemon::request_stop()
{
	m_stop = true;
	if (m_signal_pipe[1] >= 0)
	{
		const char byte = 's';
		const ssize_t ignored = ::write(m_signal_pipe[1], &byte, 1);
		(void)ignored;
	}
}

int CacheDaemon::run()
{
	log("tgitcached " + m_config.version + " listening on " + m_config.socket_path);
	m_last_registry_flush_ms = now_ms();

	while (!m_stop)
	{
		rebuild_poll_set();

		// poll timeout: earliest pending refresh deadline; when nothing
		// is pending, wake only for the periodic registry flush check —
		// an idle daemon blocks in poll() and burns no CPU.
		long timeout = -1;
		long now = now_ms();
		for (const auto& [root, state] : m_worktrees)
		{
			(void)root;
			const std::optional<long> deadline = state->next_deadline();
			if (deadline.has_value())
			{
				const long delta = *deadline - now;
				if (timeout < 0 || delta < timeout)
					timeout = delta;
			}
		}
		if (m_registry_dirty)
		{
			const long flush_delta = registry_flush_interval_ms - (now - m_last_registry_flush_ms);
			if (timeout < 0 || flush_delta < timeout)
				timeout = flush_delta;
		}
		if (timeout < 0)
			timeout = 3600 * 1000; // block until an fd fires

		const int ready = ::poll(m_poll_fds.data(), m_poll_fds.size(), static_cast<int>(timeout));
		if (ready < 0 && errno != EINTR)
		{
			log_error(std::string{"poll() failed: "} + std::strerror(errno));
			break;
		}

		now = now_ms();

		// termination signal (self-pipe; poll slot index 1)
		if (m_poll_fds.size() >= 2 && (m_poll_fds[1].revents & POLLIN) != 0)
		{
			char buffer[64];
			while (::read(m_signal_pipe[0], buffer, sizeof(buffer)) > 0)
			{
			}
			break;
		}

		// inotify events → mark dirty (the coalescer defers the rescan)
		for (std::size_t i = 2; i < m_poll_fds.size(); ++i)
		{
			if (m_poll_fds[i].revents == 0)
				continue;
			auto* state = static_cast<WorktreeState*>(m_poll_slots[i].source);
			if (!state)
				continue;
			const Watcher::DrainResult drained = state->drain_events(now);
			if (drained.overflow)
				log("watcher queue overflow for " + state->root() + "; watches re-established");
			if (drained.root_deleted)
				log("watch root deleted: " + state->root());
		}

		// client connections (poll slot index 0)
		if (m_poll_fds[0].revents != 0)
		{
			while (!m_stop)
			{
				const int conn = ::accept4(m_listen_fd, nullptr, nullptr, SOCK_CLOEXEC);
				if (conn < 0)
					break;
				serve_connection(conn);
			}
		}

		if (m_stop)
			break;

		process_refreshes(now);

		// periodic registry flush (lastUsed bumps; every 30s at most)
		if (m_registry_dirty && now - m_last_registry_flush_ms > registry_flush_interval_ms)
		{
			std::string error;
			m_registry.save(&error);
			if (!error.empty())
				log_error("registry flush failed: " + error);
			m_registry_dirty = false;
			m_last_registry_flush_ms = now;
		}
	}

	std::string error;
	m_registry.save(&error);
	if (!error.empty())
		log_error("registry flush on shutdown failed: " + error);
	log("tgitcached stopped");
	if (m_listen_fd >= 0)
	{
		::close(m_listen_fd);
		m_listen_fd = -1;
		::unlink(m_config.socket_path.c_str());
	}
	return 0;
}

void CacheDaemon::rebuild_poll_set()
{
	m_poll_fds.clear();
	m_poll_slots.clear();

	auto add = [&](int fd, short events, void* source)
	{
		if (fd < 0)
			return;
		struct pollfd pfd{};
		pfd.fd = fd;
		pfd.events = events;
		m_poll_fds.push_back(pfd);
		m_poll_slots.push_back(pollfd_slot{fd, source});
	};

	// slot 0: listen socket; slot 1: signal pipe; slots 2+: watchers
	add(m_listen_fd, POLLIN, nullptr);
	add(m_signal_pipe[0], POLLIN, nullptr);
	for (const auto& [root, state] : m_worktrees)
	{
		(void)root;
		add(state->watch_fd(), POLLIN, state.get());
	}
}

protocol::Response CacheDaemon::handle(const protocol::Request& request)
{
	switch (request.op)
	{
		case protocol::Request::Op::Status:
			return handle_status(request);
		case protocol::Request::Op::Register:
			return handle_register(request);
		case protocol::Request::Op::Unregister:
			return handle_unregister(request);
		case protocol::Request::Op::List:
			return handle_list();
		case protocol::Request::Op::Ping:
			return handle_ping();
		case protocol::Request::Op::Stop:
			return handle_stop();
	}
	protocol::Response response;
	response.ok = false;
	response.op = protocol::op_name(request.op);
	response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::UsageError);
	response.error = "unsupported op";
	return response;
}

const RegistryEntry* CacheDaemon::find_registered(const std::string& canonical_path)
{
	return m_registry.find_containing(canonical_path);
}

std::string CacheDaemon::resolve_gitdir(const std::string& root)
{
	tgitcore::Result<std::string> admin = tgitcore::repo::admin_dir_path(root);
	if (admin)
		return paths::strip_trailing_slash(admin.value());
	return std::string{};
}

WorktreeState& CacheDaemon::worktree_state(const std::string& root)
{
	auto it = m_worktrees.find(root);
	if (it != m_worktrees.end())
		return *it->second;

	WorktreeState::Config config;
	config.root = root;
	config.gitdir = resolve_gitdir(root);
	config.debounce_ms = m_config.debounce_ms;
	config.max_wait_ms = m_config.max_wait_ms;
	config.max_staleness_ms = m_config.max_staleness_ms;
	config.poll_fallback_ms = m_config.poll_fallback_ms;
	config.use_inotify = m_config.use_inotify;
	config.max_watches = m_config.max_watches;

	auto state = std::make_unique<WorktreeState>(std::move(config));
	state->start_watching();
	if (state->degraded() && m_config.use_inotify)
		log("inotify unavailable for " + root + "; using polling fallback");
	WorktreeState& ref = *state;
	m_worktrees[root] = std::move(state);
	return ref;
}

void CacheDaemon::drop_worktree(const std::string& root)
{
	m_worktrees.erase(root);
	m_snapshot_lru.erase(std::remove(m_snapshot_lru.begin(), m_snapshot_lru.end(), root), m_snapshot_lru.end());
}

/// Drops states of worktrees that a registry LRU eviction removed.
void CacheDaemon::prune_unregistered_states()
{
	for (auto it = m_worktrees.begin(); it != m_worktrees.end();)
	{
		if (!m_registry.find(it->first))
			it = m_worktrees.erase(it);
		else
			++it;
	}
	for (auto it = m_snapshot_lru.begin(); it != m_snapshot_lru.end();)
	{
		if (!m_registry.find(*it))
			it = m_snapshot_lru.erase(it);
		else
			++it;
	}
}

protocol::Response CacheDaemon::handle_status(const protocol::Request& request)
{
	protocol::Response response;
	response.op = "status";

	if (request.path.empty())
	{
		response.ok = false;
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::InvalidArgument);
		response.error = "status: path required";
		return response;
	}

	const std::string canonical = paths::canonicalize(request.path);
	const RegistryEntry* entry = find_registered(canonical);
	if (!entry)
	{
		// Not registered: the contract's exit-1 case. The message covers
		// both "not a worktree at all" and "valid worktree, never
		// registered" — registration is explicit (README, "Registration").
		response.ok = false;
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::NotFound);
		response.error = "not a registered worktree: " + canonical + " (run: tgitcache register <path>)";
		return response;
	}

	WorktreeState& state = worktree_state(entry->path);
	const long now = now_ms();
	bool refreshed = false;
	if (!state.fresh(now))
	{
		std::string error;
		if (!state.refresh(now, &error))
		{
			response.ok = false;
			response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::GitError);
			response.error = "status refresh failed for " + entry->path + ": " + error;
			return response;
		}
		refreshed = true;
	}

	response.ok = true;
	response.root = entry->path;
	response.id = entry->id;
	protocol::set_entries(response, state.entries());
	response.from_cache = !refreshed;
	response.age_ms = now - state.snapshot_ms();
	response.refresh_ms = state.last_refresh_duration_ms();

	m_registry.touch(entry->path);
	m_registry_dirty = true;

	// snapshot LRU: most recently used last
	m_snapshot_lru.erase(std::remove(m_snapshot_lru.begin(), m_snapshot_lru.end(), entry->path), m_snapshot_lru.end());
	m_snapshot_lru.push_back(entry->path);
	return response;
}

protocol::Response CacheDaemon::handle_register(const protocol::Request& request)
{
	protocol::Response response;
	response.op = "register";

	if (request.path.empty())
	{
		response.ok = false;
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::InvalidArgument);
		response.error = "register: path required";
		return response;
	}

	const std::string canonical = paths::canonicalize(request.path);
	tgitcore::Result<std::string> root = tgitcore::repo::find_root(canonical);
	if (!root)
	{
		response.ok = false;
		response.error_kind = protocol::error_kind_name(root.error().kind);
		response.error = root.error().message;
		return response;
	}

	// Bare repositories have no working tree to watch or status.
	tgitcore::Result<tgitcore::Repository> opened = tgitcore::Repository::open(root.value());
	if (opened && opened.value().is_bare())
	{
		response.ok = false;
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::InvalidArgument);
		response.error = "bare repository has no working tree: " + root.value();
		return response;
	}

	std::string error;
	auto [entry, already] = m_registry.add(root.value(), 0, &error);
	if (!error.empty())
		log_error("registry write failed: " + error);
	prune_unregistered_states();

	WorktreeState& state = worktree_state(entry.path);
	state.mark_dirty(now_ms()); // force a first snapshot on the next query

	response.ok = true;
	response.root = entry.path;
	response.id = entry.id;
	response.already = already;
	if (!already)
		log("registered " + entry.path);
	return response;
}

protocol::Response CacheDaemon::handle_unregister(const protocol::Request& request)
{
	protocol::Response response;
	response.op = "unregister";

	if (request.path.empty())
	{
		response.ok = false;
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::InvalidArgument);
		response.error = "unregister: path required";
		return response;
	}

	const std::string canonical = paths::canonicalize(request.path);
	const RegistryEntry* entry = find_registered(canonical);
	if (!entry)
	{
		response.ok = false;
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::NotFound);
		response.error = "not a registered worktree: " + canonical;
		return response;
	}

	// copy the fields first: entry points into the registry vector and
	// remove() erases (destroys) that element
	const std::string root_path = entry->path;
	const std::string root_id = entry->id;

	std::string error;
	if (!m_registry.remove(root_path, &error))
	{
		response.ok = false;
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::IoError);
		response.error = "registry update failed: " + error;
		return response;
	}
	drop_worktree(root_path);
	log("unregistered " + root_path);

	response.ok = true;
	response.root = root_path;
	response.id = root_id;
	return response;
}

protocol::Response CacheDaemon::handle_list()
{
	protocol::Response response;
	response.op = "list";
	response.ok = true;
	m_registry.reload();
	for (const RegistryEntry& entry : m_registry.entries())
	{
		protocol::WorktreeInfo info;
		info.id = entry.id;
		info.path = entry.path;
		info.added_at = entry.added_at;
		info.last_used = entry.last_used;
		response.worktrees.push_back(std::move(info));
	}
	return response;
}

protocol::Response CacheDaemon::handle_ping()
{
	protocol::Response response;
	response.op = "ping";
	response.ok = true;
	response.pid = static_cast<long long>(::getpid());
	response.version = m_config.version;
	return response;
}

protocol::Response CacheDaemon::handle_stop()
{
	protocol::Response response;
	response.op = "stop";
	response.ok = true;
	response.pid = static_cast<long long>(::getpid());
	log("stop requested by client");
	request_stop();
	return response;
}

void CacheDaemon::serve_connection(int conn_fd)
{
	struct timeval tv{};
	tv.tv_sec = connection_timeout_seconds;
	::setsockopt(conn_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	::setsockopt(conn_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

	std::string request_line;
	request_line.reserve(256);
	char buffer[4096];
	while (request_line.size() < max_request_bytes)
	{
		const ssize_t got = ::recv(conn_fd, buffer, sizeof(buffer), 0);
		if (got <= 0)
			break;
		request_line.append(buffer, static_cast<std::size_t>(got));
		const std::string::size_type newline = request_line.find('\n');
		if (newline != std::string::npos)
		{
			request_line.resize(newline);
			break;
		}
	}
	if (!request_line.empty() && request_line.back() == '\r')
		request_line.pop_back();

	protocol::Response response;
	std::optional<protocol::Request> request = protocol::decode_request(request_line);
	if (!request)
	{
		response.ok = false;
		response.op = "";
		response.error_kind = protocol::error_kind_name(tgitcore::ErrorKind::InvalidArgument);
		response.error = "malformed request";
	}
	else
	{
		response = handle(*request);
	}

	const std::string out = protocol::encode_response(response) + "\n";
	std::size_t sent = 0;
	while (sent < out.size())
	{
		const ssize_t n = ::send(conn_fd, out.data() + sent, out.size() - sent, MSG_NOSIGNAL);
		if (n <= 0)
			break;
		sent += static_cast<std::size_t>(n);
	}
	::shutdown(conn_fd, SHUT_RDWR);
	::close(conn_fd);
}

void CacheDaemon::process_refreshes(long now)
{
	for (const auto& [root, state] : m_worktrees)
	{
		if (!state->refresh_due(now))
			continue;
		std::string error;
		if (!state->refresh(now, &error))
			log_error("background refresh failed for " + root + ": " + error);
	}

	// snapshot LRU: evict the least recently used snapshot vectors
	while (m_snapshot_lru.size() > m_config.max_snapshots)
	{
		const std::string victim = m_snapshot_lru.front();
		auto it = m_worktrees.find(victim);
		if (it != m_worktrees.end())
			it->second->evict_snapshot();
		m_snapshot_lru.erase(m_snapshot_lru.begin());
	}
}

void CacheDaemon::log(const std::string& line)
{
	FILE* file = open_log(m_config.log_path);
	if (!file)
		return;
	std::fprintf(file, "[%s] %s\n", timestamp().c_str(), line.c_str());
	std::fflush(file);
	if (file != stderr)
		std::fclose(file);
}

void CacheDaemon::log_error(const std::string& line)
{
	log("ERROR: " + line);
}

} // namespace tgitcache
