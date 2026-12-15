#ifndef LISTENER_HPP
#define LISTENER_HPP

#include "ServerConfig.hpp"
#include <vector>
#include <map>

// One listening socket: the server it belongs to and the port it listens on.
// A server with several listen directives has one ListenerInfo per port.
struct ListenerInfo
{
	const ServerConfig *server;	// Points into the servers given to openListeners.
	unsigned short port;		// From its listen directive; SERVER_PORT for a CGI.
};

// Opens a non-blocking, SO_REUSEADDR listening socket for every listen entry
// of every server. Returns fd -> its ListenerInfo (one entry per fd).
// On failure, closes all sockets opened so far and throws std::runtime_error
// with host:port and the reason.
// servers must outlive the map and never be resized (the pointers point into it).
// Before any socket is opened, resolves every listen entry and throws
// ConfigError if two share a port and their addresses are equal or either is 0.0.0.0.
std::map<int, ListenerInfo> openListeners(const std::vector<ServerConfig> &servers);

#endif
