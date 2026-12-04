#include "RequestHandler.hpp"
#include "Router.hpp"
#include "StaticFile.hpp"

#include <string>

// B6a finds the location of req.path and the file on disk it points to.
// B6b checks what is there: a file is sent with its Content-Type, a missing
// path gives 404, a file we can't read gives 403. Folders are left for B8.
Response handleRequest(const Request& req, const ServerConfig& server)
{
	const LocationConfig* loc = matchLocation(req.path, server);
	if (loc == nullptr)
		return errorResponse(404, server);

	std::string file = resolvePath(req.path, *loc, server);
	
	FileCheck kind = checkFile(file);
	if (kind == FileCheck::NotFound)
		return errorResponse(404, server);
	if (kind == FileCheck::Forbidden)
		return errorResponse(403, server);
	if (kind == FileCheck::Ok)
	{
		Response response;
		if (!readWholeFile(file, response.body))
			return errorResponse(500, server); // checkFile said Ok, but reading failed
		response.status = 200;
		response.headers["Content-Type"] = contentTypeFor(file);
		return response;
	}

	// Only a folder gets here. Until B8, it still gets the temporary page of B6a.

	// Plain text, not HTML: the path comes from the client, and in an HTML page
	// a path like "/<script>...</script>" would run in the browser (XSS).
	Response response;
	response.status = 200;
	response.headers["Content-Type"] = "text/plain";
	response.body = "webserv is alive\n";
	response.body += "location: " + loc->path + "\n";
	response.body += "file: " + file + "\n";
	return response;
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
