// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/paths.hpp"

#include <cerrno>
#include <climits>
#include <cstring>
#include <cstdlib>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace tgitcache::paths
{

namespace
{

std::string env_or(const char* name, const std::string& fallback)
{
	const char* value = std::getenv(name);
	return (value && *value) ? std::string{value} : fallback;
}

std::string home_dir()
{
	const char* home = std::getenv("HOME");
	return (home && *home) ? std::string{home} : std::string{"/"};
}

} // namespace

std::string canonicalize(const std::string& path)
{
	std::string start = strip_trailing_slash(path.empty() ? std::string{"."} : path);

	char resolved[PATH_MAX] = {};
	if (realpath(start.c_str(), resolved) != nullptr)
		return resolved;

	// The full path does not exist: resolve the deepest existing ancestor
	// and append the remaining components verbatim.
	std::string::size_type cut = std::string::npos;
	std::string candidate = start;
	std::string resolved_candidate;
	while (!candidate.empty() && candidate != "/")
	{
		std::string::size_type slash = candidate.find_last_of('/');
		candidate = slash == std::string::npos ? std::string{} : candidate.substr(0, slash);
		if (candidate.empty())
			candidate = ".";
		if (realpath(candidate.c_str(), resolved) != nullptr)
		{
			resolved_candidate = resolved;
			cut = start.size();
			break;
		}
		if (candidate == ".")
			break; // nothing below cwd exists either
	}

	std::string prefix = resolved_candidate;
	std::string rest = (cut == std::string::npos) ? start : start.substr(candidate.size());
	while (!rest.empty() && rest.front() == '/')
		rest.erase(rest.begin());
	while (rest.size() >= 2 && rest[0] == '.' && rest[1] == '/')
		rest.erase(0, 2);
	if (rest == ".")
		rest.clear();

	std::string out = prefix;
	if (out.empty())
		return rest.empty() ? std::string{"/"} : rest; // nothing existed at all
	if (!rest.empty())
	{
		if (out.back() != '/')
			out += '/';
		out += rest;
	}
	return out;
}

std::string strip_trailing_slash(const std::string& path)
{
	if (path.size() > 1 && path.back() == '/')
		return path.substr(0, path.size() - 1);
	return path;
}

bool is_inside(const std::string& root, const std::string& path)
{
	if (root.empty() || path.empty())
		return false;
	if (path == root || path.rfind(root + "/", 0) == 0)
		return true;
	return false;
}

std::string runtime_dir()
{
	std::string xdg = env_or("XDG_RUNTIME_DIR", "");
	if (!xdg.empty())
		return strip_trailing_slash(xdg);
	return "/tmp/tgitcache-" + std::to_string(static_cast<long>(getuid()));
}

std::string state_dir()
{
	std::string xdg = env_or("XDG_STATE_HOME", "");
	if (!xdg.empty())
		return strip_trailing_slash(xdg);
	return strip_trailing_slash(home_dir()) + "/.local/state";
}

std::string default_socket_path()
{
	return runtime_dir() + "/tgitcache/daemon.sock";
}

std::string default_registry_path()
{
	return state_dir() + "/tgitcache/registry.json";
}

std::string default_log_path()
{
	return state_dir() + "/tgitcache/daemon.log";
}

bool ensure_parent_dirs(const std::string& file_path, std::string* error)
{
	std::string::size_type slash = file_path.find_last_of('/');
	if (slash == std::string::npos || slash == 0)
		return true;
	std::string parent = file_path.substr(0, slash);
	if (::mkdir(parent.c_str(), 0755) == 0)
		return true;
	if (errno == EEXIST)
		return true;
	// create parents recursively
	std::string::size_type pos = 1;
	while (pos < parent.size())
	{
		std::string::size_type next = parent.find('/', pos);
		if (next == std::string::npos)
			next = parent.size();
		std::string part = parent.substr(0, next);
		if (!part.empty() && ::mkdir(part.c_str(), 0755) != 0 && errno != EEXIST)
		{
			if (error)
				*error = "cannot create directory " + part + ": " + std::string{strerror(errno)};
			return false;
		}
		pos = next + 1;
	}
	struct stat st{};
	if (::stat(parent.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
	{
		if (error)
			*error = "not a directory: " + parent;
		return false;
	}
	return true;
}

} // namespace tgitcache::paths
