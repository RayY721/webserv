#include <iostream>
#include <string>
#include "ConfigError.hpp"
#include "ConfigParser.hpp"
#include "ServerConfig.hpp"
#include "Listener.hpp"
#include <vector>
#include <map>
#include "EventLoop.hpp"
#include <fcntl.h>
#include <unistd.h>

// If webserv starts with fd 0, 1 or 2 closed, a listener or client could get that
// number, and std::cerr or a CGI script's errors would be sent to a visitor.
// open() returns the lowest free fd, so one above 2 means 0, 1 and 2 are all taken.
static bool reserveStandardFds()
{
	int fd = open("/dev/null", O_RDWR);
	while (fd != -1 && fd <= STDERR_FILENO)
		fd = open("/dev/null", O_RDWR);
	if (fd == -1)
		return false;
	close(fd);
	return true;
}

int main(int argc, char **argv)
{
	if (!reserveStandardFds())
	{
		std::cerr << "webserv: cannot open /dev/null" << std::endl;
		return 1;
	}

	if (argc > 2)
	{
		std::cerr << "Usage: ./webserv [configuration file]" << std::endl;
		return 1;
	}

	std::string configPath = "conf/default.conf";
	if (argc == 2)
		configPath = argv[1];

	std::vector<ServerConfig> servers;
	try
	{
		servers = loadConfig(configPath);
	}
	catch (const ConfigError &e)
	{
		std::cerr << "webserv: " << configPath << ": line " << e.line()
			<< ": " << e.what() << std::endl;
		return 1;
	}
	catch (const std::exception &e)
	{
		std::cerr << "webserv: " << e.what() << std::endl;
		return 1;
	}

	std::cout << "webserv: using " << configPath << std::endl;

	std::map<int, ListenerInfo> listeners;
	try
	{
		listeners = openListeners(servers);
	}
	catch (const ConfigError &e)
	{
		std::cerr << "webserv: " << configPath << ": line " << e.line()
			<< ": " << e.what() << std::endl;
		return 1;
	}
	catch (const std::exception &e)
	{
		std::cerr << "webserv: " << e.what() << std::endl;
		return 1;
	}

	for (const ServerConfig &server : servers)
		for (const ListenAddress &addr : server.listen)
			std::cout << "webserv: listening on " << addr.address << ":"
				<< addr.port << std::endl;

	runEventLoop(listeners);

	return 0;
}
