#ifndef CGI_ENV_HPP
#define CGI_ENV_HPP

#include <string>
#include <vector>

#include "Request.hpp"

// C8: the environment of one CGI child, as "NAME=value" strings (RFC 3875).
//
// Preconditions:
// - request.body is complete and already dechunked. CONTENT_LENGTH is its
//   size in bytes, '\0' included.
// - request.method is Get, Post or Delete, and serverPort is 1..65535.
//   Otherwise buildCgiEnv throws std::invalid_argument. A normal request
//   never gets here with those values (405 and the listener checks come
//   first). Requirement for the code that wires CGI into the server: catch
//   it and answer 500.
//
// Variables:
// - GATEWAY_INTERFACE=CGI/1.1, SERVER_PROTOCOL (request.version),
//   SERVER_PORT (serverPort: the port of the listener that accepted the client),
//   SERVER_SOFTWARE=webserv, SERVER_NAME (the Host header without its port;
//   empty for an HTTP/1.0 request without Host, the only case the parser
//   lets through without one).
// - REMOTE_ADDR is not set yet: accept() does not keep the client's address.
//   It comes with the integration, like the real SERVER_PORT.
// - REQUEST_METHOD, QUERY_STRING (always set, empty without '?'),
//   CONTENT_LENGTH (always set), CONTENT_TYPE (only if the header was sent).
// - REQUEST_URI = request.target, unchanged.
// - SCRIPT_FILENAME = scriptPath, exactly as given (absolute or relative).
//   Values are not rebased: the child runs in the script's own folder, so a
//   relative SCRIPT_FILENAME, which is relative to the server's launch
//   folder, cannot be opened as is from the child's working directory.
// - SCRIPT_NAME and PATH_INFO = request.path. RFC 3875 defines PATH_INFO as
//   the extra path after the script name; we provisionally use the whole path
//   based on reported 42 tester behavior. This has not yet been verified
//   locally. Revisit both once routing supports "/x.py/extra".
// - Every other header as HTTP_<NAME>: uppercase, '-' becomes '_'
//   ("user-agent" -> HTTP_USER_AGENT). Content-Type and Content-Length are
//   left out: they are already CONTENT_TYPE and CONTENT_LENGTH (RFC 3875 4.1.18).
//   Proxy is dropped: HTTP_PROXY is read by many HTTP libraries as their
//   outgoing proxy, so a client could redirect the script's own requests
//   ("httpoxy").
std::vector<std::string> buildCgiEnv(const Request &request,
	const std::string &scriptPath, int serverPort);

// The envp array for execve: a pointer to each string of env, then nullptr
// (an empty env gives {nullptr}). The pointers point into env's strings:
// once this is called, do not modify, resize or destroy env or its strings
// until startCgi() has returned.
std::vector<char *> envPointers(std::vector<std::string> &env);

#endif
