#include <algorithm>
#include <chrono>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <iostream>
#include <poll.h>
#include <string>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "CgiRunner.hpp"
#include "ConfigParser.hpp"
#include "FdLimits.hpp"

// Test for C7, without the server: runs cgi-bin/test.py through startCgi()
// with the interpreter from conf/default.conf, and drives both pipes with
// poll() like the event loop will.
// Build: make cgi_test   Run from the repo root: ./cgi_test   (exit 0 = all passed)

static const char *SCRIPT = "cgi-bin/test.py";
static const std::string HEADER = "Content-Type: text/plain\r\n\r\nmethod: none\nfds: 0 1 2\n";

static int failures = 0;

static void check(const std::string& what, bool ok, const std::string& detail = "")
{
	if (ok)
		std::cout << "PASS  " << what << "\n";
	else
	{
		std::cout << "FAIL  " << what;
		if (!detail.empty())
			std::cout << ": " << detail;
		std::cout << "\n";
		failures++;
	}
}

// What one CGI run gave. error is empty when the run finished normally.
struct CgiRun
{
	std::string error;
	std::string output;
	bool exited = false;   // Exited normally (not killed by a signal).
	int exitCode = -1;
};

static void closeFd(int& fd)
{
	close(fd);
	fd = -1;
}

// Runs one CGI with body on its stdin. Collecting the output and reaping the
// child share one deadline. On any error or the deadline it returns early and
// CgiProcess's destructor closes the pipes and kills and reaps the child.
static CgiRun runCgi(const std::string& interpreter, const std::string& body)
{
	CgiRun run;
	CgiProcess cgi;
	char *envp[] = {nullptr};

	if (!startCgi(cgi, interpreter, SCRIPT, envp))
	{
		run.error = "startCgi returned false";
		return run;
	}
	if (body.empty())
		closeFd(cgi.input_fd);

	const CgiProcess::Clock::time_point deadline = cgi.start_time + std::chrono::seconds(5);
	int status = 0;
	while (cgi.output_fd != -1 || cgi.pid != -1)
	{
		if (CgiProcess::Clock::now() >= deadline)
		{
			run.error = "deadline passed";
			return run;
		}

		pollfd fds[2];
		nfds_t count = 0;
		if (cgi.input_fd != -1)
			fds[count++] = {cgi.input_fd, POLLOUT, 0};
		if (cgi.output_fd != -1)
			fds[count++] = {cgi.output_fd, POLLIN, 0};
		// A short timeout: when nothing is ready we still check the child below.
		if (poll(fds, count, 50) == -1)
		{
			run.error = "poll failed";
			return run;
		}

		for (nfds_t i = 0; i < count; ++i)
		{
			const short revents = fds[i].revents;
			if (revents & POLLNVAL)
			{
				run.error = "POLLNVAL";
				return run;
			}
			if (fds[i].fd == cgi.input_fd)
			{
				// The script closed its stdin: it will not read the rest.
				if (revents & (POLLERR | POLLHUP))
					closeFd(cgi.input_fd);
				else if (revents & POLLOUT)
				{
					ssize_t n = write(cgi.input_fd, body.data() + cgi.body_bytes_written,
						body.size() - cgi.body_bytes_written);
					if (n <= 0)
					{
						run.error = "write to CGI stdin failed";
						return run;
					}
					cgi.body_bytes_written += n;
					if (cgi.body_bytes_written == body.size())
						closeFd(cgi.input_fd);
				}
			}
			// A hangup can come with unread output: read until read() says 0.
			else if (fds[i].fd == cgi.output_fd && (revents & (POLLIN | POLLHUP | POLLERR)))
			{
				char buffer[4096];
				ssize_t n = read(cgi.output_fd, buffer, sizeof(buffer));
				if (n < 0)
				{
					run.error = "read from CGI stdout failed";
					return run;
				}
				if (n == 0)
					closeFd(cgi.output_fd);
				else
					cgi.output_buffer.append(buffer, n);
			}
		}

		// EOF on stdout does not mean the child exited. Once reaped, pid is -1
		// and waitpid is never called again: waitpid(-1) would wait for any child.
		if (cgi.pid != -1)
		{
			pid_t result = waitpid(cgi.pid, &status, WNOHANG);
			if (result == -1)
			{
				run.error = "waitpid failed";
				return run;
			}
			if (result == cgi.pid)
				cgi.pid = -1;
		}
	}

	run.output = cgi.output_buffer;
	run.exited = WIFEXITED(status);
	if (run.exited)
		run.exitCode = WEXITSTATUS(status);
	return run;
}

// The start of a long output, so a failure stays readable.
static std::string shortened(const std::string& text)
{
	if (text.size() <= 120)
		return "\"" + text + "\"";
	return "\"" + text.substr(0, 120) + "...\" (" + std::to_string(text.size()) + " bytes)";
}

static void checkRun(const std::string& what, const CgiRun& run, const std::string& expected)
{
	check(what + ": finished", run.error.empty(), run.error);
	check(what + ": exit status 0", run.exited && run.exitCode == 0,
		"exit code " + std::to_string(run.exitCode));
	check(what + ": exact output", run.output == expected,
		"got " + shortened(run.output) + ", expected " + shortened(expected));
}

// startCgi requires every open fd to be below MAX_FDS and 0, 1, 2 open.
// The test does not clean up fds (that is A/X's job in webserv); it only checks
// that it was started that way (tests/test_cgi.py does).
static bool preconditionHolds()
{
	struct stat info;
	for (int fd = 0; fd <= 2; ++fd)
		if (fstat(fd, &info) == -1)
			return false;

	DIR *dir = opendir("/dev/fd");
	if (dir == nullptr)
		return false;
	bool ok = true;
	while (dirent *entry = readdir(dir))
	{
		std::string name = entry->d_name;
		if (name != "." && name != ".." && std::stoi(name) >= MAX_FDS)
			ok = false;
	}
	closedir(dir);
	return ok;
}

static std::string findInterpreter()
{
	std::vector<ServerConfig> servers = loadConfig("conf/default.conf");
	for (const ServerConfig& server : servers)
		for (const LocationConfig& location : server.locations)
			if (location.path == "/cgi-bin")
				return location.cgi.at(".py");
	return "";
}

int main()
{
	signal(SIGPIPE, SIG_IGN);

	if (!preconditionHolds())
	{
		std::cout << "FAIL  precondition not met: fds 0, 1, 2 must be open and no fd >= "
			<< MAX_FDS << " (run it from tests/test_cgi.py, or from a plain shell)\n";
		return 1;
	}

	std::string interpreter;
	try
	{
		interpreter = findInterpreter();
	}
	catch (const std::exception& e)
	{
		std::cout << "FAIL  cannot read conf/default.conf (run from the repo root): " << e.what() << "\n";
		return 1;
	}
	check("conf/default.conf sets a .py interpreter for /cgi-bin", !interpreter.empty());
	if (interpreter.empty())
		return 1;

	checkRun("empty body", runCgi(interpreter, ""), HEADER);

	std::string big(1024 * 1024, '\0');
	for (std::size_t i = 0; i < big.size(); ++i)
		big[i] = static_cast<char>(i * 7 + i / 251);
	checkRun("1 MiB body, every byte value", runCgi(interpreter, big), HEADER + big);

	// Descriptors the child must not inherit: files, a socket, and one at the
	// highest number allowed (below both MAX_FDS and this process's fd limit).
	{
		rlimit limit;
		getrlimit(RLIMIT_NOFILE, &limit);
		const int highFd = static_cast<int>(std::min<rlim_t>(MAX_FDS, limit.rlim_cur)) - 1;

		std::vector<int> extra;
		extra.push_back(open("/dev/null", O_RDONLY));
		extra.push_back(open("/dev/null", O_WRONLY));
		extra.push_back(socket(AF_INET, SOCK_STREAM, 0));
		extra.push_back(dup2(extra[0], highFd));
		bool opened = std::find(extra.begin(), extra.end(), -1) == extra.end();
		check("open extra fds (highest: " + std::to_string(highFd) + ")", opened);
		if (opened)
			checkRun("extra fds are not inherited", runCgi(interpreter, "hello"), HEADER + "hello");
		for (int fd : extra)
			close(fd);
	}

	CgiRun bad = runCgi("/nonexistent/python3", "");
	check("bad interpreter: startCgi succeeds and the run finishes", bad.error.empty(), bad.error);
	check("bad interpreter: no output", bad.output.empty(), shortened(bad.output));
	check("bad interpreter: non-zero exit status", !(bad.exited && bad.exitCode == 0));

	std::cout << (failures == 0 ? "All passed\n" : std::to_string(failures) + " failed\n");
	return failures == 0 ? 0 : 1;
}
