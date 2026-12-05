#include "StaticFile.hpp"
#include <cctype>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <cerrno>

// One extension and its Content-Type, from NGINX's mime.types (1.24):
// a subset of its list, the types a website commonly uses. Any other
// extension gets application/octet-stream, NGINX's default_type.
struct MimeType
{
	const char* extension;
	const char* type;
};

static const MimeType MIME_TYPES[] = {
	// pages and text
	{"html", "text/html"},
	{"htm", "text/html"},
	{"css", "text/css"},
	{"js", "application/javascript"},
	{"txt", "text/plain"},
	{"json", "application/json"},
	{"xml", "text/xml"},
	{"shtml", "text/html"},
	{"rss", "application/rss+xml"},
	{"atom", "application/atom+xml"},
	{"rtf", "application/rtf"},
	// images
	{"png", "image/png"},
	{"jpg", "image/jpeg"},
	{"jpeg", "image/jpeg"},
	{"gif", "image/gif"},
	{"ico", "image/x-icon"},
	{"svg", "image/svg+xml"},
	{"webp", "image/webp"},
	{"svgz", "image/svg+xml"},
	{"avif", "image/avif"},
	{"bmp", "image/x-ms-bmp"},
	{"tif", "image/tiff"},
	{"tiff", "image/tiff"},
	// fonts
	{"woff", "font/woff"},
	{"woff2", "font/woff2"},
	// audio and video
	{"mp3", "audio/mpeg"},
	{"mp4", "video/mp4"},
	{"webm", "video/webm"},
	{"ogg", "audio/ogg"},
	{"mpeg", "video/mpeg"},
	{"mpg", "video/mpeg"},
	{"mov", "video/quicktime"},
	{"avi", "video/x-msvideo"},
	// documents and archives
	{"pdf", "application/pdf"},
	{"zip", "application/zip"},
	{"doc", "application/msword"},
	{"xls", "application/vnd.ms-excel"},
	{"ppt", "application/vnd.ms-powerpoint"},
	{"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
	{"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
	{"pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
	{"7z", "application/x-7z-compressed"},
	{"rar", "application/x-rar-compressed"},
	{"jar", "application/java-archive"},
	{"war", "application/java-archive"},
	{"ear", "application/java-archive"},
	// programs
	{"wasm", "application/wasm"},
	{"swf", "application/x-shockwave-flash"},
};

// The extension of the file name, without the dot: "www/a/photo.min.png" -> "png".
// Empty if the file name has no dot: "www/v1.2/README" -> "" (that dot is in a folder).
std::string extensionOf(const std::string& path)
{
	std::size_t dot = path.rfind('.');
	if (dot == std::string::npos)
		return "";

	std::size_t slash = path.rfind('/');
	if (slash != std::string::npos && dot < slash)
		return "";

	return path.substr(dot + 1);
}

// The Content-Type for a file, from its extension, like NGINX's mime.types.
// An unknown extension (or none) gives "application/octet-stream", NGINX's
// default_type: "just bytes, type unknown". The browser doesn't try to show
// such a file (it could be anything, even code), it offers to download it,
// so an unknown file is never interpreted by mistake.
std::string contentTypeFor(const std::string& path)
{
	std::string extension = extensionOf(path);

	// NGINX doesn't care about case: "image.PNG" is image/png too.
	for (std::size_t i = 0; i < extension.size(); i++)
		extension[i] = std::tolower(static_cast<unsigned char>(extension[i]));

	std::size_t count = sizeof(MIME_TYPES) / sizeof(MIME_TYPES[0]);
	for (std::size_t i = 0; i < count; i++)
	{
		if (extension == MIME_TYPES[i].extension)
			return MIME_TYPES[i].type;
	}
	return "application/octet-stream";  // unknown type: the browser downloads it
}

// Reads the whole file into content. Returns false if it can't be opened or read.
// Only for regular files: call checkFile() first. A FIFO is also opened with
// O_NONBLOCK, so even if the file is swapped for one, open() can't block the server.
// No poll() here: the subject says regular disk files don't need it.
bool readWholeFile(const std::string& path, std::string& content)
{
	int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
	if (fd == -1)
		return false;

	content.clear();
	char buffer[4096];
	try
	{
		while (true)
		{
			ssize_t n = read(fd, buffer, sizeof(buffer));
			if (n == -1)
			{
				close(fd);
				return false;
			}
			if (n == 0)
				break;                     // end of the file
			content.append(buffer, n);
		}
	}
	catch (...)
	{
		close(fd);      // append can throw std::bad_alloc: don't lose the fd
		throw;          // the event loop still gets the error, as before
	}
	close(fd);
	return true;
}

// Like NGINX with a plain root (tested): a missing path, a "file inside a file"
// or something that is not a regular file give 404; a file without read
// permission, a folder on the way we can't enter, or a symlink loop give 403.
FileCheck checkFile(const std::string& path)
{
	struct stat info;
	if (stat(path.c_str(), &info) == -1)
	{
		if (errno == EACCES || errno == ELOOP)
			return FileCheck::Forbidden;
		return FileCheck::NotFound;
	}

	if (S_ISDIR(info.st_mode))
		return FileCheck::Folder;

	if (!S_ISREG(info.st_mode))
		return FileCheck::Special;       // a FIFO, a socket...: never opened

	if ((info.st_mode & 0444) == 0)
		return FileCheck::Forbidden;      // nobody may read it: 403 even when running as root

	if (access(path.c_str(), R_OK) == -1)
		return FileCheck::Forbidden;

	return FileCheck::Ok;
}
