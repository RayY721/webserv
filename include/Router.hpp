#ifndef ROUTER_HPP
#define ROUTER_HPP

#include <cstddef>
#include <string>

#include "ServerConfig.hpp"

// B6a: find the location of a request path and the file it points to.
// The path must come from the request parser: it is already cleaned
// (%XX decoded, no "..", no "//"), so it always starts with '/'.

// True if path is inside the folder locPath (whole folders only).
bool matchesWholeFolder(const std::string& path, const std::string& locPath);

// Returns the longest location that contains path as a whole folder,
// or nullptr if none does.
const LocationConfig* matchLocation(const std::string& path, const ServerConfig& server);

// The root for a location: its own, or the server's if it has none.
std::string rootFor(const LocationConfig& loc, const ServerConfig& server);

// The biggest body accepted for path: its location's client_max_body_size, or the
// server's if it has none.
std::size_t maxBodySizeFor(const std::string& path, const ServerConfig& server);

// The file on disk for this path: if the location has its own root, its prefix is
// replaced by that root; if not, the whole path goes after the server's root.
// loc must be the one matchLocation returned for this path.
std::string resolvePath(const std::string& path, const LocationConfig& loc, const ServerConfig& server);

#endif
