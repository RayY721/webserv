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
		{409, "Conflict"},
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
		return "";	// a code we don't know: just the number, like NGINX ("HTTP/1.1 418 ")
	else
		return it->second;
}

std::string serializeHead(const Response &response, std::size_t contentLength)
{
	std::string statusLine = "HTTP/1.1 " + std::to_string(response.status) + " " + reasonPhrase(response.status) + "\r\n";
	std::string headersFromB = "";
	for (const auto &entry : response.headers)
		headersFromB.append(entry.first + ": " + entry.second + "\r\n");
	// A 204 has no body, and RFC 9110 says it must not have Content-Length (NGINX doesn't send it either).
	std::string contentLengthStr = "";
	if (response.status != 204)
		contentLengthStr = "Content-Length: " + std::to_string(contentLength) + "\r\n";
	return statusLine + headersFromB + contentLengthStr + "Connection: close\r\n" + "\r\n";
}

std::string serializeResponse(const Response &response)
{
	return serializeHead(response, response.body.size()) + response.body;
}