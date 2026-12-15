#include "Listener.hpp"
#include <string>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <fcntl.h>
#include <cstring>
#include <cerrno>
#include <unistd.h>
#include <stdexcept>
#include <netinet/in.h>
#include "ConfigError.hpp"
#include "FdLimits.hpp"

struct ResolvedListener
{
	const ServerConfig *server;  // goes into listeners[fd] after bind
	const ListenAddress *config; // what the user wrote, e.g. "localhost:8080", for error messages
	sockaddr_in addr;            // resolved address, used by the collision check and bind()
};

static ResolvedListener resolveListener(const ServerConfig &server, const ListenAddress &addr)
{
	std::string port = std::to_string(addr.port);

	struct addrinfo hints = {};
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;

	struct addrinfo *res;
	std::string err_prefix = addr.address + ":" + port + ": ";

	int rc = getaddrinfo(addr.address.c_str(), port.c_str(), &hints, &res);
	if (rc != 0) // returns an error code, does not set errno
		throw std::runtime_error(err_prefix + "getaddrinfo: " + gai_strerror(rc));

	ResolvedListener out;
	out.server = &server;
	out.config = &addr;
	out.addr = *reinterpret_cast<const sockaddr_in*>(res->ai_addr);
	freeaddrinfo(res);

	return out;
}

static int bindListener(const ResolvedListener &rl)
{
	std::string port = std::to_string(rl.config->port);
	std::string err_prefix = rl.config->address + ":" + port + ": ";
	int sockfd = socket(AF_INET, SOCK_STREAM, 0);
	if (sockfd == -1)
	{
		std::string err = err_prefix + "socket: " + std::strerror(errno);
		throw std::runtime_error(err);
	}

	if (sockfd >= MAX_FDS)
	{
		std::string err = err_prefix + "socket: fd " + std::to_string(sockfd) + " is not below MAX_FDS (" + std::to_string(MAX_FDS) + ")";
		close(sockfd);
		throw std::runtime_error(err);
	}

	int yes = 1;
	// Lets a restarted server rebind at once instead of failing while the port is in TIME_WAIT.
	if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1)
	{
		std::string err = err_prefix + "setsockopt: " + std::strerror(errno);
		close(sockfd);
		throw std::runtime_error(err);
	}

	// accept() must never block the poll() loop.
	if (fcntl(sockfd, F_SETFL, O_NONBLOCK) == -1)
	{
		std::string err = err_prefix + "fcntl: " + std::strerror(errno);
		close(sockfd);
		throw std::runtime_error(err);
	}

	if (bind(sockfd, reinterpret_cast<const sockaddr *>(&rl.addr), sizeof(rl.addr)) == -1)
	{
		std::string err = err_prefix + "bind: " + std::strerror(errno);
		close(sockfd);
		throw std::runtime_error(err);
	}

	if (listen(sockfd, SOMAXCONN) == -1)
	{
		std::string err = err_prefix + "listen: " + std::strerror(errno);
		close(sockfd);
		throw std::runtime_error(err);
	}

	return sockfd;
}

// 0.0.0.0 (INADDR_ANY) covers every interface, so it overlaps any listener on the same port.
static bool overlaps(const sockaddr_in &a, const sockaddr_in &b)
{
	if (a.sin_port != b.sin_port)
		return false;
	return a.sin_addr.s_addr == b.sin_addr.s_addr
		|| a.sin_addr.s_addr == INADDR_ANY
		|| b.sin_addr.s_addr == INADDR_ANY;
}

std::map<int, ListenerInfo> openListeners(const std::vector<ServerConfig> &servers)
{
	std::vector<ResolvedListener> resolved;
	for (const ServerConfig &server : servers)
	{
		for (const ListenAddress &addr : server.listen)
			resolved.push_back(resolveListener(server, addr));
	}
	for (size_t i = 0; i < resolved.size(); ++i)
	{
		for (size_t j = i + 1; j < resolved.size(); ++j)
		{
			if (overlaps(resolved[i].addr, resolved[j].addr))
			{
				std::string err = resolved[j].config->address + ":" + std::to_string(resolved[j].config->port)
					+ " conflicts with " + resolved[i].config->address + ":" + std::to_string(resolved[i].config->port)
					+ " on line " + std::to_string(resolved[i].config->line);
				throw ConfigError(resolved[j].config->line, err);
			}
		}
	}

	std::map<int, ListenerInfo> listeners;
	try
	{
		for (const ResolvedListener &resolve : resolved)
		{
			int fd = bindListener(resolve);
			listeners[fd] = {resolve.server, resolve.config->port};
		}
	}
	catch(...) // catches anything so fds get closed with whatever that is thrown
	{
		for (const auto &entry : listeners)
			close(entry.first);
		throw;
	}

	return listeners;
}
