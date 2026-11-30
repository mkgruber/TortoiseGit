// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// The persistent worktree registry: a small JSON file under XDG_STATE_HOME
// (default ~/.local/state/tgitcache/registry.json) that lists the
// worktrees the daemon watches. It survives daemon restarts — after a
// crash or reboot the next query auto-starts the daemon and it resumes
// watching exactly what was registered before.
//
// Concurrency: every read-modify-write cycle takes an exclusive flock on
// "<path>.lock", so CLI and daemon never interleave writes (both sides
// use this class; today only the daemon writes, the CLI reads for
// offline `list`).
//
// Bounded memory: the registry itself is capped (max_worktrees, LRU by
// last_used); entries beyond the cap are evicted oldest-first. Removing
// an entry frees the daemon-side watcher and snapshot for that worktree.

#pragma once

#include "tgitcache/protocol.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tgitcache
{

/// One registry entry (fields match the protocol WorktreeInfo).
struct RegistryEntry
{
	std::string id; ///< stable short hash of the canonical root path
	std::string path; ///< canonical worktree root (no trailing slash)
	long long added_at = 0; ///< wall clock seconds
	long long last_used = 0; ///< wall clock seconds; LRU order
};

/// In-memory image of the registry file with load/save + locking.
/// Methods that mutate call save() internally (write-through).
class Registry
{
public:
	/// Loads the registry from `path` (a missing or corrupt file yields an
	/// empty registry — corrupt files are quarantined by renaming them to
	/// <path>.corrupt, so a broken state never wedges the daemon).
	explicit Registry(std::string path, std::size_t max_worktrees = 128);

	/// Reloads from disk (loses unsaved state; there is none — write-through).
	bool reload(std::string* error = nullptr);

	bool save(std::string* error = nullptr) const;

	const std::vector<RegistryEntry>& entries() const { return m_entries; }
	std::size_t max_worktrees() const { return m_max_worktrees; }
	void set_max_worktrees(std::size_t max);

	/// Finds the entry whose root is `path` exactly.
	const RegistryEntry* find(const std::string& path) const;

	/// Finds the entry with the longest root that still contains `path`
	/// (path == root counts). Null when no registered root matches.
	const RegistryEntry* find_containing(const std::string& path) const;

	/// Adds or refreshes an entry. Updates last_used, evicts LRU overflow.
	/// `now_seconds` (0 = current wall clock) makes the LRU order
	/// testable. Returns the entry and whether it already existed.
	std::pair<RegistryEntry, bool> add(const std::string& canonical_path, long long now_seconds = 0, std::string* error = nullptr);

	/// Removes the entry for `canonical_path`; false when absent.
	bool remove(const std::string& canonical_path, std::string* error = nullptr);

	/// Bumps last_used for `path` (no-op when absent; persists lazily —
	/// callers persist via save() at their own cadence).
	void touch(const std::string& path, long long now_seconds = 0);

	/// Generates the stable id for a canonical path (16 hex chars,
	/// FNV-1a 64 over the path — no dependency on git object ids).
	static std::string make_id(const std::string& canonical_path);

private:
	/// Serializes without taking the registry lock (caller holds it).
	bool save_locked(std::string* error = nullptr) const;

	std::string m_path;
	std::size_t m_max_worktrees;
	std::vector<RegistryEntry> m_entries;
};

} // namespace tgitcache
