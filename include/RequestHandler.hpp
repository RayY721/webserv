#ifndef REQUEST_HANDLER_HPP
#define REQUEST_HANDLER_HPP

#include "Request.hpp"
#include "Response.hpp"
#include "ServerConfig.hpp"

// What A (A5) calls when parseRequestHead says Done: the Response for that request.
// server: the config of the server this client belongs to (its root, locations...).
// A method the location doesn't accept gets 405, with the accepted ones in Allow.
// A location with "return" sends its code (301, 302, 303, 307 or 308) with its target
// as Location, before anything on disk is looked at.
// Otherwise, sends the file the path points to, with its Content-Type (404, 403 or 500 if it can't).
// A folder sends its index file, or its listing if it has none and autoindex
// is on (else 403), or a 301 to the same path with a final '/' if it was asked
// for without it.
Response handleRequest(const Request& req, const ServerConfig& server);

// What A (A5) calls when parseRequestHead says Error, or for any other error:
// a Response with that status and its error page.
// The page is the server's error_page for that status if it can be read,
// or else a built-in one. The status stays the same either way.
Response errorResponse(int status, const ServerConfig& server);

// B13: 0 if the body the headers announce is acceptable, else the status to answer
// (501, 400 or 413). Only looks at the headers, so it can run before the body is read.
int bodyHeadersStatus(const Request& req, const ServerConfig& server);

#endif