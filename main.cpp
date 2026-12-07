#include <iostream>
#include <string>
#include "ConfigError.hpp"
#include "ConfigParser.hpp"
#include "ServerConfig.hpp"
#include "Listener.hpp"
#include <vector>
#include <map>
#include "EventLoop.hpp"

int main(int argc, char **argv)
{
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

	std::map<int, const ServerConfig*> listeners;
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
