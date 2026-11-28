#ifndef CONFIG_PARSER_HPP
#define CONFIG_PARSER_HPP

#include <vector>

#include "ConfigLexer.hpp"
#include "ServerConfig.hpp"

// Builds one ServerConfig per server block, in file order.
// Throws ConfigError with the line of the offending token.
// Each location block becomes a LocationConfig. A default location / is added
// only if the server has no location whose normalized path is /.
// Filesystem paths (root, error_page, upload_store, cgi executables) are
// stored as written; resolving them against the config file directory is
// deferred until before runtime use.
std::vector<ServerConfig> parseConfig(const std::vector<Token> &tokens);

#endif
