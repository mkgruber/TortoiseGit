// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/worktree.hpp"

#include "tgitcore/repo.hpp"
#include "tgitcore/status.hpp"

#include <chrono>
#include <utility>

namespace tgitcache
{

long now_ms()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

WorktreeState::WorktreeState(Config config)
	: m_root(std::move(config.root))
	, m_gitdir(std::move(config.gitdir))
	, m_debounce_ms(config.debounce_ms)
	, m_max_staleness_ms(config.max_staleness_ms)
	, m_poll_fallback_ms(config.poll_fallback_ms)
	, m_coalescer(config.debounce_ms, config.max_wait_ms)
	, m_freshness(config.max_staleness_ms)
{
}

void WorktreeState::start_watching()
{
	if (m_watcher && m_watcher->active())
		return;

	m_degraded = false;
	if (m_gitdir.empty() || m_gitdir == m_root)
		m_watcher = std::make_unique<Watcher>(m_root);
	else
		m_watcher = std::make_unique<Watcher>(m_root, std::vector<std::string>{m_gitdir});

	std::string error;
	if (!m_watcher->start(&error))
	{
		// inotify unavailable (container, seccomp, budget exhausted):
		// serve from periodic rescans instead
		m_watcher->stop();
		m_degraded = true;
		m_last_poll_refresh_ms = -1;
	}
}

void WorktreeState::stop_watching()
{
	m_watcher.reset();
}

Watcher::DrainResult WorktreeState::drain_events(long now)
{
	Watcher::DrainResult result;
	if (m_watcher && m_watcher->active())
	{
		result = m_watcher->drain();
		if (result.changed)
			mark_dirty(now);
	}
	return result;
}

void WorktreeState::mark_dirty(long now)
{
	m_coalescer.notify(now);
}

bool WorktreeState::fresh(long now) const
{
	if (!m_has_snapshot)
		return false;
	return m_freshness.fresh(now, m_snapshot_ms, m_coalescer.pending());
}

bool WorktreeState::refresh_due(long now) const
{
	if (m_degraded || (m_watcher && m_watcher->degraded()))
	{
		// poll mode: due once per poll period after the last snapshot
		if (!m_has_snapshot)
			return true;
		return (now - m_snapshot_ms) >= m_poll_fallback_ms;
	}
	return m_coalescer.due(now);
}

std::optional<long> WorktreeState::next_deadline() const
{
	if (m_degraded || (m_watcher && m_watcher->degraded()))
	{
		if (!m_has_snapshot)
			return 0; // needs an immediate first snapshot
		return m_snapshot_ms + m_poll_fallback_ms;
	}
	return m_coalescer.deadline();
}

bool WorktreeState::refresh(long now, std::string* error)
{
	const long started = now_ms();

	tgitcore::Result<tgitcore::Repository> repository = tgitcore::Repository::open(m_root);
	if (!repository)
	{
		if (error)
			*error = repository.error().message;
		return false;
	}

	tgitcore::Result<std::vector<tgitcore::FileStatusEntry>> result = tgitcore::status(repository.value());
	if (!result)
	{
		if (error)
			*error = result.error().message;
		return false;
	}

	m_entries = std::move(result.value());
	m_has_snapshot = true;
	m_snapshot_ms = now;
	m_last_refresh_ms = now_ms() - started;
	m_coalescer.reset();
	return true;
}

void WorktreeState::evict_snapshot()
{
	m_entries.clear();
	m_entries.shrink_to_fit();
	m_has_snapshot = false;
	m_snapshot_ms = -1;
}

} // namespace tgitcache
