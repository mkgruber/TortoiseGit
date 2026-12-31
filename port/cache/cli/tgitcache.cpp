// TortoiseGit cross-platform port — status cache CLI (tgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// The binding query interface of the status cache (ROADMAP-PHASE2.md §5.2):
//
//   tgitcache status <path>
//
// prints the same porcelain-v2-equivalent JSON as `tgit status
// --porcelain` (one object per line, identical keys), answered from the
// cache; the daemon is started on demand when nobody is listening.
//
// Exit codes: 0 ok, 1 not a worktree / error, 2 usage error.
// Consumers (Wave B overlay icons) rely only on this CLI shape.

#include "tgitcache/autostart.hpp"
#include "tgitcache/client.hpp"
#include "tgitcache/json.hpp"
#include "tgitcache/paths.hpp"
#include "tgitcache/protocol.hpp"
#include "tgitcache/registry.hpp"
#include "tgitcache/status_format.hpp"

#include "tgitcore/error.hpp"

#include <signal.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace tgitcache;

#ifndef TGITCACHE_VERSION
#define TGITCACHE_VERSION "0.1.0"
#endif

namespace
{

int usage()
{
	std::cout
		<< "tgitcache - TortoiseGit status cache client (" << TGITCACHE_VERSION << ")\n"
		<< "\n"
		<< "Usage: tgitcache <command> [options] [path]\n"
		<< "\n"
		<< "Commands:\n"
		<< "  status <path>        cached worktree status as porcelain JSON (contract 5.2)\n"
		<< "  register <path>       register a worktree with the cache daemon (starts watching)\n"
		<< "  unregister <path>     stop watching a worktree and forget its state\n"
		<< "  list [--porcelain]   registered worktrees (reads the registry; works offline)\n"
		<< "  stop                 stop the running daemon and wait for it to exit\n"
		<< "\n"
		<< "Options:\n"
		<< "  --socket <path>      daemon socket (default: $XDG_RUNTIME_DIR/tgitcache/daemon.sock)\n"
		<< "  --registry <path>    registry file (default: $XDG_STATE_HOME/tgitcache/registry.json)\n"
		<< "  --start-timeout-ms <n>  how long to wait for an auto-started daemon (default: 5000)\n"
		<< "  --porcelain          machine-readable JSON for `list`\n"
		<< "  --help, -h           this help\n"
		<< "  --version, -v        print the version\n"
		<< "\n"
		<< "Exit codes: 0 success, 1 not a worktree / error, 2 usage error.\n";
	return 2;
}

int fail(const std::string& message)
{
	std::cerr << "tgitcache: error: " << message << std::endl;
	return 1;
}

bool process_is_running(pid_t pid)
{
	if (::kill(pid, 0) != 0)
		return errno == EPERM;

	std::ifstream stat{"/proc/" + std::to_string(static_cast<long long>(pid)) + "/stat"};
	std::string line;
	if (std::getline(stat, line))
	{
		const std::string::size_type end = line.rfind(") ");
		if (end != std::string::npos && end + 2 < line.size() && (line[end + 2] == 'Z' || line[end + 2] == 'X'))
			return false;
	}
	return true;
}

struct Options
{
	std::string socket_path;
	std::string registry_path;
	bool porcelain = false;
	long start_timeout_ms = 5000;
};

/// status / register / unregister share the daemon round-trip.
int run_via_daemon(const Options& options, protocol::Request::Op op, const std::string& path, bool autostart)
{
	const std::string socket = options.socket_path.empty() ? paths::default_socket_path() : options.socket_path;
	const std::string registry = options.registry_path.empty() ? paths::default_registry_path() : options.registry_path;

	protocol::Request request;
	request.op = op;
	request.path = path;

	if (autostart)
	{
		tgitcore::Result<void> started = autostart::ensure_daemon(socket, registry, std::string{}, options.start_timeout_ms);
		if (!started)
			return fail(started.error().message);
	}

	tgitcore::Result<protocol::Response> response = client::send_request(socket, request, 2000);
	if (!response)
		return fail(response.error().message);

	if (!response.value().ok)
	{
		std::cerr << "tgitcache: " << response.value().error << std::endl;
		return 1;
	}

	switch (op)
	{
		case protocol::Request::Op::Status:
		{
			// The contract output: identical in shape to `tgit status --porcelain`.
			std::cout << status_format::render_array(protocol::to_core_entries(response.value().entries));
			return 0;
		}
		case protocol::Request::Op::Register:
		{
			std::cout << (response.value().already ? "already registered: " : "registered: ") << response.value().root << "\n";
			return 0;
		}
		case protocol::Request::Op::Unregister:
		{
			std::cout << "unregistered: " << response.value().root << "\n";
			return 0;
		}
		default:
			break;
	}
	return 0;
}

std::string json_quote(const std::string& text)
{
	return tgitcache::json::quote(text);
}

int cmd_list(const Options& options)
{
	const std::string registry_path = options.registry_path.empty() ? paths::default_registry_path() : options.registry_path;
	tgitcache::Registry registry{registry_path};
	std::string error;
	registry.reload(&error);
	if (!error.empty())
		std::cerr << "tgitcache: warning: " << error << "\n";

	if (options.porcelain)
	{
		// tgit-style array: one object per line
		std::string out = "[";
		bool any = false;
		for (const tgitcache::RegistryEntry& entry : registry.entries())
		{
			any = true;
			out += "\n  {\"id\":\"" + entry.id + "\",\"path\":" + json_quote(entry.path)
				+ ",\"addedAt\":" + std::to_string(entry.added_at)
				+ ",\"lastUsed\":" + std::to_string(entry.last_used) + "},";
		}
		if (any)
			out.back() = '\n';
		out += "]\n";
		std::cout << out;
		return 0;
	}

	if (registry.entries().empty())
	{
		std::cout << "no registered worktrees\n";
		return 0;
	}
	std::cout << "ID               PATH\n";
	for (const tgitcache::RegistryEntry& entry : registry.entries())
		std::cout << entry.id << "  " << entry.path << "\n";
	return 0;
}

int cmd_stop(const Options& options)
{
	const std::string socket = options.socket_path.empty() ? paths::default_socket_path() : options.socket_path;
	if (!client::daemon_running(socket))
	{
		std::cout << "tgitcache: daemon not running\n";
		return 0; // idempotent: nothing to stop is not an error
	}

	protocol::Request request;
	request.op = protocol::Request::Op::Stop;
	tgitcore::Result<protocol::Response> response = client::send_request(socket, request, 2000);
	if (!response)
		return fail(response.error().message);
	if (!response.value().ok)
		return fail(response.value().error);

	const pid_t pid = static_cast<pid_t>(response.value().pid);
	if (response.value().pid <= 0 || static_cast<long long>(pid) != response.value().pid)
		return fail("daemon returned an invalid pid");

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{5000};
	while (process_is_running(pid))
	{
		if (std::chrono::steady_clock::now() >= deadline)
			return fail("tgitcached (pid " + std::to_string(response.value().pid) + ") did not exit within 5000 ms");
		::usleep(10000);
	}

	std::cout << "stopped tgitcached (pid " << response.value().pid << ")\n";
	return 0;
}

} // namespace

int main(int argc, char** argv)
{
	std::vector<std::string> args{argv + 1, argv + argc};
	Options options;

	// extract global options anywhere in the argument list
	std::vector<std::string> positional;
	for (std::size_t i = 0; i < args.size(); ++i)
	{
		const std::string& arg = args[i];
		const auto value = [&]() -> std::string
		{
			if (i + 1 >= args.size())
			{
				std::cerr << "tgitcache: usage error: " << arg << " requires a value\n";
				std::exit(2);
			}
			return args[++i];
		};

		if (arg == "--help" || arg == "-h")
		{
			usage();
			return 0;
		}
		if (arg == "--version" || arg == "-v")
		{
			std::cout << "tgitcache " << TGITCACHE_VERSION << "\n";
			return 0;
		}
		if (arg == "--socket")
			options.socket_path = value();
		else if (arg == "--registry")
			options.registry_path = value();
		else if (arg == "--porcelain")
			options.porcelain = true;
		else if (arg == "--start-timeout-ms")
		{
			const std::string raw = value();
			char* end = nullptr;
			const long parsed = std::strtol(raw.c_str(), &end, 10);
			if (end == raw.c_str() || (end && *end) || parsed < 0)
			{
				std::cerr << "tgitcache: usage error: invalid --start-timeout-ms value\n";
				return 2;
			}
			options.start_timeout_ms = parsed;
		}
		else if (!arg.empty() && arg[0] == '-')
		{
			std::cerr << "tgitcache: usage error: unknown option '" << arg << "'\nRun 'tgitcache --help' for usage.\n";
			return 2;
		}
		else
		{
			positional.push_back(arg);
		}
	}

	if (positional.empty())
	{
		std::cerr << "tgitcache: usage error: no command given\n";
		return usage();
	}

	const std::string command = positional.front();
	const bool have_path = positional.size() > 1;
	const std::string path = have_path ? positional[1] : std::string{};

	if (command == "status")
	{
		if (positional.size() != 2)
		{
			std::cerr << "tgitcache: usage error: status requires exactly one path\n";
			return 2;
		}
		return run_via_daemon(options, protocol::Request::Op::Status, path, /*autostart=*/true);
	}
	if (command == "register" || command == "unregister")
	{
		if (positional.size() != 2)
		{
			std::cerr << "tgitcache: usage error: " << command << " requires exactly one path\n";
			return 2;
		}
		return run_via_daemon(options, command == "register" ? protocol::Request::Op::Register : protocol::Request::Op::Unregister, path, /*autostart=*/true);
	}
	if (command == "list")
	{
		if (positional.size() != 1)
		{
			std::cerr << "tgitcache: usage error: list takes no path\n";
			return 2;
		}
		return cmd_list(options);
	}
	if (command == "stop")
	{
		if (positional.size() != 1)
		{
			std::cerr << "tgitcache: usage error: stop takes no path\n";
			return 2;
		}
		return cmd_stop(options);
	}

	std::cerr << "tgitcache: usage error: unknown command '" << command << "'\nRun 'tgitcache --help' for usage.\n";
	return 2;
}
