#ifndef ROUTER_HPP
#define ROUTER_HPP

#include <string>

#include "ServerConfig.hpp"

// True if path is inside the folder locPath (whole folders only).
bool matchesWholeFolder(const std::string& path, const std::string& locPath);
const LocationConfig* matchLocation(const std::string& path, const ServerConfig& server);

#endif
