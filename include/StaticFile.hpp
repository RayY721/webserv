#ifndef STATIC_FILE_HPP
#define STATIC_FILE_HPP

#include <string>

std::string extensionOf(const std::string& path);
std::string contentTypeFor(const std::string& path);
bool readWholeFile(const std::string& path, std::string& content);
// What there is at a path on disk, to know what to answer before reading it.
// Checked first, and not by just trying readWholeFile: it only says "could"
// or "couldn't", not why (404 and 403 are different answers), and on a FIFO
// it would block the whole server forever.
enum class FileCheck
{
	Ok,
	Folder,
	NotFound,
	Forbidden
};

FileCheck checkFile(const std::string& path);

#endif
