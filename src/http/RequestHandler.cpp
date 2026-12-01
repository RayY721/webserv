#include "RequestHandler.hpp"
#include "Router.hpp"

#include <string>

// B6a: finds the location of req.path and the file on disk it points to.
// For now the page only shows them, so they can be checked with curl.
// B6b will send the file itself instead of this page.
Response handleRequest(const Request& req, const ServerConfig& server)
{
	const LocationConfig* loc = matchLocation(req.path, server);
	if (loc == nullptr)
		return errorResponse(404, server);

	std::string file = resolvePath(req.path, *loc, server);

	// Plain text, not HTML: the path comes from the client, and in an HTML page
	// a path like "/<script>...</script>" would run in the browser (XSS).
	Response response;
	response.status = 200;
	response.headers["Content-Type"] = "text/plain";
	response.body = "<html><body><h1>webserv is alive</h1>";
	response.body += "<p>location: " + loc->path + "</p>";
	response.body += "<p>file: " + file + "</p>";
	response.body += "</body></html>\n";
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
