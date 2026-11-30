// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Recursive inotify watcher for one worktree — the Linux replacement of
// upstream TGitCache's FindFirstChangeNotification / ReadDirectoryChangesW
// loop (src/TGitCache/...). One Watcher instance owns one inotify
// instance and a watch descriptor per directory under the worktree root
// (and under the admin dir, which may live outside the worktree for
// linked worktrees — index/HEAD changes must be observed too).
//
// The watcher only decides WHEN a worktree might have changed (it feeds
// the worktree's Coalescer); WHAT changed is recomputed by a full libgit2
// status snapshot (src/worktree.cpp). This mirrors TGitCache, where a
// change notification invalidates the cached status of the whole folder.
//
// Degradation: when inotify is unavailable (init fails), the per-worktree
// watch limit (max_watches, default 10000 dirs) is hit, or the kernel
// queue overflows persistently, the watcher reports degraded() and the
// daemon falls back to periodic polling for that worktree (bounded, no
// busy loop — the daemon's poll() sleeps between rounds).

#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace tgitcache
{

class Watcher
{
public:
	struct DrainResult
	{
		bool changed = false; ///< at least one relevant event (files, dirs, git metadata)
		bool overflow = false; ///< kernel queue overflowed — caller must rescan
		bool root_deleted = false; ///< the watched root itself disappeared
	};

	static constexpr std::size_t default_max_watches = 10000;

	/// `root` and `extra_roots` are canonical absolute paths; every
	/// directory beneath each of them gets a watch descriptor.
	Watcher(std::string root, std::vector<std::string> extra_roots = {}, std::size_t max_watches = default_max_watches);
	~Watcher();

	Watcher(const Watcher&) = delete;
	Watcher& operator=(const Watcher&) = delete;

	/// Initializes inotify and adds all directory watches. On failure the
	/// watcher stays inactive (poll mode is the caller's fallback).
	bool start(std::string* error = nullptr);

	void stop();

	bool active() const { return m_fd >= 0; }
	bool degraded() const { return m_degraded; }

	/// The inotify fd for the daemon's event loop (-1 when inactive).
	int fd() const { return m_fd; }

	/// Number of live watch descriptors (for tests/diagnostics).
	std::size_t watch_count() const { return m_wd_to_dir.size(); }

	/// Reads and processes all pending events (non-blocking). Newly
	/// created directories are watched recursively; deleted directories
	/// release their watch (IN_IGNORED); queue overflow marks overflow.
	DrainResult drain();

	/// Closes and re-establishes all watches (used after overflow).
	bool rebuild(std::string* error = nullptr);

private:
	bool add_tree(const std::string& dir, std::string* error);
	bool add_dir(const std::string& dir, std::string* error);
	void forget_watch(int wd);

	std::string m_root;
	std::vector<std::string> m_extra_roots;
	std::size_t m_max_watches;
	int m_fd = -1;
	bool m_degraded = false;
	std::unordered_map<int, std::string> m_wd_to_dir;
};

} // namespace tgitcache
