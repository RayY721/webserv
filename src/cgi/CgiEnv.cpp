#include "CgiEnv.hpp"

#include <cctype>
#include <stdexcept>

static std::string methodName(Method method)
{
	switch (method)
	{
		case Method::Get:
			return "GET";
		case Method::Post:
			return "POST";
		case Method::Delete:
			return "DELETE";
		default:
			throw std::invalid_argument("CGI: unknown request method");
	}
}

// "user-agent" -> "HTTP_USER_AGENT"
static std::string headerVariable(const std::string &name)
{
	std::string result = "HTTP_";
	for (char c : name)
		result += (c == '-') ? '_' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
	return result;
}

// "localhost:8080" -> "localhost", "[::1]:8080" -> "[::1]"
static std::string hostWithoutPort(const std::string &host)
{
	if (!host.empty() && host[0] == '[')
		return host.substr(0, host.find(']') + 1);
	return host.substr(0, host.find(':'));
}

std::vector<std::string> buildCgiEnv(const Request &request,
	const std::string &scriptPath, int serverPort)
{
	if (serverPort < 1 || serverPort > 65535)
		throw std::invalid_argument("CGI: invalid server port " + std::to_string(serverPort));

	std::vector<std::string> env;
	env.push_back("GATEWAY_INTERFACE=CGI/1.1");
	env.push_back("SERVER_PROTOCOL=" + request.version);
	env.push_back("SERVER_PORT=" + std::to_string(serverPort));
	env.push_back("SERVER_SOFTWARE=webserv");
	const auto host = request.headers.find("host");
	env.push_back("SERVER_NAME="
		+ (host == request.headers.end() ? std::string() : hostWithoutPort(host->second)));
	env.push_back("REQUEST_METHOD=" + methodName(request.method));
	env.push_back("QUERY_STRING=" + request.query);
	env.push_back("CONTENT_LENGTH=" + std::to_string(request.body.size()));
	env.push_back("REQUEST_URI=" + request.target);
	env.push_back("SCRIPT_FILENAME=" + scriptPath);
	env.push_back("SCRIPT_NAME=" + request.path);
	env.push_back("PATH_INFO=" + request.path);

	for (const auto &header : request.headers)
	{
		if (header.first == "content-type")
			env.push_back("CONTENT_TYPE=" + header.second);
		// "Proxy" would become HTTP_PROXY, which many HTTP libraries use as
		// their outgoing proxy ("httpoxy"): a client could redirect the
		// script's own requests.
		else if (header.first != "content-length" && header.first != "proxy")
			env.push_back(headerVariable(header.first) + "=" + header.second);
	}
	return env;
}

std::vector<char *> envPointers(std::vector<std::string> &env)
{
	std::vector<char *> pointers;
	pointers.reserve(env.size() + 1);
	for (std::string &entry : env)
		pointers.push_back(&entry[0]);
	pointers.push_back(nullptr);
	return pointers;
}
