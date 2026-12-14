#ifndef CGI_OUTPUT_HPP
#define CGI_OUTPUT_HPP

#include <cstddef>
#include <string>

#include "Response.hpp"

// C9: turns the stdout of a finished CGI script into a Response.
// The full rules are the "C9 — CGI output" section of docs/config.md, the
// contract agreed with A and B in #88.

// The head: header lines plus the blank line that ends them.
const std::size_t CGI_MAX_HEAD = 8 * 1024;
// The whole stdout, head and body. A stops reading past this limit (502, and
// C10 kills the child); the parser checks it again.
const std::size_t CGI_MAX_OUTPUT = 128 * 1024 * 1024;

// Called by A with the complete stdout, after EOF and reap. Does no I/O and
// never looks at the exit status.
//
// On success (true): response is replaced (status, headers, body; filePath
// empty), and the body is moved out of output, so output is left empty.
// On failure (false): output and response are unchanged and error says why.
// The caller answers errorResponse(502, server).
//
// In short:
// - Lines end with LF or CRLF; a blank line must end the head. Names are
//   matched case-insensitively; forwarded headers keep the script's casing.
// - Status: three digits in 200-599, optionally a reason phrase (dropped:
//   A writes its own). 205 and 304 are not supported. No Status means 200.
// - Content-Type is required, except for 204 (empty body) and redirects
//   without a body. Content-Length, if sent, must match the body exactly and
//   is never forwarded (A writes it); 204 must not have one.
// - Location: see docs/config.md. Local redirects ("Location: /path" with no
//   Status) are not supported.
// - Connection, Keep-Alive, Proxy-Connection, TE, Trailer and Upgrade are
//   dropped. Transfer-Encoding, duplicate names, folded or malformed lines,
//   and control characters (except tab in values) are errors.
bool parseCgiOutput(std::string &output, Response &response, std::string &error);

#endif
