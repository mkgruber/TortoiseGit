// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// The client half of the socket protocol, used by the `tgitcache` CLI and
// by tests: connect (with retry window — the daemon may just be starting),
// send one request line, read one response line, close.

#pragma once

#include "tgitcache/protocol.hpp"
#include "tgitcore/error.hpp"

#include <string>

namespace tgitcache::client
{

/// True when a process currently accepts connections on the socket.
bool daemon_running(const std::string& socket_path);

/// Connect-send-receive one request. Retries the connect for up to
/// `connect_timeout_ms` (races with a starting daemon), then fails with
/// an IoError. Response read deadline: 30 s.
tgitcore::Result<protocol::Response> send_request(const std::string& socket_path, const protocol::Request& request, long connect_timeout_ms = 1500);

} // namespace tgitcache::client
