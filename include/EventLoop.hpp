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
// A request for a CGI (Response::cgiScript) starts the script (500 if it can't) and the client
// waits in WaitingCgi. The script's pipes join poll like any socket: the body is written to its
// stdin, its stdout is read until EOF, then the child is reaped without blocking (retried every
// round) and the output becomes the response through parseCgiOutput (C9), or a 502.
// CGI errors (C10): a script killed by a signal or exiting non-zero is a 502, whatever it
// printed. Output over CGI_MAX_OUTPUT is a 502 and a script still running 30 s after it
// started is a 504, both at once: the pipes are closed and the child is killed and reaped.
void runEventLoop(const std::map<int, ListenerInfo> &listeners);

#endif