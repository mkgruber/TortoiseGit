// TortoiseGit cross-platform port — status cache daemon (tgitcached)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// The TGitCache.exe equivalent as a user-space Linux daemon: watches
// registered worktrees with inotify and serves cached libgit2 status
// snapshots over a unix socket (see README.md for the protocol).
//
// The daemon is normally started on demand by the tgitcache CLI (or by
// the optional systemd user unit, systemd/tgitcached.service) — it always
// runs in the foreground.

#include "tgitcache/daemon.hpp"
#include "tgitcache/paths.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef TGITCACHE_VERSION
#define TGITCACHE_VERSION "0.1.0"
#endif

namespace
{

int usage(FILE* out)
{
	std::fprintf(out,
		"tgitcached - TortoiseGit status cache daemon (%s)\n"
		"\n"
		"Usage: tgitcached [options]\n"
		"\n"
		"Options:\n"
		"  --socket <path>          socket path (default: $XDG_RUNTIME_DIR/tgitcache/daemon.sock)\n"
		"  --registry <path>        worktree registry file (default: $XDG_STATE_HOME/tgitcache/registry.json)\n"
		"  --log <path|->           log file, '-' for stderr (default: $XDG_STATE_HOME/tgitcache/daemon.log)\n"
		"  --debounce-ms <n>        coalesce file events for <n> ms before a refresh (default: 150)\n"
		"  --max-wait-ms <n>        burst cap: refresh at the latest n ms after the first event (default: 2000)\n"
		"  --max-staleness-ms <n>   serve snapshots younger than n ms; older ones trigger an on-demand refresh (default: 30000)\n"
		"  --poll-fallback-ms <n>   rescan period when inotify is unavailable (default: 2000)\n"
		"  --max-worktrees <n>      registry LRU cap (default: 128)\n"
		"  --max-snapshots <n>      resident snapshot LRU cap (default: 16)\n"
		"  --max-watches <n>        inotify directory watch budget per worktree (default: 10000)\n"
		"  --no-inotify             never use inotify; poll all worktrees\n"
		"  --version                print the version\n"
		"  --help, -h               this help\n",
		TGITCACHE_VERSION);
	return 2;
}

bool parse_long(const char* text, long& out)
{
	char* end = nullptr;
	errno = 0;
	const long value = std::strtol(text, &end, 10);
	if (errno != 0 || end == text || (end && *end != '\0'))
		return false;
	out = value;
	return true;
}

} // namespace

int main(int argc, char** argv)
{
	tgitcache::CacheDaemon::Config config;
	config.version = TGITCACHE_VERSION;

	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		const auto next = [&](const char* what) -> std::string
		{
			if (i + 1 >= argc)
			{
				std::fprintf(stderr, "tgitcached: %s requires a value\n", what);
				std::exit(2);
			}
			return argv[++i];
		};

		if (arg == "--help" || arg == "-h")
			return usage(stdout);
		if (arg == "--version")
		{
			std::printf("tgitcached %s\n", TGITCACHE_VERSION);
			return 0;
		}
		if (arg == "--socket")
			config.socket_path = next("--socket");
		else if (arg == "--registry")
			config.registry_path = next("--registry");
		else if (arg == "--log")
			config.log_path = next("--log");
		else if (arg == "--no-inotify")
			config.use_inotify = false;
		else if (arg == "--max-worktrees" || arg == "--max-snapshots" || arg == "--max-watches")
		{
			long value = 0;
			if (!parse_long(next(arg.c_str()).c_str(), value) || value < 1 || static_cast<unsigned long>(value) > 1000000UL)
			{
				std::fprintf(stderr, "tgitcached: invalid value for %s\n", arg.c_str());
				return 2;
			}
			if (arg == "--max-worktrees")
				config.max_worktrees = static_cast<std::size_t>(value);
			else if (arg == "--max-snapshots")
				config.max_snapshots = static_cast<std::size_t>(value);
			else
				config.max_watches = static_cast<std::size_t>(value);
		}
		else if (arg == "--debounce-ms" || arg == "--max-wait-ms" || arg == "--max-staleness-ms" || arg == "--poll-fallback-ms")
		{
			long value = 0;
			if (!parse_long(next(arg.c_str()).c_str(), value) || value < 0)
			{
				std::fprintf(stderr, "tgitcached: invalid value for %s\n", arg.c_str());
				return 2;
			}
			if (arg == "--debounce-ms")
				config.debounce_ms = value;
			else if (arg == "--max-wait-ms")
				config.max_wait_ms = value;
			else if (arg == "--max-staleness-ms")
				config.max_staleness_ms = value;
			else
				config.poll_fallback_ms = value;
		}
		else
		{
			std::fprintf(stderr, "tgitcached: unknown option '%s'\nRun 'tgitcached --help' for usage.\n", arg.c_str());
			return 2;
		}
	}

	tgitcache::CacheDaemon daemon{config};
	std::string error;
	if (!daemon.bind(&error))
	{
		std::fprintf(stderr, "tgitcached: %s\n", error.c_str());
		return 1;
	}
	return daemon.run();
}
