// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Pure, clock-injected policies that decide WHEN a worktree snapshot is
// stale and must be recomputed. Both classes are header-implemented and
// unit-tested in isolation (tests/unit_policy.cpp); the daemon feeds them
// a monotonic millisecond clock (CLOCK_MONOTONIC).
//
// Coalescer (change coalescing): file system events arrive in bursts
// (a checkout rewrites thousands of files). Instead of rescanning per
// event, the first event arms a deadline `debounce_ms` into the future;
// every further event only re-arms the deadline up to `max_wait_ms` after
// the FIRST event (burst cap), so a continuous event stream still triggers
// a refresh eventually. When the deadline passes, one refresh coalesces
// the whole burst.
//
// FreshnessPolicy (bounded staleness): a snapshot is servable from cache
// while it is neither marked dirty (events pending) nor older than
// `max_staleness_ms`. This bounds the worst-case staleness for changes
// the watcher could not observe (missed events, degraded poll mode) —
// a query then triggers an on-demand refresh.

#pragma once

#include <optional>

namespace tgitcache
{

/// Debounce/coalescing state for one worktree (see header comment).
/// All times are monotonic milliseconds.
class Coalescer
{
public:
	Coalescer(long debounce_ms, long max_wait_ms)
		: m_debounce_ms(debounce_ms)
		, m_max_wait_ms(max_wait_ms)
	{
	}

	/// Records a change event at `now`. Arms (or re-arms) the refresh
	/// deadline, capped at first_event + max_wait_ms.
	void notify(long now)
	{
		if (!m_first_event)
			m_first_event = now;
		const long capped = *m_first_event + m_max_wait_ms;
		m_deadline = now + m_debounce_ms;
		if (*m_deadline > capped)
			m_deadline = capped;
	}

	/// True when a refresh should run at `now` (deadline passed).
	bool due(long now) const
	{
		return m_deadline.has_value() && now >= *m_deadline;
	}

	/// True when at least one event is pending (not yet coalesced into a
	/// refresh). A pending burst makes the snapshot dirty.
	bool pending() const { return m_deadline.has_value(); }

	/// The armed refresh deadline, when a burst is pending.
	std::optional<long> deadline() const { return m_deadline; }

	/// Clears the coalesced burst; call after a refresh consumed it.
	void reset()
	{
		m_first_event.reset();
		m_deadline.reset();
	}

private:
	long m_debounce_ms;
	long m_max_wait_ms;
	std::optional<long> m_first_event;
	std::optional<long> m_deadline;
};

/// Staleness policy for one snapshot (see header comment).
class FreshnessPolicy
{
public:
	explicit FreshnessPolicy(long max_staleness_ms)
		: m_max_staleness_ms(max_staleness_ms)
	{
	}

	/// True when the snapshot taken at `snapshot_ms` can be served from
	/// cache at `now`: no pending changes and age within the bound.
	bool fresh(long now, long snapshot_ms, bool has_pending_changes) const
	{
		return !has_pending_changes && (now - snapshot_ms) <= m_max_staleness_ms;
	}

	long max_staleness_ms() const { return m_max_staleness_ms; }

private:
	long m_max_staleness_ms;
};

} // namespace tgitcache
