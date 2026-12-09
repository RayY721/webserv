#ifndef RESPONSEWRITER_HPP
#define RESPONSEWRITER_HPP

#include <string>
#include "Response.hpp"
#include <cstddef>

// Looks up the map for the appropriate response phrase to the status.
std::string reasonPhrase(int status);

// Builds the status line and headers, ending with the empty line, with no body.
// Use it for a Response with filePath set: A sends the file after this head.
std::string serializeHead(const Response &response, std::size_t contentLength);

// Builds the bytes A sends to the client: the head, then response.body.
// For a Response without filePath.
std::string serializeResponse(const Response &response);

#endif
