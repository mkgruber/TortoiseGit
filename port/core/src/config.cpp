// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Config access: reads through libgit2 config snapshots (all levels,
// resolution like git), writes against the repo config file or the global
// config file.

#include "tgitcore/config.hpp"

#include "libgit2.hpp"
#include "utils.hpp"

#include <cstdlib>
#include <fstream>
#include <sys/stat.h>

namespace tgitcore
{

namespace
{

bool file_exists(const std::string& path)
{
	struct stat st{};
	return stat(path.c_str(), &st) == 0;
}

Result<detail::ConfigPtr> open_config_file(const std::string& path)
{
	// single choke point for get/set/unset on both levels: config access
	// may be the FIRST libgit2 use of the process (e.g. `tgit config
	// --global` without a repository), so ensure libgit2 is initialized
	// here — git_config_open_ondisk otherwise fails with "library has
	// not been initialized"
	detail::ensure_libgit2();

	if (!file_exists(path))
	{
		// git_config_open_ondisk needs an existing file; create it empty
		std::ofstream create{path, std::ios::binary};
		if (!create)
			return Error::io("cannot create config file '" + path + "'");
	}

	git_config* config_raw = nullptr;
	const int rc = git_config_open_ondisk(&config_raw, path.c_str());
	if (rc != 0)
		return detail::make_git_error("git_config_open_ondisk(" + path + ")", rc);
	return detail::ConfigPtr{config_raw};
}

} // namespace

std::string global_config_path()
{
	if (const char* env = std::getenv("GIT_CONFIG_GLOBAL"))
		if (*env)
			return env;
	const char* home = std::getenv("HOME");
	if (home && *home)
		return std::string{home} + "/.gitconfig";
	return ".gitconfig";
}

bool valid_config_name(const std::string& name)
{
	if (name.empty())
		return false;
	if (name != detail::trim(name))
		return false;
	const std::size_t last_dot = name.rfind('.');
	if (last_dot == std::string::npos || last_dot == 0 || last_dot == name.size() - 1)
		return false;
	// at most "section.subsection.key" with non-empty parts; subsections
	// may contain dots (git allows a.b.c.key), so only require two parts
	const std::size_t first_dot = name.find('.');
	if (first_dot == 0)
		return false;
	return true;
}

Result<std::optional<std::string>> get_config(const Repository& repository, const std::string& name)
{
	if (!repository.valid())
		return Error::usage("invalid repository");

	git_config* config_raw = nullptr;
	int rc = git_repository_config_snapshot(&config_raw, repository.raw());
	if (rc != 0)
		return detail::make_git_error("git_repository_config_snapshot", rc);
	detail::ConfigPtr config{config_raw};

	const char* value = nullptr;
	rc = git_config_get_string(&value, config.get(), name.c_str());
	if (rc == GIT_ENOTFOUND)
		return std::optional<std::string>{};
	if (rc != 0)
		return detail::make_git_error("git_config_get_string(" + name + ")", rc);
	return std::optional<std::string>{value ? value : ""};
}

Result<std::optional<std::string>> get_global_config(const std::string& name)
{
	Result<detail::ConfigPtr> config = open_config_file(global_config_path());
	if (!config)
		return config.error();

	// reads require a snapshot: git_config_get_string refuses to run on
	// a live config object
	git_config* snapshot_raw = nullptr;
	if (git_config_snapshot(&snapshot_raw, config.value().get()) != 0)
		return detail::make_git_error("git_config_snapshot", -1);
	detail::ConfigPtr snapshot{snapshot_raw};

	const char* value = nullptr;
	const int rc = git_config_get_string(&value, snapshot.get(), name.c_str());
	if (rc == GIT_ENOTFOUND)
		return std::optional<std::string>{};
	if (rc != 0)
		return detail::make_git_error("git_config_get_string(" + name + ")", rc);
	return std::optional<std::string>{value ? value : ""};
}

Result<void> set_config(const Repository& repository, const std::string& name, const std::string& value, ConfigLevel level)
{
	if (!valid_config_name(name))
		return Error::invalidArgument("invalid config key '" + name + "'");

	std::string path;
	if (level == ConfigLevel::Repository)
	{
		if (!repository.valid())
			return Error::usage("invalid repository");
		path = repository.gitdir() + "config";
	}
	else
	{
		path = global_config_path();
	}

	Result<detail::ConfigPtr> config = open_config_file(path);
	if (!config)
		return config.error();

	const int rc = git_config_set_string(config.value().get(), name.c_str(), value.c_str());
	if (rc != 0)
		return detail::make_git_error("git_config_set_string(" + name + ")", rc);
	return {};
}

Result<void> unset_config(const Repository& repository, const std::string& name, ConfigLevel level)
{
	if (!valid_config_name(name))
		return Error::invalidArgument("invalid config key '" + name + "'");

	std::string path;
	if (level == ConfigLevel::Repository)
	{
		if (!repository.valid())
			return Error::usage("invalid repository");
		path = repository.gitdir() + "config";
	}
	else
	{
		path = global_config_path();
	}

	Result<detail::ConfigPtr> config = open_config_file(path);
	if (!config)
		return config.error();

	const int rc = git_config_delete_entry(config.value().get(), name.c_str());
	if (rc == GIT_ENOTFOUND)
		return Error::notFound("config key '" + name + "' is not set", rc);
	if (rc != 0)
		return detail::make_git_error("git_config_delete_entry(" + name + ")", rc);
	return {};
}

} // namespace tgitcore
