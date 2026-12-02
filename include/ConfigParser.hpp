#ifndef CONFIG_PARSER_HPP
#define CONFIG_PARSER_HPP

#include <string>
#include <vector>

#include "ConfigLexer.hpp"
#include "ServerConfig.hpp"

// Builds one ServerConfig per server block, in file order.
// Throws ConfigError with the line of the offending token.
// Each location block becomes a LocationConfig. A default location / is added
// only if the server has no location whose normalized path is /.
// Filesystem paths (root, error_page, upload_store, cgi executables) are
// stored as written: a relative path is relative to the folder webserv is
// started from.
std::vector<ServerConfig> parseConfig(const std::vector<Token> &tokens);

// Reads the file at path and parses it. Throws std::runtime_error if the file
// cannot be read, and ConfigError (with a line) if its content is invalid.
std::vector<ServerConfig> loadConfig(const std::string &path);

#endif
