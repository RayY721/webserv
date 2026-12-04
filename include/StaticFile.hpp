#ifndef STATIC_FILE_HPP
#define STATIC_FILE_HPP

#include <string>

std::string extensionOf(const std::string& path);
std::string contentTypeFor(const std::string& path);
bool readWholeFile(const std::string& path, std::string& content);
// What there is at a path on disk, to know what to answer before reading it.
enum class FileCheck
{
	Ok,          // a regular file we can read: send it (200)
	Folder,      // a folder: index, redirect or listing (B8)
	NotFound,    // nothing there, or not a regular file (a FIFO...): 404
	Forbidden    // we may not read it, or can't get to it: 403
};

FileCheck checkFile(const std::string& path);

#endif
