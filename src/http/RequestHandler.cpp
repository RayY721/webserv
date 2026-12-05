#include "RequestHandler.hpp"
#include "Router.hpp"
#include "StaticFile.hpp"

#include <string>
#include <cctype>
#include <unistd.h>

// The path written back as a URL: "/my docs" -> "/my%20docs".
// Letters, digits, '/' and "-._~" stay; any other byte becomes %XX, so a space,
// an 'ñ' or a line break can't break the Location header.
// NGINX keeps a few more signs as they are ("/a+b"), we encode them ("/a%2Bb"):
// the browser reads both the same way.
static std::string encodePath(const std::string& path)
{
	const char* hex = "0123456789ABCDEF";
	std::string encoded;
	for (size_t i = 0; i < path.size(); i++)
	{
		unsigned char c = static_cast<unsigned char>(path[i]);
		if (std::isalnum(c) || c == '/' || c == '-' || c == '.' || c == '_' || c == '~')
			encoded += c;
		else
		{
			encoded += '%';
			encoded += hex[c >> 4];
			encoded += hex[c & 15];
		}
	}
	return encoded;
}

// The index file of a folder: "www/site-a/docs" -> "www/site-a/docs/index.html".
// Its name is the location's index, or else the server's ("index.html" by default).
static std::string indexFileOf(const std::string& folder, const LocationConfig& loc, const ServerConfig& server)
{
	std::string name = server.index;
	if (!loc.index.empty())
		name = loc.index;

	if (folder.back() == '/')
		return folder + name;
	return folder + "/" + name;
}

// The 200 Response with a file we already checked (checkFile said Ok).
static Response fileResponse(const std::string& file, const ServerConfig& server)
{
	Response response;
	if (!readWholeFile(file, response.body))
		return errorResponse(500, server); // checkFile said Ok, but reading failed
	response.status = 200;
	response.headers["Content-Type"] = contentTypeFor(file);
	return response;
}

// B6a finds the location of req.path and the file on disk it points to.
// B6b checks what is there: a file is sent with its Content-Type, a missing
// path gives 404, a file we can't read gives 403.
// B8: a folder asked for without the final '/' gets a 301 to the same path with it;
// otherwise it sends its index file, or 403 if it has none we can send.
Response handleRequest(const Request& req, const ServerConfig& server)
{
	const LocationConfig* loc = matchLocation(req.path, server);
	if (loc == nullptr)
		return errorResponse(404, server);

	std::string file = resolvePath(req.path, *loc, server);

	FileCheck kind = checkFile(file);
	// Nothing there, or not a regular file (a FIFO, a device...): 404, like NGINX.
	if (kind == FileCheck::NotFound || kind == FileCheck::Special)
		return errorResponse(404, server);
	if (kind == FileCheck::Forbidden)
		return errorResponse(403, server);
	if (kind == FileCheck::Ok)
		return fileResponse(file, server);

	// A folder asked for without the final '/': 301 to the same path with it, like NGINX.
	// The query is kept, as NGINX does: "/docs?x=1" -> "/docs/?x=1".
	// A folder we may not read gets 403 before the redirect, like NGINX.
	if (req.path.back() != '/')
	{
		if (access(file.c_str(), R_OK) == -1)
			return errorResponse(403, server);
		Response response = errorResponse(301, server);
		std::string location = encodePath(req.path) + "/";
		if (!req.query.empty())
			location += "?" + req.query;
		response.headers["Location"] = location;
		return response;
	}

	// A folder: send its index file if it has one.
	std::string index = indexFileOf(file, *loc, server);
	if (checkFile(index) == FileCheck::Ok)
		return fileResponse(index, server);

	// A folder without an index we can send: 403, like NGINX.
	// The folder listing (autoindex) is B9.
	return errorResponse(403, server);
}

// For now a small default page with the status number.
// B7 will use the error_page of the server's config when it has one.
Response errorResponse(int status, const ServerConfig&)
{
	Response response;
	response.status = status;
	response.headers["Content-Type"] = "text/html";
	response.body = "<html><body><h1>" + std::to_string(status) + "</h1></body></html>\n";
	return response;
}
