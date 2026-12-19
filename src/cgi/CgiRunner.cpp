#include "CgiRunner.hpp"

#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

#include "FdLimits.hpp"

static void closePipe(const int fds[2])
{
	close(fds[0]);
	close(fds[1]);
}

// std::exit, not _exit: _exit is not on the subject's list. std::exit does not
// destroy the server's local objects (no stack unwinding); startCgi flushed
// std::cout and std::cerr before fork(), so nothing is printed twice.
[[noreturn]] static void runChild(int stdinFd, int stdoutFd,
	const std::string &dir, char *const argv[], char *const envp[])
{
	if (dup2(stdinFd, STDIN_FILENO) == -1 || dup2(stdoutFd, STDOUT_FILENO) == -1)
		std::exit(1);
	// Every other fd the server opened is below MAX_FDS (FdLimits.hpp), so this
	// closes all of them: both original pipe ends, listening sockets, clients, other CGIs.
	for (int fd = 3; fd < MAX_FDS; ++fd)
		close(fd);
	// Only the child changes folder: the server keeps its own working directory.
	if (!dir.empty() && chdir(dir.c_str()) == -1)
		std::exit(1);
	execve(argv[0], argv, envp);
	std::exit(1);
}

bool startCgi(CgiProcess &cgi, const std::string &interpreter,
	const std::string &script, char *const envp[])
{
	// All strings are built before pipe(): if an allocation throws here, there
	// are no raw fds yet to leak.
	// "cgi-bin/sub/x.py" -> dir "cgi-bin/sub", name "x.py"; "/x.py" -> dir "/";
	// "x.py" -> no dir, the child stays in the current folder.
	const std::string::size_type slash = script.rfind('/');
	std::string dir;
	std::string name = script;
	if (slash != std::string::npos)
	{
		dir = (slash == 0) ? "/" : script.substr(0, slash);
		name = script.substr(slash + 1);
	}

	// execve() takes char *const[] for historical reasons; it does not modify
	// the strings.
	char *argv[] = {const_cast<char *>(interpreter.c_str()),
		const_cast<char *>(name.c_str()), nullptr};

	int toChild[2];
	int fromChild[2];

	if (pipe(toChild) == -1)
		return false;
	if (pipe(fromChild) == -1)
	{
		closePipe(toChild);
		return false;
	}
	// O_NONBLOCK is set before fork(), so a failure here has no child to clean up.
	if (toChild[0] >= MAX_FDS || toChild[1] >= MAX_FDS
		|| fromChild[0] >= MAX_FDS || fromChild[1] >= MAX_FDS
		|| fcntl(toChild[1], F_SETFL, O_NONBLOCK) == -1
		|| fcntl(fromChild[0], F_SETFL, O_NONBLOCK) == -1)
	{
		closePipe(toChild);
		closePipe(fromChild);
		return false;
	}

	std::cout.flush();
	std::cerr.flush();
	pid_t pid = fork();
	if (pid == -1)
	{
		closePipe(toChild);
		closePipe(fromChild);
		return false;
	}
	if (pid == 0)
		runChild(toChild[0], fromChild[1], dir, argv, envp);

	close(toChild[0]);
	close(fromChild[1]);
	cgi.pid = pid;
	cgi.input_fd = toChild[1];
	cgi.output_fd = fromChild[0];
	cgi.start_time = CgiProcess::Clock::now();
	cgi.output_buffer.clear();
	cgi.body_bytes_written = 0;
	return true;
}
