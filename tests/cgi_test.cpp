#include <algorithm>
#include <chrono>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <iostream>
#include <map>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "CgiEnv.hpp"
#include "CgiOutput.hpp"
#include "CgiRunner.hpp"
#include "ConfigParser.hpp"
#include "FdLimits.hpp"

// Test for C7, C8 and C9, without the server: runs cgi-bin/test.py through
// startCgi() with the interpreter from conf/default.conf, and drives both pipes
// with poll() like the event loop will. Also checks buildCgiEnv and envPointers.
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
static CgiRun runCgi(const std::string& interpreter, const std::string& body,
	std::vector<std::string> env = {}, const std::string& script = SCRIPT)
{
	CgiRun run;
	CgiProcess cgi;
	std::vector<char *> envp = envPointers(env);

	if (!startCgi(cgi, interpreter, script, envp.data()))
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

static bool hasEntry(const std::vector<std::string>& env, const std::string& entry)
{
	return std::find(env.begin(), env.end(), entry) != env.end();
}

static bool hasName(const std::vector<std::string>& env, const std::string& name)
{
	for (const std::string& entry : env)
		if (entry.compare(0, name.size() + 1, name + "=") == 0)
			return true;
	return false;
}

static bool throwsInvalidArgument(const Request& request, int port)
{
	try
	{
		buildCgiEnv(request, SCRIPT, port);
	}
	catch (const std::invalid_argument&)
	{
		return true;
	}
	return false;
}

static void testBuildCgiEnv()
{
	Request get;
	get.method = Method::Get;
	get.path = "/cgi-bin/test.py";
	get.target = "/cgi-bin/test.py";
	get.version = "HTTP/1.1";
	std::vector<std::string> env = buildCgiEnv(get, SCRIPT, 8080);
	check("env: GET without body has CONTENT_LENGTH=0", hasEntry(env, "CONTENT_LENGTH=0"));
	check("env: QUERY_STRING is set when empty", hasEntry(env, "QUERY_STRING="));
	check("env: no CONTENT_TYPE without the header", !hasName(env, "CONTENT_TYPE"));

	Request post = get;
	post.method = Method::Post;
	post.body = std::string("a\0b", 3);
	post.headers["content-length"] = "3";
	env = buildCgiEnv(post, SCRIPT, 8080);
	check("env: CONTENT_LENGTH counts '\\0' bytes", hasEntry(env, "CONTENT_LENGTH=3"));
	check("env: no HTTP_CONTENT_LENGTH", !hasName(env, "HTTP_CONTENT_LENGTH"));

	check("env: no HTTP_PROXY without the header", !hasName(env, "HTTP_PROXY"));
	check("env: SERVER_NAME is empty without Host", hasEntry(env, "SERVER_NAME="));

	Request withProxy = get;
	withProxy.headers["proxy"] = "evil.example:3128";
	check("env: Proxy header is dropped (httpoxy)",
		!hasName(buildCgiEnv(withProxy, SCRIPT, 8080), "HTTP_PROXY"));

	const std::pair<const char *, const char *> hosts[] = {
		{"localhost", "localhost"}, {"localhost:8080", "localhost"},
		{"127.0.0.1:80", "127.0.0.1"}, {"[::1]:8080", "[::1]"}, {"[::1]", "[::1]"}};
	for (const auto &host : hosts)
	{
		Request request = get;
		request.headers["host"] = host.first;
		check(std::string("env: Host ") + host.first + " gives SERVER_NAME=" + host.second,
			hasEntry(buildCgiEnv(request, SCRIPT, 8080), std::string("SERVER_NAME=") + host.second));
	}

	Request unknown = get;
	unknown.method = Method::Unknown;
	check("env: Method::Unknown throws", throwsInvalidArgument(unknown, 8080));

	for (int port : {-1, 0, 65536})
		check("env: port " + std::to_string(port) + " throws", throwsInvalidArgument(get, port));
	for (int port : {1, 65535})
	{
		bool ok = false;
		try
		{
			ok = hasEntry(buildCgiEnv(get, SCRIPT, port), "SERVER_PORT=" + std::to_string(port));
		}
		catch (const std::exception&)
		{
		}
		check("env: port " + std::to_string(port) + " is accepted", ok);
	}
}

static void testEnvPointers()
{
	std::vector<std::string> empty;
	std::vector<char *> pointers = envPointers(empty);
	check("envPointers: empty env gives {nullptr}", pointers.size() == 1 && pointers[0] == nullptr);

	std::vector<std::string> two = {"A=1", "B=2"};
	pointers = envPointers(two);
	check("envPointers: two entries then nullptr", pointers.size() == 3
		&& pointers[0] == two[0].c_str() && pointers[1] == two[1].c_str()
		&& pointers[2] == nullptr);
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

	// C8: the script sees the request in its environment and runs in its own
	// folder (relative.txt is opened with a relative path).
	{
		Request request;
		request.method = Method::Post;
		request.path = "/cgi-bin/test.py";
		request.target = "/cgi-bin/test.py?env";
		request.query = "env";
		request.version = "HTTP/1.1";
		request.headers["content-type"] = "text/plain";
		request.headers["content-length"] = "2";
		request.headers["user-agent"] = "cgi_test";
		request.headers["x-custom-header"] = "yes";
		request.headers["host"] = "localhost:8080";
		request.headers["proxy"] = "evil.example:3128";
		request.body = "hi";
		const std::string expected = "Content-Type: text/plain\r\n\r\n"
			"CONTENT_LENGTH=2\n"
			"CONTENT_TYPE=text/plain\n"
			"GATEWAY_INTERFACE=CGI/1.1\n"
			"HTTP_HOST=localhost:8080\n"
			"HTTP_USER_AGENT=cgi_test\n"
			"HTTP_X_CUSTOM_HEADER=yes\n"
			"PATH_INFO=/cgi-bin/test.py\n"
			"QUERY_STRING=env\n"
			"REQUEST_METHOD=POST\n"
			"REQUEST_URI=/cgi-bin/test.py?env\n"
			"SCRIPT_FILENAME=cgi-bin/test.py\n"
			"SCRIPT_NAME=/cgi-bin/test.py\n"
			"SERVER_NAME=localhost\n"
			"SERVER_PORT=8080\n"
			"SERVER_PROTOCOL=HTTP/1.1\n"
			"SERVER_SOFTWARE=webserv\n"
			"body: hi\n"
			"relative: read from the script folder\n";
		checkRun("environment and working directory",
			runCgi(interpreter, request.body, buildCgiEnv(request, SCRIPT, 8080)), expected);
	}

	// C9: output that arrives in pieces (the blank line split between two
	// writes, a body bigger than a pipe buffer) parses into one Response.
	{
		std::string body(200 * 1024, '\0');
		for (std::size_t i = 0; i < body.size(); ++i)
			body[i] = static_cast<char>(i * 13 + i / 97);
		CgiRun run = runCgi(interpreter, body, {"QUERY_STRING=pieces"});
		check("output in pieces: finished", run.error.empty(), run.error);
		Response response;
		std::string error;
		bool parsed = parseCgiOutput(run.output, response, error);
		check("output in pieces: parsed", parsed, error);
		check("output in pieces: status 201", response.status == 201);
		check("output in pieces: headers", response.headers == std::map<std::string, std::string>{
			{"Content-Type", "application/octet-stream"}, {"X-Piece", "yes"}});
		check("output in pieces: exact body", response.body == std::string("\0start\r\n", 8) + body,
			std::to_string(response.body.size()) + " bytes");
	}

	CgiRun missingDir = runCgi(interpreter, "", {}, "cgi-bin/missing/test.py");
	check("missing script folder: the run finishes", missingDir.error.empty(), missingDir.error);
	check("missing script folder: no output", missingDir.output.empty(), shortened(missingDir.output));
	check("missing script folder: non-zero exit status", !(missingDir.exited && missingDir.exitCode == 0));

	struct stat info;
	check("server's working directory is unchanged", stat("conf/default.conf", &info) == 0);

	testBuildCgiEnv();
	testEnvPointers();

	CgiRun bad = runCgi("/nonexistent/python3", "");
	check("bad interpreter: startCgi succeeds and the run finishes", bad.error.empty(), bad.error);
	check("bad interpreter: no output", bad.output.empty(), shortened(bad.output));
	check("bad interpreter: non-zero exit status", !(bad.exited && bad.exitCode == 0));

	std::cout << (failures == 0 ? "All passed\n" : std::to_string(failures) + " failed\n");
	return failures == 0 ? 0 : 1;
}
