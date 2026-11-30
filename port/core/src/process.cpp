// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Process runner implementation (POSIX: fork/execvp with pipes and poll).

#include "tgitcore/process.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace tgitcore
{

std::string git_binary_name()
{
	if (const char* override_binary = std::getenv("TGIT_GIT_BINARY"))
		if (*override_binary)
			return override_binary;
	return "git";
}

namespace
{

std::string errno_message(int err)
{
	const char* text = std::strerror(err);
	return text ? text : std::string("errno ") + std::to_string(err);
}

} // namespace

ProcessResult run_process(const std::string& exe, const std::vector<std::string>& args, const std::string& cwd)
{
	ProcessResult result;
	result.args = args;

	int out_pipe[2];
	int err_pipe[2];
	if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0)
	{
		result.err = "tgitcore: cannot create pipe: " + errno_message(errno);
		return result;
	}

	std::vector<char*> argv;
	argv.reserve(args.size() + 2);
	argv.push_back(const_cast<char*>(exe.c_str()));
	for (const auto& arg : args)
		argv.push_back(const_cast<char*>(arg.c_str()));
	argv.push_back(nullptr);

	const pid_t pid = fork();
	if (pid < 0)
	{
		result.err = "tgitcore: fork failed: " + errno_message(errno);
		for (int fd : {out_pipe[0], out_pipe[1], err_pipe[0], err_pipe[1]})
			close(fd);
		return result;
	}

	if (pid == 0)
	{
		// child
		for (int fd : {out_pipe[0], err_pipe[0]})
			close(fd);
		if (dup2(out_pipe[1], STDOUT_FILENO) < 0 || dup2(err_pipe[1], STDERR_FILENO) < 0)
			_exit(126);
		if (out_pipe[1] != STDOUT_FILENO)
			close(out_pipe[1]);
		if (err_pipe[1] != STDERR_FILENO)
			close(err_pipe[1]);
		if (!cwd.empty() && chdir(cwd.c_str()) != 0)
			_exit(126);
		execvp(argv[0], argv.data());
		_exit(errno == ENOENT ? 127 : 126);
	}

	// parent
	close(out_pipe[1]);
	close(err_pipe[1]);

	bool out_open = true;
	bool err_open = true;
	pollfd fds[2];
	while (out_open || err_open)
	{
		int fd_count = 0;
		int out_index = -1;
		int err_index = -1;
		if (out_open)
		{
			out_index = fd_count;
			fds[fd_count++] = {out_pipe[0], POLLIN, 0};
		}
		if (err_open)
		{
			err_index = fd_count;
			fds[fd_count++] = {err_pipe[0], POLLIN, 0};
		}

		int ready = poll(fds, static_cast<nfds_t>(fd_count), -1);
		if (ready < 0)
		{
			if (errno == EINTR)
				continue;
			break;
		}

		char buffer[8192];
		auto drain = [&](int fd, std::string& target)
		{
			ssize_t got = read(fd, buffer, sizeof(buffer));
			if (got > 0)
				target.append(buffer, static_cast<std::size_t>(got));
			else
				close(fd); // EOF (got == 0) or error (got < 0): both end the stream
			return got > 0;
		};

		if (out_index >= 0 && (fds[out_index].revents & (POLLIN | POLLHUP)))
			if (!drain(out_pipe[0], result.out))
				out_open = false;
		if (err_index >= 0 && (fds[err_index].revents & (POLLIN | POLLHUP)))
			if (!drain(err_pipe[0], result.err))
				err_open = false;
	}
	close(out_pipe[0]);
	close(err_pipe[0]);

	int status = 0;
	while (waitpid(pid, &status, 0) < 0)
	{
		if (errno != EINTR)
			break;
	}
	if (WIFEXITED(status))
		result.exit_code = WEXITSTATUS(status);
	else if (WIFSIGNALED(status))
		result.exit_code = 128 + WTERMSIG(status);
	return result;
}

ProcessResult run_git(const std::string& dir, const std::vector<std::string>& args)
{
	std::vector<std::string> all_args;
	all_args.reserve(args.size() + 1);
	all_args.push_back("-c");
	all_args.push_back("core.quotePath=false");
	all_args.insert(all_args.end(), args.begin(), args.end());
	return run_process(git_binary_name(), all_args, dir);
}

} // namespace tgitcore
