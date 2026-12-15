#ifndef EVENTLOOP_HPP
#define EVENTLOOP_HPP

#include <map>
#include "ServerConfig.hpp"
#include "Listener.hpp"

// Runs till the process is killed, watching every listener for new connections
// and every client for whatever its state needs (pollEvents()).
// The caller opened listener fds and still owns them. The loop only accepts on them, never closes them.
// If handling one client throws (including std::bad_alloc), only that client is closed. The loop continues serving.
// Ignores SIGPIPE, so a send to a disconnected client returns -1 instead of killing the server.
// A client silent for 60 s is closed. If it had sent part of a request, it first gets a 408,
// which also has 60 s to be sent. A client that stops reading its response is closed without one.
// Clients waiting on CGI are not timed out here (A9 handles the CGI timeout).
void runEventLoop(const std::map<int, ListenerInfo> &listeners);

#endif