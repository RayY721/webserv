#include "ResponseWriter.hpp"
#include <map>

std::string reasonPhrase(int status)
{
	static const std::map<int, std::string> kStatusReasons =
	{
		{200, "OK"},
		{201, "Created"},
		{204, "No Content"},
		{301, "Moved Permanently"},
		{302, "Found"},
		{303, "See Other"},
		{307, "Temporary Redirect"},
		{308, "Permanent Redirect"},
		{400, "Bad Request"},
		{403, "Forbidden"},
		{404, "Not Found"},
		{405, "Method Not Allowed"},
		{408, "Request Timeout"},
		{411, "Length Required"},
		{413, "Content Too Large"},
		{414, "URI Too Long"},
		{500, "Internal Server Error"},
		{501, "Not Implemented"},
		{502, "Bad Gateway"},
		{504, "Gateway Timeout"},
		{505, "HTTP Version Not Supported"},
	};

	auto it = kStatusReasons.find(status);
	if (it == kStatusReasons.end())
		return "Unknown";
	else
		return it->second;
}
std::string serializeResponse(const Response &response)
{
	std::string statusLine = "HTTP/1.1 " + std::to_string(response.status) + " " + reasonPhrase(response.status) + "\r\n";
	std::string headersFromB = "";
	for (const auto &entry : response.headers)
		headersFromB.append(entry.first + ": " + entry.second + "\r\n");
	std::string contentLength = "Content-Length: " + std::to_string(response.body.size()) + "\r\n";
	return statusLine + headersFromB + contentLength + "Connection: close\r\n" + "\r\n" + response.body;
}