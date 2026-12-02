#include <iostream>
#include <string>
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

	std::cout << "webserv: using " << configPath << std::endl;

	// TODO: C4a: replace with the parsed config. Hard-coded for A3.
	ServerConfig s1;
	s1.listen.emplace_back("127.0.0.1", 8080);
	s1.root = "www/site-a";
	// A default "location /", like the config parser adds: without a location,
	// B6a finds none and every request gets 404. Until main.cpp uses the parsed config.
	s1.locations.push_back(LocationConfig());
	ServerConfig s2;
	s2.listen.emplace_back("127.0.0.1", 8081);
	s2.root = "www/site-b";
	s2.locations.push_back(LocationConfig());

	std::vector<ServerConfig> servers;
	servers.push_back(s1);
	servers.push_back(s2);

	std::map<int, const ServerConfig*> listeners;
	try
	{
		listeners = openListeners(servers);
	}
	catch (const std::exception &e)
	{
		std::cerr << "webserv: " << e.what() << std::endl;
		return 1;
	}

	for (const auto &entry : listeners)
		std::cout << "listening fd " << entry.first << " on port "
			<< entry.second->listen[0].port << std::endl;

	runEventLoop(listeners);

	return 0;
}
