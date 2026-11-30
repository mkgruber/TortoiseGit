// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/autostart.hpp"

#include "tgitcache/client.hpp"
#include "tgitcache/paths.hpp"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <vector>

namespace tgitcache::autostart
{

namespace
{

std::string dirname_of(const std::string& path)
{
	const std::string::size_type slash = path.find_last_of('/');
	if (slash == std::string::npos)
		return ".";
	if (slash == 0)
		return "/";
	return path.substr(0, slash);
}

std::string executable_of(const std::string& dir, const std::string& name)
{
	const std::string candidate = dir + "/" + name;
	struct stat st{};
	if (::stat(candidate.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(candidate.c_str(), X_OK) == 0)
		return candidate;
	return std::string{};
}

} // namespace

std::string locate_daemon_binary()
{
	// explicit override first
	if (const char* override_path = std::getenv("TGITCACHE_DAEMON_PATH"))
	{
		if (*override_path)
			return override_path;
	}

	// next to the current executable (the usual case: same build bin dir)
	char self[4096] = {};
	const ssize_t len = ::readlink("/proc/self/exe", self, sizeof(self) - 1);
	if (len > 0)
	{
		self[len] = '\0';
		const std::string beside = executable_of(dirname_of(self), "tgitcached");
		if (!beside.empty())
			return beside;
	}

	// PATH lookup
	const char* path_env = std::getenv("PATH");
	if (path_env && *path_env)
	{
		std::string dirs{path_env};
		std::string::size_type start = 0;
		while (start <= dirs.size())
		{
			std::string::size_type colon = dirs.find(':', start);
			const std::string dir = dirs.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
			if (!dir.empty())
			{
				const std::string candidate = executable_of(dir, "tgitcached");
				if (!candidate.empty())
					return candidate;
			}
			if (colon == std::string::npos)
				break;
			start = colon + 1;
		}
	}
	return std::string{};
}

namespace
{

/// Detached spawn: fork → child: setsid + fork → grandchild execs the
/// daemon with stdio redirected to the log. The intermediate child exits
/// immediately, so the CLI's waitpid() reaps it and the grandchild is
/// parented by init.
bool spawn_detached_daemon(const std::string& binary, const std::string& socket_path, const std::string& registry_path, const std::string& log_path)
{
	const pid_t child = ::fork();
	if (child < 0)
		return false;
	if (child > 0)
	{
		int status = 0;
		::waitpid(child, &status, 0);
		return true;
	}

	// child: new session, then fork again so the daemon can never take
	// the CLI's terminal with it (or hold it open)
	if (::setsid() < 0)
		::_exit(127);
	const pid_t grandchild = ::fork();
	if (grandchild < 0)
		::_exit(127);
	if (grandchild > 0)
		::_exit(0);

	// grandchild: redirect stdio, then exec
	std::string effective_log = log_path.empty() ? paths::default_log_path() : log_path;
	if (effective_log == "-")
		effective_log.clear();
	if (!effective_log.empty())
		paths::ensure_parent_dirs(effective_log);
	int null_fd = ::open("/dev/null", O_RDWR);
	int log_fd = effective_log.empty() ? null_fd : ::open(effective_log.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);
	if (log_fd < 0)
		log_fd = null_fd;
	if (null_fd >= 0)
		::dup2(null_fd, 0);
	::dup2(log_fd, 1);
	::dup2(log_fd, 2);
	if (null_fd >= 0 && null_fd > 2)
		::close(null_fd);
	if (log_fd >= 0 && log_fd > 2)
		::close(log_fd);

	const char* argv[16] = {};
	std::vector<std::string> storage;
	storage.push_back("tgitcached");
	storage.push_back("--socket");
	storage.push_back(socket_path);
	if (!registry_path.empty())
	{
		storage.push_back("--registry");
		storage.push_back(registry_path);
	}
	if (!effective_log.empty())
	{
		storage.push_back("--log");
		storage.push_back(effective_log);
	}
	for (std::size_t i = 0; i < storage.size() && i < 15; ++i)
		argv[i] = storage[i].c_str();
	argv[storage.size()] = nullptr;

	::execv(binary.c_str(), const_cast<char**>(argv));
	::_exit(127); // exec failed
}

} // namespace

tgitcore::Result<void> ensure_daemon(const std::string& socket_path, const std::string& registry_path, const std::string& log_path, long timeout_ms)
{
	if (client::daemon_running(socket_path))
		return {};

	const std::string binary = locate_daemon_binary();
	if (binary.empty())
		return tgitcore::Error::notFound("cannot auto-start tgitcached: binary not found (set TGITCACHE_DAEMON_PATH)");

	if (!paths::ensure_parent_dirs(socket_path))
		return tgitcore::Error::io("cannot create socket directory for " + socket_path);

	if (!spawn_detached_daemon(binary, socket_path, registry_path, log_path))
		return tgitcore::Error::io("failed to spawn tgitcached");

	// wait for the socket to accept (the daemon may be slower to start
	// than the fork chain returns)
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{timeout_ms};
	while (std::chrono::steady_clock::now() < deadline)
	{
		if (client::daemon_running(socket_path))
			return {};
		::usleep(20000);
	}
	return tgitcore::Error::io("tgitcached did not become ready on " + socket_path + " within " + std::to_string(timeout_ms) + " ms");
}

} // namespace tgitcache::autostart
