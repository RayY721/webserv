#ifndef STATIC_FILE_HPP
#define STATIC_FILE_HPP

#include <string>

std::string extensionOf(const std::string& path);
std::string contentTypeFor(const std::string& path);
bool readWholeFile(const std::string& path, std::string& content);

#endif
