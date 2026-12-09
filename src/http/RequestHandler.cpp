#include "RequestHandler.hpp"
#include "ResponseWriter.hpp"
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

// The 301 to path with a final '/', like NGINX: "/docs?x=1" -> "/docs/?x=1".
// The query is kept as it is: the parser already gives 400 to control
// characters and spaces in it.
static Response redirectWithSlash(const std::string& path, const std::string& query, const ServerConfig& server)
{
	Response response = errorResponse(301, server);
	std::string location = encodePath(path) + "/";
	if (!query.empty())
		location += "?" + query;
	response.headers["Location"] = location;
	return response;
}

// The name of a location's index file: its own, or else the server's
// ("index.html" by default).
static std::string indexNameOf(const LocationConfig& loc, const ServerConfig& server)
{
	if (!loc.index.empty())
		return loc.index;
	return server.index;
}

// The index file of a folder on disk: "www/site-a/docs" + "index.html"
// -> "www/site-a/docs/index.html".
static std::string indexFileOf(const std::string& folder, const std::string& name)
{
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

	// B10: a location with "return" sends the client to another address before
	// anything on disk is looked at, like NGINX. The address is sent exactly as the
	// config wrote it, and the query is not added: "/viejo?x=1" -> "/nuevo".
	if (loc->return_status != 0)
	{
		Response response = errorResponse(loc->return_status, server);
		response.headers["Location"] = loc->return_target;
		return response;
	}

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
	if (req.path.back() != '/')
	{
		// A folder we may not read gets 403 before the redirect, like NGINX.
		if (access(file.c_str(), R_OK) == -1)
			return errorResponse(403, server);
		return redirectWithSlash(req.path, req.query, server);
	}

	// A folder: what we answer depends on its index file, like NGINX.
	std::string indexName = indexNameOf(*loc, server);
	std::string index = indexFileOf(file, indexName);
	FileCheck indexKind = checkFile(index);
	if (indexKind == FileCheck::Ok)
		return fileResponse(index, server);
	// The index is a folder: 301 to it ("/docs/" -> "/docs/index.html/").
	if (indexKind == FileCheck::Folder)
		return redirectWithSlash(req.path + indexName, req.query, server);
	// The index is a FIFO, a device...: 404.
	if (indexKind == FileCheck::Special)
		return errorResponse(404, server);
	// No index, or one we can't read: 403. The folder listing (autoindex) is B9.
	return errorResponse(403, server);
}

// The page for an error: the server's error_page for that status if we can
// read it, or else a built-in one like NGINX's. The status stays the error's.
Response errorResponse(int status, const ServerConfig& server)
{
	Response response;
	response.status = status;

	// The page set in the config. Read here, not with fileResponse: if reading
	// failed, fileResponse would call errorResponse again, and again...
	if (server.error_page.count(status) == 1)
	{
		const std::string& page = server.error_page.at(status);
		if (checkFile(page) == FileCheck::Ok && readWholeFile(page, response.body))
		{
			response.headers["Content-Type"] = contentTypeFor(page);
			return response;
		}
	}

	// The built-in page. It never shows anything the client sent.
	std::string title = std::to_string(status) + " " + reasonPhrase(status);
	response.headers["Content-Type"] = "text/html";
	response.body = "<html>\n";
	response.body += "<head><title>" + title + "</title></head>\n";
	response.body += "<body>\n";
	response.body += "<center><h1>" + title + "</h1></center>\n";
	response.body += "<hr><center>webserv by Daniel, Kunlei and Lucho - no NGINX was harmed in the making of this page</center>\n";
	response.body += "</body>\n";
	response.body += "</html>\n";
	return response;
}
