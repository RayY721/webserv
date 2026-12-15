// Test helper, not part of webserv: prints what the request parser reads,
// so tests/test_request_parser.py and tests/test_request_body.py can check it.
//   ./request_dump <file> [--bytewise] [--limit=<bytes>]
// The file holds the raw bytes of a request, exactly as a client would send them.
// With --bytewise, the body is given to parseRequestBody one byte at a time, like
// a client whose bytes arrive in the smallest possible recv() pieces.
// --limit is the client_max_body_size given to startBody (default: no limit).
// bodyHeadersStatus is not called: its refusals are tested in test_body_limit.py.

#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

#include "RequestParser.hpp"

// The text with each control character written as \xNN, so a decoded "\n" in the path
// does not break the one-line-per-field output.
static std::string visible(const std::string& text)
{
	std::string out;
	const char *hex = "0123456789abcdef";
	for (char c : text)
	{
		unsigned char u = static_cast<unsigned char>(c);
		if (u < 32 || u == 127)
		{
			out += "\\x";
			out += hex[u / 16];
			out += hex[u % 16];
		}
		else
			out += c;
	}
	return out;
}

static const char *methodName(Method method)
{
	switch (method)
	{
	case Method::Get:
		return "Get";
	case Method::Post:
		return "Post";
	case Method::Delete:
		return "Delete";
	case Method::Unknown:
		return "Unknown";
	}
	return "?";
}

// Runs startBody, then parseRequestBody if a body follows, and prints the result.
// Bytes after the end of the body stay in buffer, so main's "left" still counts them.
static void dumpBody(std::string& buffer, Request& req, bool bytewise, std::size_t limit)
{
	BodyReader reader;
	int status = 0;
	startBody(req, reader, limit);
	if (reader.state == BodyState::Done)
	{
		std::cout << "body none\n";
		return;
	}

	// bytewise: buffer starts empty and receives one byte of pending before each call.
	std::string pending;
	if (bytewise)
		pending.swap(buffer);
	std::size_t next = 0;
	ParseStatus result = parseRequestBody(buffer, req, reader, status);
	while (result == ParseStatus::NeedMore && next < pending.size())
	{
		buffer += pending[next++];
		result = parseRequestBody(buffer, req, reader, status);
	}
	buffer.append(pending, next, std::string::npos);

	if (result == ParseStatus::NeedMore)
		std::cout << "body need_more\n";
	else if (result == ParseStatus::Error)
		std::cout << "body error " << status << '\n';
	else
	{
		std::cout << "body done\n";
		std::cout << "body_size " << req.body.size() << '\n';
		std::cout << "body_bytes " << visible(req.body) << '\n';
	}
}

int main(int argc, char **argv)
{
	bool bytewise = false;
	std::size_t limit = std::numeric_limits<std::size_t>::max();
	bool badOption = (argc < 2);
	for (int i = 2; i < argc; ++i)
	{
		std::string option = argv[i];
		if (option == "--bytewise")
			bytewise = true;
		else if (option.rfind("--limit=", 0) == 0)
			limit = std::stoull(option.substr(8));
		else
			badOption = true;
	}
	if (badOption)
	{
		std::cerr << "Usage: ./request_dump <file> [--bytewise] [--limit=<bytes>]" << std::endl;
		return 2;
	}
	std::ifstream file(argv[1], std::ios::binary);
	if (!file)
	{
		std::cerr << "cannot read " << argv[1] << std::endl;
		return 1;
	}
	std::ostringstream bytes;
	bytes << file.rdbuf();
	std::string buffer = bytes.str();

	Request req;
	int status = 0;
	ParseStatus result = parseRequestHead(buffer, req, status);
	if (result == ParseStatus::NeedMore)
		std::cout << "need_more\n";
	else if (result == ParseStatus::Error)
		std::cout << "error " << status << '\n';
	else
	{
		std::cout << "done\n";
		std::cout << "method " << methodName(req.method) << '\n';
		std::cout << "path " << visible(req.path) << '\n';
		std::cout << "target " << visible(req.target) << '\n';
		std::cout << "query " << req.query << '\n';
		std::cout << "version " << req.version << '\n';
		std::map<std::string, std::string>::const_iterator it;
		for (it = req.headers.begin(); it != req.headers.end(); ++it)
			std::cout << "header " << it->first << ": " << it->second << '\n';
		dumpBody(buffer, req, bytewise, limit);
		std::cout << "left " << buffer.size() << '\n';
	}
	return 0;
}
