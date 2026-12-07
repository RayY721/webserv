#ifndef SERVER_CONFIG_HPP
#define SERVER_CONFIG_HPP

#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "LocationConfig.hpp"

// One listen directive. address is a dotted IPv4 address or "localhost";
// a bare "listen <port>;" stores "0.0.0.0". The parser accepts only decimal
// ports in 1-65535 and checks the range before narrowing to unsigned short.
// line is the config file line of this listen directive, for error messages.
// A resolves the address with getaddrinfo and checks endpoint collisions (A8).
struct ListenAddress
{
	std::string address;
	unsigned short port;
	int line;

	ListenAddress(const std::string &host, unsigned short number, int line)
		: address(host), port(number), line(line) {}
};

// One server block. Defaults follow the decided C1 contract (docs/config.md).
//
// Parser obligations:
// - listen starts empty; the parser must reject a server block without an
//   explicit listen directive. It must not insert a fallback listener.
// - root (including the default ".") and error_page paths are stored as
//   written. A relative path is relative to the folder webserv is started from.
// - If no location has path "/", the parser appends a default LocationConfig
//   (path "/", empty root/index so it uses the server's values, GET only).
//   Every URI then matches at least one location.
//
// Lifetime: all ServerConfig objects (and their locations) are built once by
// the parser and never modified, added to, or resized afterwards. Client keeps
// a const ServerConfig*, and route code may keep pointers into locations, so
// any reallocation after startup would leave those pointers dangling.
class ServerConfig
{
public:
	std::vector<ListenAddress> listen;
	std::string root;
	std::string index;
	std::map<int, std::string> error_page; // Status code -> file path.
	std::size_t client_max_body_size;
	std::vector<LocationConfig> locations;

	ServerConfig()
		: root("."), index("index.html"), client_max_body_size(1024 * 1024) {}
};

#endif
