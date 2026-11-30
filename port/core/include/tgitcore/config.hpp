// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Git configuration access (libgit2 config backend).
//
// Reads go through a config snapshot of all levels (system → global →
// repo), so values are resolved exactly like git resolves them. Writes
// are made against a specific file: the repository config or the global
// config (~/.gitconfig), never the system config.

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <optional>
#include <string>

namespace tgitcore
{

enum class ConfigLevel
{
	Repository, ///< .git/config of the opened repository
	Global, ///< user's global config (~/.gitconfig)
};

/// Resolves a config value across all levels (repo wins).
/// Returns nullopt when the key is not set anywhere.
Result<std::optional<std::string>> get_config(const Repository& repository, const std::string& name);

/// Reads a config value from the global level only. Repository optional
/// (pass an invalid Repository to read without a repo context).
Result<std::optional<std::string>> get_global_config(const std::string& name);

/// Writes a config value. Creates the config file if needed.
Result<void> set_config(const Repository& repository, const std::string& name, const std::string& value, ConfigLevel level);

/// Removes a config key. NotFound error when the key is not present.
Result<void> unset_config(const Repository& repository, const std::string& name, ConfigLevel level);

/// Returns the file path the Global level refers to (~/.gitconfig).
std::string global_config_path();

/// Validates a config key name ("section.key" or "section.subsection.key"
/// with a non-empty final key, no leading/trailing whitespace).
/// Used by set/unset; exposed for tests.
bool valid_config_name(const std::string& name);

} // namespace tgitcore
