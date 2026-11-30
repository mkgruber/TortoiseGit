// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/watcher.hpp"

#include "tgitcache/paths.hpp"

#include <cerrno>
#include <cstring>
#include <sys/inotify.h>
#include <unistd.h>

#include <filesystem>

namespace tgitcache
{

namespace
{

constexpr unsigned int watch_mask()
{
	return IN_ATTRIB
		| IN_CLOSE_WRITE
		| IN_CREATE
		| IN_DELETE
		| IN_MODIFY
		| IN_MOVED_FROM
		| IN_MOVED_TO
		| IN_MOVE_SELF
		| IN_DELETE_SELF;
}

} // namespace

Watcher::Watcher(std::string root, std::vector<std::string> extra_roots, std::size_t max_watches)
	: m_root(paths::strip_trailing_slash(std::move(root)))
	, m_extra_roots(std::move(extra_roots))
	, m_max_watches(max_watches ? max_watches : 1)
{
}

Watcher::~Watcher()
{
	stop();
}

bool Watcher::start(std::string* error)
{
	if (active())
		return true;

	m_fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (m_fd < 0)
	{
		if (error)
			*error = "inotify_init1 failed: " + std::string{std::strerror(errno)};
		return false;
	}

	m_degraded = false;
	if (!add_tree(m_root, error))
	{
		stop();
		return false;
	}
	for (const std::string& extra : m_extra_roots)
	{
		if (extra.empty() || extra == m_root)
			continue;
		std::string canonical = paths::canonicalize(extra);
		if (!canonical.empty() && !paths::is_inside(m_root, canonical) && !add_tree(canonical, error))
		{
			stop();
			return false;
		}
	}
	return true;
}

void Watcher::stop()
{
	if (m_fd >= 0)
	{
		::close(m_fd);
		m_fd = -1;
	}
	m_wd_to_dir.clear();
}

bool Watcher::add_tree(const std::string& dir, std::string* error)
{
	std::error_code ec;
	if (!std::filesystem::is_directory(dir, ec))
	{
		if (error)
			*error = "watch root is not a directory: " + dir;
		return false;
	}

	// breadth-first so a mid-tree failure leaves the upper levels watched
	std::vector<std::string> queue{dir};
	std::size_t processed = 0;
	while (processed < queue.size())
	{
		std::string current = queue[processed++];
		if (!add_dir(current, error))
			return false;
		std::error_code list_ec;
		for (const auto& entry : std::filesystem::directory_iterator(current, list_ec))
		{
			if (list_ec)
				break;
			if (entry.is_directory(ec))
				queue.push_back(entry.path().string());
		}
	}
	return true;
}

bool Watcher::add_dir(const std::string& dir, std::string* error)
{
	if (m_wd_to_dir.size() >= m_max_watches)
	{
		// Too many directories for the watch budget: stop adding and let
		// the caller degrade to polling for the remainder of the tree.
		m_degraded = true;
		return true;
	}

	const int wd = ::inotify_add_watch(m_fd, dir.c_str(), watch_mask());
	if (wd < 0)
	{
		if (errno == ENOSPC)
		{
			m_degraded = true;
			return true; // kernel watch budget exhausted — degrade, not fail
		}
		if (error)
			*error = "inotify_add_watch(" + dir + ") failed: " + std::string{std::strerror(errno)};
		return false;
	}
	m_wd_to_dir[wd] = dir;
	return true;
}

void Watcher::forget_watch(int wd)
{
	m_wd_to_dir.erase(wd);
}

Watcher::DrainResult Watcher::drain()
{
	DrainResult result;

	char buffer[64 * 1024];
	while (true)
	{
		const ssize_t got = ::read(m_fd, buffer, sizeof(buffer));
		if (got <= 0)
			break; // EAGAIN (drained) or error — both end the loop

		ssize_t offset = 0;
		while (offset < got)
		{
			const auto* event = reinterpret_cast<const inotify_event*>(buffer + offset);
			offset += sizeof(inotify_event) + event->len;

			if (event->wd < 0)
			{
				result.overflow = true;
				result.changed = true;
				continue;
			}

			auto it = m_wd_to_dir.find(event->wd);
			if (it == m_wd_to_dir.end())
				continue; // stale descriptor between removal and IN_IGNORED

			const std::string& dir = it->second;

			if (event->mask & IN_Q_OVERFLOW)
			{
				result.overflow = true;
				result.changed = true;
				continue;
			}
			if (event->mask & IN_IGNORED)
			{
				forget_watch(event->wd);
				continue;
			}
			if (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF))
			{
				if (dir == m_root)
					result.root_deleted = true;
				result.changed = true;
				forget_watch(event->wd);
				continue;
			}

			result.changed = true;

			// New directory: extend the recursive watch immediately so
			// changes inside it are observed (mkdir -p; git checkout of
			// subdirectories, untracked trees, …).
			if ((event->mask & IN_ISDIR) && (event->mask & IN_CREATE))
			{
				std::string name = event->len > 0 ? std::string{event->name} : std::string{};
				if (!name.empty() && name.find('/') == std::string::npos)
					add_dir(dir + "/" + name, nullptr);
				else
					rebuild(nullptr);
			}
		}
	}

	if (result.overflow)
	{
		// A queue overflow means events were dropped: re-establish every
		// watch (some directories may be gone, new ones may exist).
		rebuild(nullptr);
	}
	return result;
}

bool Watcher::rebuild(std::string* error)
{
	if (!active())
		return start(error);

	m_wd_to_dir.clear();
	if (::close(m_fd) != 0 && error)
		*error = "close(inotify) failed: " + std::string{std::strerror(errno)};
	m_fd = -1;
	return start(error);
}

} // namespace tgitcache
