#ifndef REQUEST_HANDLER_HPP
#define REQUEST_HANDLER_HPP

#include "Request.hpp"
#include "Response.hpp"
#include "ServerConfig.hpp"

// What A (A5) calls when the request is complete (parseRequestBody says Done): the Response for that request.
// server: the config of the server this client belongs to (its root, locations...).
// A body the headers refuse gets its status first (see bodyHeadersStatus), like NGINX.
// A method the location doesn't accept gets 405, with the accepted ones in Allow.
// A location with "return" sends its code (301, 302, 303, 307 or 308) with its target
// as Location, before anything on disk is looked at.
// A DELETE removes what the path points to and gets 204 with no body: a file, or a
// folder with everything inside if the path ends in '/' (409 without it, and 409 for a
// file or a symlink asked for with '/'). A symlink itself is removed, never followed.
// 404 if there is nothing, 403 if it can't be reached or its folder isn't writable,
// 500 for any other failure (a folder only partly deleted, for example).
// A POST to a location with upload_store saves the form's files, or the raw body under
// the name the URL has after the location's prefix, in upload_store, and gets 201.
// Every name is checked first, so a 4xx saves nothing (a 500, a failed write, may leave
// some files behind). 400 if there's nothing to save or no usable name, 403 for a script
// name the location would run (in any case: ".PY" too), a folder it can't write or look
// into, or a read-only file, 409 if something that isn't a regular file (a folder, a
// link, a FIFO...) has that name, 500 for any other failure.
// A POST to a script that exists (or to a folder whose index file is one) still goes
// to the CGI, as below.
// A GET or POST for a file (or a folder's index file) whose extension has a cgi program in its location gets
// cgiScript and cgiInterpreter set instead (see Response.hpp), so part A runs the
// script (A9) and answers with its output.
// Otherwise, sends the file the path points to, with its Content-Type (404 or 403 if it
// can't; part A sends a 500 if it then can't open it).
// A POST to such a file (or to a folder's index file that isn't a script) gets 405
// instead, like NGINX: nothing could use its body.
// A folder sends its index file, or its listing if it has none and autoindex
// is on (else 403), or a 301 to the same path with a final '/' if it was asked
// for without it.
Response handleRequest(const Request& req, const ServerConfig& server);

// What A (A5) calls when parseRequestHead says Error, or for any other error:
// a Response with that status and its error page.
// The page is the server's error_page for that status if it can be read,
// or else a built-in one. The status stays the same either way.
Response errorResponse(int status, const ServerConfig& server);

// B13: what the headers say about the body, before reading it, like NGINX. 0 if it's fine, else:
// - 400 (Bad Request): Transfer-Encoding in an HTTP/1.0 request, or together with Content-Length;
// - 501 (Not Implemented): a Transfer-Encoding other than chunked;
// - 413 (Content Too Large): a Content-Length over client_max_body_size (maxBodySizeFor, Router.hpp).
// No length at all means no body (RFC 9112), so there's no 411. A chunked body over
// the limit can only be seen while reading it (B15).
// Part A can call it before reading the body (B15). handleRequest calls it too,
// so calling it twice changes nothing.
int bodyHeadersStatus(const Request& req, const ServerConfig& server);

#endif
