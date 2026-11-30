// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Daemon auto-start: `tgitcache status <path>` must work without the user
// having started anything (contract §5.2: "spawns/starts the daemon on
// demand"). This module probes the socket, spawns a detached tgitcached
// when nobody is listening, and waits for the socket to accept.
//
// Spawn shape: double-fork + setsid so the daemon survives the CLI's exit
// and is reaped by init (no zombies); stdio redirected to the daemon log
// (or /dev/null). The single-instance lock in CacheDaemon::bind() makes
// concurrent CLI auto-starts safe: losers of the flock race simply wait
// for the winner's socket.

#pragma once

#include "tgitcore/error.hpp"

#include <string>

namespace tgitcache::autostart
{

/// Finds the tgitcached binary next to the current executable, via
/// $TGITCACHE_DAEMON_PATH, or on $PATH. Empty when not found.
std::string locate_daemon_binary();

/// Ensures a daemon is accepting connections on `socket_path`: probes,
/// spawns a detached daemon when needed, waits up to `timeout_ms` for the
/// socket. Succeeds immediately when the daemon already runs.
tgitcore::Result<void> ensure_daemon(const std::string& socket_path, const std::string& registry_path, const std::string& log_path, long timeout_ms = 5000);

} // namespace tgitcache::autostart
