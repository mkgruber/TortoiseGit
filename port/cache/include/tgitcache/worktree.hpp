// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Cached state for one registered worktree: a recursive inotify Watcher
// (or a polling fallback), a Coalescer that debounces change bursts, and
// the last status snapshot taken with libtgitcore's libgit2 status
// (tgitcore::status — identical semantics to `tgit status`).
//
// Refresh model ("incremental refresh"): the snapshot is recomputed only
// when something might have changed — a coalesced file-system burst
// reached its deadline, the staleness bound expired, or a query arrived
// while the state was dirty. Between refreshes the daemon burns zero CPU
// (no periodic rescans while idle; the daemon's poll() sleeps).
//
// Bounded memory: the daemon keeps at most `max_snapshots` entry vectors
// resident; evict_snapshot() drops this worktree's entries (the watcher
// stays; the next query just refreshes).

#pragma once

#include "tgitcache/policy.hpp"
#include "tgitcore/status.hpp"
#include "tgitcache/watcher.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tgitcache
{

/// Monotonic wall-clock helper (milliseconds since an arbitrary point).
long now_ms();

class WorktreeState
{
public:
	struct Config
	{
		std::string root; ///< canonical worktree root
		std::string gitdir; ///< admin dir to watch additionally (may be empty)
		long debounce_ms = 150; ///< coalescing quiet period
		long max_wait_ms = 2000; ///< coalescing burst cap
		long max_staleness_ms = 30000; ///< serve-from-cache age bound
		long poll_fallback_ms = 2000; ///< degraded mode rescan period
		bool use_inotify = true;
		std::size_t max_watches = Watcher::default_max_watches;
	};

	explicit WorktreeState(Config config);

	const std::string& root() const { return m_root; }
	bool watching() const { return m_watcher && m_watcher->active(); }
	/// True when the watcher had to fall back to polling.
	bool degraded() const { return m_degraded; }

	/// Starts watching (inotify when enabled and available). Never throws;
	/// on watcher failure the state degrades to poll mode.
	void start_watching();

	/// Stops watching and releases kernel resources.
	void stop_watching();

	/// The watcher's poll fd for the daemon event loop (-1 when none).
	int watch_fd() const { return (m_watcher && m_watcher->active()) ? m_watcher->fd() : -1; }

	/// Drains pending inotify events and feeds them to the coalescer.
	/// Returns what the watcher saw (used by tests and the daemon log).
	Watcher::DrainResult drain_events(long now);

	/// Records that the worktree may have changed (from any source).
	void mark_dirty(long now);

	/// True when the current snapshot may be served without a rescan.
	bool fresh(long now) const;

	/// True when a background refresh is due (coalesced burst deadline or
	/// poll-mode period passed).
	bool refresh_due(long now) const;

	/// Monotonic deadline of the next background refresh, if any.
	std::optional<long> next_deadline() const;

	/// Recomputes the status snapshot via libgit2 (tgitcore::status).
	/// Returns false and fills `error` on repository errors.
	bool refresh(long now, std::string* error);

	const std::vector<tgitcore::FileStatusEntry>& entries() const { return m_entries; }
	bool has_snapshot() const { return m_has_snapshot; }
	long snapshot_ms() const { return m_snapshot_ms; }
	long last_refresh_duration_ms() const { return m_last_refresh_ms; }

	/// Drops the snapshot vector (LRU eviction by the daemon).
	void evict_snapshot();

private:
	WorktreeState(const WorktreeState&) = delete;
	WorktreeState& operator=(const WorktreeState&) = delete;

	std::string m_root;
	std::string m_gitdir;
	long m_debounce_ms;
	long m_max_staleness_ms;
	long m_poll_fallback_ms;

	std::unique_ptr<Watcher> m_watcher;
	bool m_degraded = false;
	long m_last_poll_refresh_ms = -1;

	Coalescer m_coalescer;
	FreshnessPolicy m_freshness;

	std::vector<tgitcore::FileStatusEntry> m_entries;
	bool m_has_snapshot = false;
	long m_snapshot_ms = -1;
	long m_last_refresh_ms = -1; ///< duration of the last refresh
};

} // namespace tgitcache
