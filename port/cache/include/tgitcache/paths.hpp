// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Filesystem and XDG path helpers: where the socket, the registry and the
// log live, and how query paths are canonicalized before matching against
// registered worktree roots.

#pragma once

#include <optional>
#include <string>

namespace tgitcache::paths
{

/// Absolute, symlink-free path of `path` (realpath(3)). For paths that do
/// not exist, canonicalizes the deepest existing ancestor and appends the
/// remaining components, so discovery works from deleted subdirectories
/// too (mirrors git's behavior of walking up from the argument).
std::string canonicalize(const std::string& path);

/// Returns the argument with a trailing slash removed, if present.
std::string strip_trailing_slash(const std::string& path);

/// True when `path` equals `root` or lies below it (both must be
/// canonical, no trailing slashes).
bool is_inside(const std::string& root, const std::string& path);

/// XDG_RUNTIME_DIR, or the fallback /tmp/tgitcache-<uid> when unset
/// (WSL sessions without systemd may not export XDG_RUNTIME_DIR).
/// Does NOT create the directory.
std::string runtime_dir();

/// XDG_STATE_HOME, or ~/.local/state when unset. No trailing slash.
std::string state_dir();

/// Default socket path: <runtime_dir>/tgitcache/daemon.sock.
std::string default_socket_path();

/// Default registry file: <state_dir>/tgitcache/registry.json.
std::string default_registry_path();

/// Default daemon log file: <state_dir>/tgitcache/daemon.log.
std::string default_log_path();

/// Creates parent directories of `file_path` (best effort).
bool ensure_parent_dirs(const std::string& file_path, std::string* error = nullptr);

} // namespace tgitcache::paths
