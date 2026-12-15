#include "CgiOutput.hpp"

#include <cctype>
#include <map>
#include <set>
#include <utility>

static bool fail(std::string &error, const std::string &why)
{
	error = why;
	return false;
}

// Copied from src/http/RequestParser.cpp.
static std::string cutLine(const std::string &buffer, std::size_t start, std::size_t end)
{
	std::string line = buffer.substr(start, end - start);
	if (!line.empty() && line.back() == '\r')
		line.pop_back();
	return line;
}

// Copied from src/http/RequestParser.cpp.
static std::string toLower(std::string text)
{
	for (char &c : text)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return text;
}

// Copied from src/http/RequestParser.cpp.
static bool isDigits(const std::string &text)
{
	if (text.empty())
		return false;
	for (char c : text)
		if (!std::isdigit(static_cast<unsigned char>(c)))
			return false;
	return true;
}

// Copied from src/http/RequestParser.cpp.
static bool isContentLength(const std::string &value)
{
	if (!isDigits(value))
		return false;
	std::size_t firstDigit = value.find_first_not_of('0');
	if (firstDigit == std::string::npos)
		return true;
	std::string number = value.substr(firstDigit);
	const std::string max = "9223372036854775807";
	if (number.size() != max.size())
		return number.size() < max.size();
	return number <= max;
}

// From src/http/RequestParser.cpp, but tabs are removed too: in a response
// header, the optional whitespace around a value is spaces or tabs.
static std::string trim(const std::string &text)
{
	std::size_t first = text.find_first_not_of(" \t");
	if (first == std::string::npos)
		return "";
	std::size_t last = text.find_last_not_of(" \t");
	return text.substr(first, last - first + 1);
}

// From hasControlChar in src/http/RequestParser.cpp, but a tab is allowed:
// HTTP allows tabs inside header values.
static bool hasControlCharExceptTab(const std::string &text)
{
	for (char c : text)
	{
		unsigned char u = static_cast<unsigned char>(c);
		if ((u < 32 && c != '\t') || u == 127)
			return true;
	}
	return false;
}

// A header name: letters, digits and !#$%&'*+-.^_`|~ (an HTTP "token").
static bool isHeaderName(const std::string &name)
{
	if (name.empty())
		return false;
	for (char c : name)
		if (!std::isalnum(static_cast<unsigned char>(c))
			&& std::string("!#$%&'*+-.^_`|~").find(c) == std::string::npos)
			return false;
	return true;
}

// Headers about the connection, not the content: A decides those.
static bool isHopByHop(const std::string &lowerName)
{
	return lowerName == "connection" || lowerName == "keep-alive"
		|| lowerName == "proxy-connection" || lowerName == "te"
		|| lowerName == "trailer" || lowerName == "upgrade";
}

static bool isRedirectStatus(int status)
{
	return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

static bool startsWith(const std::string &text, const std::string &prefix)
{
	return text.size() > prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

// "http://..." or "https://...", scheme in any case, with something after it.
static bool isAbsoluteHttpUrl(const std::string &url)
{
	std::string lower = toLower(url);
	return startsWith(lower, "http://") || startsWith(lower, "https://");
}

// "404", "404 Not Found", "404\tNot Found" -> 404. False for anything else, or
// a code we don't send (outside 200-599, 205 and 304).
static bool parseStatus(const std::string &value, int &status)
{
	if (value.size() < 3 || !isDigits(value.substr(0, 3)))
		return false;
	if (value.size() > 3 && value[3] != ' ' && value[3] != '\t')
		return false;
	status = std::stoi(value.substr(0, 3));
	return status >= 200 && status <= 599 && status != 205 && status != 304;
}

// The "Content-Length" value matches size. Compared as text without leading
// zeros, so a huge value can't overflow.
static bool lengthMatches(const std::string &value, std::size_t size)
{
	std::size_t firstDigit = value.find_first_not_of('0');
	std::string number = (firstDigit == std::string::npos) ? "0" : value.substr(firstDigit);
	return number == std::to_string(size);
}

// What the head says, before the rules about Status and Location are checked.
struct CgiHead
{
	std::size_t bodyStart = 0;
	bool hasStatus = false;
	int status = 200;
	bool hasContentType = false;
	bool hasContentLength = false;
	std::string contentLength;
	bool hasLocation = false;
	std::string location;
	std::map<std::string, std::string> headers;		// What is forwarded.
};

// seen: the lowercase names so far, to find duplicates.
static bool parseHeaderLine(const std::string &line, CgiHead &head,
	std::set<std::string> &seen, std::string &error)
{
	if (line[0] == ' ' || line[0] == '\t')
		return fail(error, "folded header line");
	std::size_t colon = line.find(':');
	if (colon == std::string::npos)
		return fail(error, "header line without ':'");
	std::string name = line.substr(0, colon);
	std::string value = trim(line.substr(colon + 1));
	if (!isHeaderName(name))
		return fail(error, "invalid header name '" + name + "'");
	if (hasControlCharExceptTab(value))
		return fail(error, "control character in header " + name);

	std::string lower = toLower(name);
	if (!seen.insert(lower).second)
		return fail(error, "duplicate header " + name);
	if (lower == "status")
	{
		if (!parseStatus(value, head.status))
			return fail(error, "invalid or unsupported Status '" + value + "'");
		head.hasStatus = true;
	}
	else if (lower == "content-length")
	{
		if (!isContentLength(value))
			return fail(error, "invalid Content-Length '" + value + "'");
		head.hasContentLength = true;
		head.contentLength = value;
	}
	else if (lower == "transfer-encoding")
		return fail(error, "Transfer-Encoding is not supported");
	else if (!isHopByHop(lower))
	{
		if (lower == "content-type")
			head.hasContentType = true;
		if (lower == "location")
		{
			head.hasLocation = true;
			head.location = value;
		}
		head.headers[name] = value;
	}
	return true;
}

// Reads the header lines up to the blank line. Lines end with "\n" or "\r\n".
static bool parseHead(const std::string &output, CgiHead &head, std::string &error)
{
	std::set<std::string> seen;		// Lowercase names, to find duplicates.
	std::size_t start = 0;
	while (true)
	{
		std::size_t end = output.find('\n', start);
		if (end == std::string::npos)
			return fail(error, output.size() > CGI_MAX_HEAD ? "CGI head too large"
				: "no blank line after the CGI headers");
		if (end + 1 > CGI_MAX_HEAD)
			return fail(error, "CGI head too large");
		std::string line = cutLine(output, start, end);
		start = end + 1;
		if (line.empty())
		{
			head.bodyStart = start;
			return true;
		}
		if (!parseHeaderLine(line, head, seen, error))
			return false;
	}
}

// The rules about Status, Location, Content-Type and Content-Length together.
static bool checkHead(CgiHead &head, std::size_t bodySize, std::string &error)
{
	if (head.hasContentLength && head.status == 204)
		return fail(error, "204 must not have a Content-Length");
	if (head.hasContentLength && !lengthMatches(head.contentLength, bodySize))
		return fail(error, "Content-Length " + head.contentLength + " but the body has "
			+ std::to_string(bodySize) + " bytes");

	if (head.hasLocation)
	{
		if (head.location.empty())
			return fail(error, "empty Location");
		if (!head.hasStatus)
		{
			if (head.location[0] == '/')
				return fail(error, "local redirect (Location without Status) is not supported");
			if (!isAbsoluteHttpUrl(head.location))
				return fail(error, "invalid Location '" + head.location + "'");
			if (bodySize > 0)
				return fail(error, "Location without Status must not have a body");
			head.status = 302;
			return true;
		}
		if (isRedirectStatus(head.status))
		{
			if (!isAbsoluteHttpUrl(head.location) && head.location[0] != '/')
				return fail(error, "invalid Location '" + head.location + "'");
			if (bodySize > 0 && !head.hasContentType)
				return fail(error, "redirect body without Content-Type");
			return true;
		}
		if (head.status != 201)
			return fail(error, "Location with status " + std::to_string(head.status));
	}
	else if (isRedirectStatus(head.status))
		return fail(error, "status " + std::to_string(head.status) + " without Location");

	if (head.status == 204)
	{
		if (bodySize > 0)
			return fail(error, "204 must not have a body");
		return true;
	}
	if (!head.hasContentType)
		return fail(error, "no Content-Type");
	return true;
}

bool parseCgiOutput(std::string &output, Response &response, std::string &error)
{
	if (output.size() > CGI_MAX_OUTPUT)
		return fail(error, "CGI output too large");
	CgiHead head;
	if (!parseHead(output, head, error) || !checkHead(head, output.size() - head.bodyStart, error))
		return false;

	// Nothing was changed until here, so a failure leaves output and response
	// as they were. erase() shifts the body in place: no second copy of it.
	Response result;
	result.status = head.status;
	result.headers = std::move(head.headers);
	result.body = std::move(output);
	result.body.erase(0, head.bodyStart);
	output.clear();
	response = std::move(result);
	return true;
}
