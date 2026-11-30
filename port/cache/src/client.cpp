// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)

#include "tgitcache/client.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace tgitcache::client
{

namespace
{

/// Connects to the unix socket (non-blocking connect with deadline).
int connect_once(const std::string& socket_path)
{
	struct sockaddr_un address{};
	address.sun_family = AF_UNIX;
	if (socket_path.size() >= sizeof(address.sun_path))
	{
		errno = ENAMETOOLONG;
		return -1;
	}
	std::strncpy(address.sun_path, socket_path.c_str(), sizeof(address.sun_path) - 1);

	const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -1;
	if (::connect(fd, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0)
	{
		::close(fd);
		return -1;
	}
	return fd;
}

int connect_with_retry(const std::string& socket_path, long connect_timeout_ms)
{
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{connect_timeout_ms};
	for (;;)
	{
		const int fd = connect_once(socket_path);
		if (fd >= 0)
			return fd;
		if (std::chrono::steady_clock::now() >= deadline)
			return -1;
		::usleep(20000); // 20 ms between attempts
	}
}

} // namespace

bool daemon_running(const std::string& socket_path)
{
	const int fd = connect_once(socket_path);
	if (fd < 0)
		return false;
	::close(fd);
	return true;
}

tgitcore::Result<protocol::Response> send_request(const std::string& socket_path, const protocol::Request& request, long connect_timeout_ms)
{
	const int fd = connect_with_retry(socket_path, connect_timeout_ms);
	if (fd < 0)
		return tgitcore::Error::io("cannot connect to tgitcached at " + socket_path + ": " + std::string{std::strerror(errno)}, errno);

	struct timeval tv{};
	tv.tv_sec = 30;
	::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

	const std::string line = protocol::encode_request(request) + "\n";
	std::size_t sent = 0;
	while (sent < line.size())
	{
		const ssize_t n = ::send(fd, line.data() + sent, line.size() - sent, MSG_NOSIGNAL);
		if (n <= 0)
		{
			::close(fd);
			return tgitcore::Error::io("send to tgitcached failed: " + std::string{std::strerror(errno)}, errno);
		}
		sent += static_cast<std::size_t>(n);
	}

	std::string response_line;
	char buffer[4096];
	while (true)
	{
		const ssize_t got = ::recv(fd, buffer, sizeof(buffer), 0);
		if (got <= 0)
			break;
		response_line.append(buffer, static_cast<std::size_t>(got));
		const std::string::size_type newline = response_line.find('\n');
		if (newline != std::string::npos)
		{
			response_line.resize(newline);
			break;
		}
		if (response_line.size() > 16 * 1024 * 1024)
			break;
	}
	::shutdown(fd, SHUT_RDWR);
	::close(fd);

	if (response_line.empty())
		return tgitcore::Error::io("tgitcached closed the connection without a response");

	std::optional<protocol::Response> response = protocol::decode_response(response_line);
	if (!response)
		return tgitcore::Error::io("malformed response from tgitcached");
	return std::move(*response);
}

} // namespace tgitcache::client
