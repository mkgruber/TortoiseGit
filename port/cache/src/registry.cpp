// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/registry.hpp"

#include "tgitcache/json.hpp"
#include "tgitcache/paths.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tgitcache
{

namespace
{

/// Exclusive advisory lock held for the duration of a read-modify-write
/// cycle on the registry file.
class FileLock
{
public:
	explicit FileLock(const std::string& lock_path)
	{
		m_fd = ::open(lock_path.c_str(), O_CREAT | O_CLOEXEC | O_RDWR, 0644);
		if (m_fd < 0)
			return;
		if (::flock(m_fd, LOCK_EX) != 0)
		{
			::close(m_fd);
			m_fd = -1;
		}
	}

	~FileLock()
	{
		if (m_fd >= 0)
		{
			::flock(m_fd, LOCK_UN);
			::close(m_fd);
		}
	}

	FileLock(const FileLock&) = delete;
	FileLock& operator=(const FileLock&) = delete;

	bool ok() const { return m_fd >= 0; }

private:
	int m_fd = -1;
};

bool write_file(const std::string& path, const std::string& content, std::string* error)
{
	if (!paths::ensure_parent_dirs(path, error))
		return false;
	std::string temp = path + ".tmp";
	FILE* file = std::fopen(temp.c_str(), "wb");
	if (!file)
	{
		if (error)
			*error = "cannot open " + temp + ": " + std::string{std::strerror(errno)};
		return false;
	}
	const std::size_t written = std::fwrite(content.data(), 1, content.size(), file);
	const bool ok_write = written == content.size();
	const bool ok_flush = std::fflush(file) == 0;
	std::fclose(file);
	if (!ok_write || !ok_flush)
	{
		if (error)
			*error = "short write to " + temp;
		::unlink(temp.c_str());
		return false;
	}
	if (std::rename(temp.c_str(), path.c_str()) != 0)
	{
		if (error)
			*error = "cannot rename " + temp + ": " + std::string{std::strerror(errno)};
		::unlink(temp.c_str());
		return false;
	}
	return true;
}

std::optional<std::string> read_file(const std::string& path)
{
	FILE* file = std::fopen(path.c_str(), "rb");
	if (!file)
		return std::nullopt;
	std::string content;
	char buffer[4096];
	std::size_t got = 0;
	while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
		content.append(buffer, got);
	std::fclose(file);
	return content;
}

} // namespace

std::string Registry::make_id(const std::string& canonical_path)
{
	// FNV-1a 64 over the canonical path; 16 hex chars, stable across runs
	unsigned long long hash = 1469598103934665603ULL;
	for (char ch : canonical_path)
	{
		hash ^= static_cast<unsigned char>(ch);
		hash *= 1099511628211ULL;
	}
	char out[17] = {};
	std::snprintf(out, sizeof(out), "%016llx", hash);
	return out;
}

Registry::Registry(std::string path, std::size_t max_worktrees)
	: m_path(std::move(path))
	, m_max_worktrees(max_worktrees ? max_worktrees : 1)
{
	reload();
}

bool Registry::reload(std::string* error)
{
	FileLock lock{m_path + ".lock"};
	m_entries.clear();

	std::optional<std::string> content = read_file(m_path);
	if (!content)
		return true; // no file yet: empty registry, not an error

	std::optional<json::Value> parsed = json::parse(*content);
	if (!parsed || !parsed->is_object())
	{
		// quarantine the corrupt file so the next save replaces it
		std::string corrupt = m_path + ".corrupt";
		std::rename(m_path.c_str(), corrupt.c_str());
		if (error)
			*error = "registry " + m_path + " was corrupt, moved to " + corrupt;
		return true;
	}

	for (const json::Value& item : parsed->at("worktrees").items())
	{
		RegistryEntry entry;
		entry.id = item.at("id").as_string();
		entry.path = item.at("path").as_string();
		entry.added_at = item.at("addedAt").as_int();
		entry.last_used = item.at("lastUsed").as_int();
		if (entry.path.empty() || entry.id.empty())
			continue;
		if (entry.id != make_id(entry.path))
			entry.id = make_id(entry.path); // self-heal stale ids
		m_entries.push_back(std::move(entry));
	}

	std::sort(m_entries.begin(), m_entries.end(), [](const RegistryEntry& a, const RegistryEntry& b) { return a.path < b.path; });
	if (m_entries.size() > m_max_worktrees)
		m_entries.resize(m_max_worktrees);
	return true;
}

bool Registry::save(std::string* error) const
{
	FileLock lock{m_path + ".lock"};
	if (!lock.ok() && error)
	{
		// the lock is advisory; proceed anyway so a read-only filesystem
		// still lets the daemon serve from the in-memory registry
		*error = "warning: could not lock " + m_path + ".lock";
	}
	return save_locked(error);
}

bool Registry::save_locked(std::string* error) const
{
	json::Value object = json::Value::object();
	object.set("version", json::Value{1});
	json::Value worktrees = json::Value::array();
	for (const RegistryEntry& entry : m_entries)
	{
		json::Value item = json::Value::object();
		item.set("id", json::Value{entry.id});
		item.set("path", json::Value{entry.path});
		item.set("addedAt", json::Value{entry.added_at});
		item.set("lastUsed", json::Value{entry.last_used});
		worktrees.push_back(std::move(item));
	}
	object.set("worktrees", std::move(worktrees));
	return write_file(m_path, object.dump() + "\n", error);
}

void Registry::set_max_worktrees(std::size_t max)
{
	m_max_worktrees = max ? max : 1;
}

const RegistryEntry* Registry::find(const std::string& path) const
{
	auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](const RegistryEntry& e) { return e.path == path; });
	return it == m_entries.end() ? nullptr : &*it;
}

const RegistryEntry* Registry::find_containing(const std::string& path) const
{
	const RegistryEntry* best = nullptr;
	for (const RegistryEntry& entry : m_entries)
	{
		if (!paths::is_inside(entry.path, path))
			continue;
		if (!best || entry.path.size() > best->path.size())
			best = &entry;
	}
	return best;
}

std::pair<RegistryEntry, bool> Registry::add(const std::string& canonical_path, long long now_seconds, std::string* error)
{
	FileLock lock{m_path + ".lock"};
	const long long now = now_seconds > 0 ? now_seconds : static_cast<long long>(::time(nullptr));

	for (RegistryEntry& entry : m_entries)
	{
		if (entry.path == canonical_path)
		{
			entry.last_used = now;
			RegistryEntry copy = entry;
			save_locked(error);
			return {copy, true};
		}
	}

	RegistryEntry entry;
	entry.id = make_id(canonical_path);
	entry.path = canonical_path;
	entry.added_at = now;
	entry.last_used = now;
	m_entries.push_back(entry);

	// LRU eviction: drop the least recently used entries beyond the cap
	if (m_entries.size() > m_max_worktrees)
	{
		std::stable_sort(m_entries.begin(), m_entries.end(), [](const RegistryEntry& a, const RegistryEntry& b) { return a.last_used < b.last_used; });
		std::vector<RegistryEntry> kept{m_entries.end() - static_cast<std::ptrdiff_t>(m_max_worktrees), m_entries.end()};
		std::sort(kept.begin(), kept.end(), [](const RegistryEntry& a, const RegistryEntry& b) { return a.path < b.path; });
		m_entries = std::move(kept);
	}

	save_locked(error);
	return {entry, false};
}

bool Registry::remove(const std::string& canonical_path, std::string* error)
{
	FileLock lock{m_path + ".lock"};
	auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](const RegistryEntry& e) { return e.path == canonical_path; });
	if (it == m_entries.end())
		return false;
	m_entries.erase(it);
	return save_locked(error);
}

void Registry::touch(const std::string& path, long long now_seconds)
{
	const long long now = now_seconds > 0 ? now_seconds : static_cast<long long>(::time(nullptr));
	for (RegistryEntry& entry : m_entries)
	{
		if (entry.path == path)
		{
			entry.last_used = now;
			return;
		}
	}
}

} // namespace tgitcache
