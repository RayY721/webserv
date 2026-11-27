#ifndef RESPONSEWRITER_HPP
#define RESPONSEWRITER_HPP

#include <string>
#include "Response.hpp"

// Looksup the map for the appropriate response phrase to the status.
std::string reasonPhrase(int status);

// Builds the bytes A sends to the client.
std::string serializeResponse(const Response &response);

#endif
