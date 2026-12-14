#include <iostream>
#include <map>
#include <string>

#include "CgiOutput.hpp"

// Test for C9: parseCgiOutput on CGI outputs given as strings (no pipes, no child).
// Build: make cgi_output_test   Run: ./cgi_output_test   (exit 0 = all passed)

using Headers = std::map<std::string, std::string>;

static int failures = 0;

static void check(const std::string& what, bool ok, const std::string& detail = "")
{
	if (ok)
		std::cout << "PASS  " << what << "\n";
	else
	{
		std::cout << "FAIL  " << what;
		if (!detail.empty())
			std::cout << ": " << detail;
		std::cout << "\n";
		failures++;
	}
}

static std::string show(const Headers& headers)
{
	std::string text;
	for (const auto& h : headers)
		text += "[" + h.first + ": " + h.second + "]";
	return text;
}

// The output parses, into exactly this status, these headers and this body.
static void accepts(const std::string& what, const std::string& text, int status,
	const Headers& headers, const std::string& body)
{
	std::string output = text;
	Response response;
	std::string error;
	bool ok = parseCgiOutput(output, response, error);
	check(what + ": accepted", ok, error);
	if (!ok)
		return;
	check(what + ": status " + std::to_string(status), response.status == status,
		"got " + std::to_string(response.status));
	check(what + ": headers", response.headers == headers,
		"got " + show(response.headers) + ", expected " + show(headers));
	check(what + ": body", response.body == body,
		"got " + std::to_string(response.body.size()) + " bytes");
	check(what + ": output left empty, no filePath", output.empty() && response.filePath.empty());
}

// The output is refused, and output and response are left as they were.
static void rejects(const std::string& what, const std::string& text)
{
	std::string output = text;
	Response response;
	response.status = 418;
	response.headers["X-Old"] = "kept";
	response.body = "old body";
	std::string error;
	bool ok = parseCgiOutput(output, response, error);
	check(what + ": rejected", !ok);
	check(what + ": has an error message", ok || !error.empty());
	check(what + ": output and response unchanged", output == text && response.status == 418
		&& response.headers == Headers{{"X-Old", "kept"}} && response.body == "old body");
}

static const Headers HTML = {{"Content-Type", "text/html"}};

static void testBasics()
{
	accepts("no Status means 200", "Content-Type: text/html\r\n\r\n<p>hi</p>", 200, HTML, "<p>hi</p>");
	accepts("Status with a phrase", "Status: 404 Not Found\r\nContent-Type: text/html\r\n\r\nnope",
		404, HTML, "nope");
	accepts("bare Status", "Status: 500\r\nContent-Type: text/html\r\n\r\nx", 500, HTML, "x");
	accepts("tab before the phrase", "Status: 201\tCreated\r\nContent-Type: text/html\r\n\r\n",
		201, HTML, "");
	accepts("LF line endings", "Status: 200 OK\nContent-Type: text/html\n\nhi", 200, HTML, "hi");
	accepts("mixed line endings", "Status: 200\nContent-Type: text/html\r\n\nhi", 200, HTML, "hi");
	accepts("names in any case, casing kept", "STATUS: 403\r\ncontent-TYPE: text/plain\r\n\r\nno",
		403, {{"content-TYPE", "text/plain"}}, "no");
	accepts("spaces and tabs around a value", "Content-Type: \t text/html \t\r\n\r\n", 200, HTML, "");
	accepts("tab inside a value", "Content-Type: text/html\r\nX-A: a\tb\r\n\r\n", 200,
		{{"Content-Type", "text/html"}, {"X-A", "a\tb"}}, "");
	accepts("other headers are forwarded",
		"Content-Type: text/html\r\nSet-Cookie: a=1\r\nCache-Control: no-cache\r\n\r\n", 200,
		{{"Content-Type", "text/html"}, {"Set-Cookie", "a=1"}, {"Cache-Control", "no-cache"}}, "");

	const std::string binary("a\0b\r\n\r\nc\n", 9);
	accepts("binary body kept byte for byte", "Content-Type: application/octet-stream\n\n" + binary,
		200, {{"Content-Type", "application/octet-stream"}}, binary);
	accepts("empty value", "Content-Type: text/html\r\nX-Empty:\r\n\r\n", 200,
		{{"Content-Type", "text/html"}, {"X-Empty", ""}}, "");
}

static void testHeaderErrors()
{
	rejects("empty output", "");
	rejects("no blank line", "Content-Type: text/html\r\n");
	rejects("no newline at all", "Content-Type: text/html");
	rejects("Status line alone, no blank line", "Status: 200 OK\r\n");
	rejects("no Content-Type", "Status: 200\r\n\r\nhi");
	rejects("no Content-Type, empty body", "\r\n");
	rejects("line without ':'", "Content-Type: text/html\r\nnonsense\r\n\r\n");
	rejects("folded line", "Content-Type: text/html\r\nX-A: a\r\n b\r\n\r\n");
	rejects("space in the name", "Content Type: text/html\r\n\r\n");
	rejects("space before the colon", "Content-Type : text/html\r\n\r\n");
	rejects("empty name", ": x\r\nContent-Type: text/html\r\n\r\n");
	rejects("control character in a value", "Content-Type: text/html\r\nX-A: a\x01" "b\r\n\r\n");
	rejects("CR inside a value", "Content-Type: text/html\r\nX-A: a\rb\r\n\r\n");
	rejects("DEL in a value", "Content-Type: text/html\r\nX-A: a\x7f\r\n\r\n");
	rejects("two Set-Cookie", "Content-Type: text/html\r\nSet-Cookie: a=1\r\nSet-Cookie: b=2\r\n\r\n");
	rejects("duplicate in another case", "Content-Type: text/html\r\nX-A: 1\r\nx-a: 2\r\n\r\n");
	rejects("two Status", "Status: 200\r\nStatus: 404\r\nContent-Type: text/html\r\n\r\n");
	rejects("Transfer-Encoding", "Content-Type: text/html\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n");
}

static void testStatus()
{
	accepts("Status 200", "Status: 200\r\nContent-Type: text/html\r\n\r\n", 200, HTML, "");
	accepts("Status 599", "Status: 599\r\nContent-Type: text/html\r\n\r\n", 599, HTML, "");
	for (const char *bad : {"199", "600", "100 Continue", "101", "205", "304", "20", "2000",
		"abc", "", "20x", "200OK", " "})
		rejects(std::string("Status '") + bad + "'", std::string("Status: ") + bad + "\r\nContent-Type: text/html\r\n\r\n");
}

static void testContentLength()
{
	accepts("Content-Length matches, not forwarded", "Content-Type: text/html\r\nContent-Length: 2\r\n\r\nhi",
		200, HTML, "hi");
	accepts("Content-Length with leading zeros", "Content-Type: text/html\r\nContent-Length: 002\r\n\r\nhi",
		200, HTML, "hi");
	accepts("Content-Length 0, empty body", "Content-Type: text/html\r\nContent-Length: 0\r\n\r\n",
		200, HTML, "");
	rejects("Content-Length too big", "Content-Type: text/html\r\nContent-Length: 3\r\n\r\nhi");
	rejects("Content-Length too small", "Content-Type: text/html\r\nContent-Length: 1\r\n\r\nhi");
	rejects("Content-Length not digits", "Content-Type: text/html\r\nContent-Length: 2x\r\n\r\nhi");
	rejects("Content-Length negative", "Content-Type: text/html\r\nContent-Length: -2\r\n\r\nhi");
	rejects("Content-Length empty", "Content-Type: text/html\r\nContent-Length:\r\n\r\nhi");
	rejects("Content-Length overflow",
		"Content-Type: text/html\r\nContent-Length: 9223372036854775808\r\n\r\nhi");
}

static void testNoContent()
{
	accepts("204 without Content-Type", "Status: 204 No Content\r\n\r\n", 204, {}, "");
	accepts("204 with Content-Type", "Status: 204\r\nContent-Type: text/html\r\n\r\n", 204, HTML, "");
	rejects("204 with a body", "Status: 204\r\n\r\nx");
	rejects("204 with Content-Length 0", "Status: 204\r\nContent-Length: 0\r\n\r\n");
	rejects("204 without the blank line", "Status: 204\r\n");
}

static void testRedirects()
{
	accepts("absolute Location, no Status: 302", "Location: http://example.com/a\r\n\r\n", 302,
		{{"Location", "http://example.com/a"}}, "");
	accepts("https and scheme in any case", "Location: HTTPS://example.com\r\n\r\n", 302,
		{{"Location", "HTTPS://example.com"}}, "");
	rejects("Location /path alone (local redirect)", "Location: /other\r\n\r\n");
	rejects("Location not a URL nor a path", "Location: other\r\n\r\n");
	rejects("Location 'http://' only", "Location: http://\r\n\r\n");
	rejects("no Status, Location and a body",
		"Location: http://example.com\r\nContent-Type: text/html\r\n\r\nmoved");
	rejects("empty Location", "Location:\r\n\r\n");

	for (int code : {301, 302, 303, 307, 308})
	{
		const std::string status = "Status: " + std::to_string(code) + "\r\n";
		accepts(std::to_string(code) + " with /path", status + "Location: /new\r\n\r\n", code,
			{{"Location", "/new"}}, "");
		accepts(std::to_string(code) + " with URL and body", status
			+ "Location: http://example.com\r\nContent-Type: text/html\r\n\r\nmoved", code,
			{{"Location", "http://example.com"}, {"Content-Type", "text/html"}}, "moved");
		rejects(std::to_string(code) + " without Location", status + "Content-Type: text/html\r\n\r\n");
		rejects(std::to_string(code) + " body without Content-Type", status + "Location: /new\r\n\r\nx");
		rejects(std::to_string(code) + " invalid Location", status + "Location: new\r\n\r\n");
	}

	accepts("201 with Location", "Status: 201 Created\r\nLocation: /items/1\r\nContent-Type: text/plain\r\n\r\nok",
		201, {{"Location", "/items/1"}, {"Content-Type", "text/plain"}}, "ok");
	rejects("201 with Location, no Content-Type", "Status: 201\r\nLocation: /items/1\r\n\r\n");
	rejects("Location with 200", "Status: 200\r\nLocation: /a\r\nContent-Type: text/html\r\n\r\n");
	rejects("Location with 404", "Status: 404\r\nLocation: /a\r\nContent-Type: text/html\r\n\r\n");
	rejects("Location with 300", "Status: 300\r\nLocation: /a\r\nContent-Type: text/html\r\n\r\n");
}

static void testDroppedHeaders()
{
	accepts("hop-by-hop headers dropped",
		"Content-Type: text/html\r\nConnection: keep-alive\r\nKeep-Alive: timeout=5\r\n"
		"Proxy-Connection: close\r\nTE: trailers\r\nTrailer: X\r\nUpgrade: h2c\r\n\r\nhi",
		200, HTML, "hi");
}

static void testLimits()
{
	// A head of exactly CGI_MAX_HEAD bytes, its blank line included.
	const std::string start = "Content-Type: text/html\r\nX-Pad: ";
	const std::string end = "\r\n\r\n";
	const std::string pad(CGI_MAX_HEAD - start.size() - end.size(), 'a');
	const std::string body(CGI_MAX_HEAD * 2, 'b');
	accepts("head of exactly the limit", start + pad + end + body, 200,
		{{"Content-Type", "text/html"}, {"X-Pad", pad}}, body);
	rejects("head one byte over the limit", start + pad + "a" + end);
	rejects("long head without a newline", "Content-Type: " + std::string(CGI_MAX_HEAD, 'a'));

	// CGI_MAX_OUTPUT itself: 128 MiB strings, built once each.
	std::string atLimit = "Content-Type: text/plain\n\n";
	const std::size_t headSize = atLimit.size();
	atLimit.resize(CGI_MAX_OUTPUT, 'c');
	std::string output = atLimit;
	Response response;
	std::string error;
	check("output of exactly the limit is accepted", parseCgiOutput(output, response, error)
		&& response.body.size() == CGI_MAX_OUTPUT - headSize, error);

	output = atLimit + "c";
	check("output one byte over the limit is rejected", !parseCgiOutput(output, response, error)
		&& output.size() == CGI_MAX_OUTPUT + 1);
}

int main()
{
	testBasics();
	testHeaderErrors();
	testStatus();
	testContentLength();
	testNoContent();
	testRedirects();
	testDroppedHeaders();
	testLimits();
	std::cout << (failures == 0 ? "All passed\n" : std::to_string(failures) + " failed\n");
	return failures == 0 ? 0 : 1;
}
