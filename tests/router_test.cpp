#include <iostream>
#include <string>
#include <vector>

#include "RequestHandler.hpp"
#include "Router.hpp"
#include "RequestParser.hpp"

// Test for B6a, without network: calls the router functions with
// hand-written paths and configs, and checks every answer.
// Build: make router_test   Run: ./router_test   (exit code 0 = all passed)

static int failures = 0;

// Prints one result, and counts it if it is wrong.
static void check(const std::string& what, bool got, bool expected)
{
	if (got == expected)
		std::cout << "PASS  " << what << "\n";
	else
	{
		std::cout << "FAIL  " << what << "\n";
		failures++;
	}
}

// Like check, but for text. On a failure it also prints what came out.
static void checkText(const std::string& what, const std::string& got, const std::string& expected)
{
	if (got == expected)
		std::cout << "PASS  " << what << "\n";
	else
	{
		std::cout << "FAIL  " << what << ": got \"" << got << "\", expected \"" << expected << "\"\n";
		failures++;
	}
}

// One location, like the config parser would fill it.
// The path is written without a final '/', as the C2 contract says.
static LocationConfig makeLocation(const std::string& path, const std::string& root)
{
	LocationConfig loc;
	loc.path = path;
	loc.root = root;
	return loc;
}

// Adds one location to a hand-filled server.
static void addLocation(ServerConfig& server, const std::string& path, const std::string& root)
{
	server.locations.push_back(makeLocation(path, root));
}

// The path of the location that matchLocation picks, or "none" if it picks nothing.
static std::string matchedPath(const std::string& path, const ServerConfig& server)
{
	const LocationConfig* loc = matchLocation(path, server);
	if (loc == nullptr)
		return "none";
	return loc->path;
}

static void testMatchesWholeFolder()
{
	check("/index.html is in /", matchesWholeFolder("/index.html", "/"), true);
	check("/img is not in /images", matchesWholeFolder("/img", "/images"), false);
	check("/ is not in /images", matchesWholeFolder("/", "/images"), false);
	check("/images is in /images", matchesWholeFolder("/images", "/images"), true);
	check("/images/ is in /images", matchesWholeFolder("/images/", "/images"), true);
	check("/images/a.png is in /images", matchesWholeFolder("/images/a.png", "/images"), true);
	check("/images-old/a.png is not in /images", matchesWholeFolder("/images-old/a.png", "/images"), false);
	check("/images.png is not in /images", matchesWholeFolder("/images.png", "/images"), false);
	check("/Images/a.png is not in /images", matchesWholeFolder("/Images/a.png", "/images"), false);
}

static void testMatchLocation()
{
	// Locations not in order on purpose: the longest match must win anyway.
	ServerConfig server;
	addLocation(server, "/images", "www/img");
	addLocation(server, "/", "www/site-a");
	addLocation(server, "/images/icons", "www/icons");
	addLocation(server, "/docs", "www/docs");

	checkText("/index.html -> /", matchedPath("/index.html", server), "/");
	checkText("/images/a.png -> /images", matchedPath("/images/a.png", server), "/images");
	checkText("/images -> /images", matchedPath("/images", server), "/images");
	checkText("/images/icons/x.svg -> /images/icons", matchedPath("/images/icons/x.svg", server), "/images/icons");
	checkText("/images-old/a.png -> /", matchedPath("/images-old/a.png", server), "/");
	checkText("/docs -> /docs", matchedPath("/docs", server), "/docs");
	checkText("/documents/a -> /", matchedPath("/documents/a", server), "/");

	// A hand-filled server without "location /": some paths match nothing.
	ServerConfig noRoot;
	addLocation(noRoot, "/images", "www/img");
	checkText("/index.html -> none", matchedPath("/index.html", noRoot), "none");

	// The last folder only starts like a longer location: the shorter one wins.
	ServerConfig nested;
	addLocation(nested, "/a", "www/a");
	addLocation(nested, "/a/b", "www/b");
	checkText("/a/bc -> /a", matchedPath("/a/bc", nested), "/a");

	ServerConfig onlyRoot;
	addLocation(onlyRoot, "/", "www/site-a");
	checkText("/ -> /", matchedPath("/", onlyRoot), "/");
}

static void testRootFor()
{
	ServerConfig server;
	server.root = "www/site-a";
	checkText("own root", rootFor(makeLocation("/recipes", "/home/lucho/recipes"), server), "/home/lucho/recipes");
	checkText("no root: the server's", rootFor(makeLocation("/docs", ""), server), "www/site-a");

	// Never empty: an empty root would turn "/etc/passwd" into an absolute path.
	ServerConfig emptyServer;
	emptyServer.root = "";
	checkText("no root anywhere: .", rootFor(makeLocation("/docs", ""), emptyServer), ".");
}

static void testResolvePath()
{
	ServerConfig server;
	server.root = "www/site-a";

	// The subject's example: the location's prefix is replaced by its root.
	LocationConfig kapouet = makeLocation("/kapouet", "/tmp/www");
	checkText("subject: /kapouet/pouic/toto/pouet",
		resolvePath("/kapouet/pouic/toto/pouet", kapouet, server), "/tmp/www/pouic/toto/pouet");

	LocationConfig recipes = makeLocation("/recipes", "/home/lucho/recipes");
	checkText("/recipes/tortilla.html",
		resolvePath("/recipes/tortilla.html", recipes, server), "/home/lucho/recipes/tortilla.html");
	checkText("/recipes: the folder itself",
		resolvePath("/recipes", recipes, server), "/home/lucho/recipes");
	checkText("/recipes/: the folder, with its '/'",
		resolvePath("/recipes/", recipes, server), "/home/lucho/recipes/");

	LocationConfig slashRoot = makeLocation("/recipes", "/home/lucho/recipes/");
	checkText("root ending in '/': no '//'",
		resolvePath("/recipes/tortilla.html", slashRoot, server), "/home/lucho/recipes/tortilla.html");

	LocationConfig site = makeLocation("/", "www/site-a");
	checkText("location /: nothing removed",
		resolvePath("/index.html", site, server), "www/site-a/index.html");
	checkText("location /, path /",
		resolvePath("/", site, server), "www/site-a/");

	LocationConfig diskRoot = makeLocation("/x", "/");
	checkText("root /: no '//'", resolvePath("/x/etc", diskRoot, server), "/etc");

	// No root of its own: the whole path goes after the server's root, like NGINX.
	LocationConfig uploads = makeLocation("/uploads", "");
	checkText("no own root: whole path",
		resolvePath("/uploads/a.txt", uploads, server), "www/site-a/uploads/a.txt");

	// Both roots empty: never the root of the disk.
	ServerConfig emptyServer;
	emptyServer.root = "";
	checkText("no root anywhere: not /etc/passwd",
		resolvePath("/etc/passwd", makeLocation("/", ""), emptyServer), "./etc/passwd");
}

// Sends a request through the real request parser and then the router,
// like the server will. Returns the file on disk, or "error N" if the
// parser rejects the request.
static std::string fileFor(const std::string& target, const ServerConfig& server)
{
	std::string buffer = "GET " + target + " HTTP/1.1\r\nHost: localhost\r\n\r\n";
	Request req;
	int errorStatus = 0;
	ParseStatus status = parseRequestHead(buffer, req, errorStatus);
	if (status != ParseStatus::Done)
		return "error " + std::to_string(errorStatus);

	const LocationConfig* loc = matchLocation(req.path, server);
	if (loc == nullptr)
		return "none";
	return resolvePath(req.path, *loc, server);
}

// B6a's Done when: a URI with "../" never resolves outside the root.
// The parser cleans the path first, so the router only sees where it really points.
static void testWithParser()
{
	ServerConfig server;
	server.root = "www/site-a";
	addLocation(server, "/", "");
	addLocation(server, "/images", "www/img");

	checkText("/images/../secret leaves /images",
		fileFor("/images/../secret", server), "www/site-a/secret");
	checkText("/images/%2e%2e/secret leaves /images",
		fileFor("/images/%2e%2e/secret", server), "www/site-a/secret");
	checkText("/images/./cats//1.png is cleaned",
		fileFor("/images/./cats//1.png", server), "www/img/cats/1.png");
	checkText("the query is not part of the file",
		fileFor("/images/a.png?x=1", server), "www/img/a.png");
	checkText("/../etc/passwd is refused",
		fileFor("/../etc/passwd", server), "error 400");
	checkText("/images/../../etc/passwd is refused",
		fileFor("/images/../../etc/passwd", server), "error 400");
}

// More edge cases for the location of a path.
static void testMatchLocationEdgeCases()
{
	ServerConfig server;
	addLocation(server, "/a", "www/a");
	addLocation(server, "/a/b", "www/ab");
	addLocation(server, "/a/b/c", "www/abc");
	addLocation(server, "/a.b", "www/dot");
	addLocation(server, "/fav.ico", "www/icon.ico");

	checkText("/a/ -> /a", matchedPath("/a/", server), "/a");
	checkText("/a/b/ -> /a/b", matchedPath("/a/b/", server), "/a/b");
	checkText("/a/b/cd -> /a/b", matchedPath("/a/b/cd", server), "/a/b");
	checkText("/a/b/c/d/e -> /a/b/c", matchedPath("/a/b/c/d/e", server), "/a/b/c");
	checkText("/x/a/b -> none: not at the start", matchedPath("/x/a/b", server), "none");
	checkText("/aXb -> none: '.' is not a wildcard", matchedPath("/aXb", server), "none");
	checkText("/a.b/x -> /a.b", matchedPath("/a.b/x", server), "/a.b");
	checkText("/a\\b -> none: '\\' is not a '/'", matchedPath("/a\\b", server), "none");
	checkText("/fav.ico -> /fav.ico: a location can be a file", matchedPath("/fav.ico", server), "/fav.ico");
	checkText("/fav.ico.bak -> none", matchedPath("/fav.ico.bak", server), "none");
	checkText("/ -> none", matchedPath("/", server), "none");

	ServerConfig empty;
	checkText("no locations at all: none", matchedPath("/a", empty), "none");

	// A byte above 127 (UTF-8) is compared like any other.
	ServerConfig utf8;
	addLocation(utf8, "/a\xc3\xb1o", "www/year");
	checkText("UTF-8 location", matchedPath("/a\xc3\xb1o/x", utf8), "/a\xc3\xb1o");
	checkText("half of a UTF-8 letter -> none", matchedPath("/a\xc3", utf8), "none");
}

// More edge cases for the file on disk.
static void testResolvePathEdgeCases()
{
	ServerConfig server;
	server.root = "www/site-a/";
	ServerConfig manySlashes;
	manySlashes.root = "www/site-a//";
	LocationConfig rootLoc = makeLocation("/", "");

	checkText("server root ending in '/': no '//'", resolvePath("/x", rootLoc, server), "www/site-a/x");
	checkText("server root ending in '//': no '//'", resolvePath("/x", rootLoc, manySlashes), "www/site-a/x");
	checkText("location root ending in '//': no '//'",
		resolvePath("/r/x", makeLocation("/r", "/srv//"), server), "/srv/x");
	checkText("root //: no '//'", resolvePath("/r/x", makeLocation("/r", "//"), server), "/x");
	checkText("root / with nothing after the prefix", resolvePath("/r", makeLocation("/r", "/"), server), "/");
	checkText("root . ", resolvePath("/r/x", makeLocation("/r", "."), server), "./x");
	checkText("own location / wins over the server's root",
		resolvePath("/x", makeLocation("/", "www/own"), server), "www/own/x");
	checkText("the prefix is removed only once",
		resolvePath("/r/r/x", makeLocation("/r", "www/r"), server), "www/r/r/x");
	checkText("two-folder prefix", resolvePath("/a/b/x", makeLocation("/a/b", "www"), server), "www/x");
	checkText("a location that is a file",
		resolvePath("/fav.ico", makeLocation("/fav.ico", "www/icon.ico"), server), "www/icon.ico");
	checkText("no own root, path is the location",
		resolvePath("/up", makeLocation("/up", ""), server), "www/site-a/up");
	checkText("no own root, the final '/' stays",
		resolvePath("/up/", makeLocation("/up", ""), server), "www/site-a/up/");

	// The longest path the parser lets through is about 8 KB.
	std::string longName(8000, 'a');
	checkText("very long path", resolvePath("/r/" + longName, makeLocation("/r", "www"), server), "www/" + longName);
}

// Attacks and odd targets, through the real request parser.
static void testWithParserEdgeCases()
{
	ServerConfig server;
	server.root = "www/site-a";
	addLocation(server, "/", "");
	addLocation(server, "/images", "www/img");
	addLocation(server, "/private", "www/private");

	// Another way to write a protected folder must not skip its location.
	checkText("/%70rivate/x is /private", fileFor("/%70rivate/x", server), "www/private/x");
	checkText("//private/x is /private", fileFor("//private/x", server), "www/private/x");
	checkText("/./private/x is /private", fileFor("/./private/x", server), "www/private/x");
	checkText("/images/../private/x is /private", fileFor("/images/../private/x", server), "www/private/x");
	checkText("/private%2Fx is /private", fileFor("/private%2Fx", server), "www/private/x");
	checkText("/images%2F..%2Fprivate/x is /private", fileFor("/images%2F..%2Fprivate/x", server), "www/private/x");
	checkText("full URL is /private", fileFor("http://h/private/x", server), "www/private/x");

	checkText("/images/.. is /", fileFor("/images/..", server), "www/site-a/");
	checkText("/images/. is /images/", fileFor("/images/.", server), "www/img/");
	checkText("/images// is /images/", fileFor("/images//", server), "www/img/");
	checkText("/images/a/../../x leaves /images", fileFor("/images/a/../../x", server), "www/site-a/x");
	checkText("... is a normal name", fileFor("/images/.../x", server), "www/img/.../x");
	checkText("..a is a normal name", fileFor("/images/..a", server), "www/img/..a");
	checkText("'\\' does not go up", fileFor("/images/..\\x", server), "www/img/..\\x");

	// %25 is '%': decoded once, so "%252e" is the name "%2e", not a dot.
	checkText("%252e%252e is decoded only once", fileFor("/images/%252e%252e/x", server), "www/img/%2e%2e/x");
	checkText("%3F is part of the name, not a query", fileFor("/images/a%3Fb", server), "www/img/a?b");
	checkText("%23 is part of the name", fileFor("/images/a%23b", server), "www/img/a#b");
	checkText("%20 is a space", fileFor("/images/a%20b", server), "www/img/a b");
	checkText("'+' stays '+'", fileFor("/images/a+b", server), "www/img/a+b");
	checkText("'..' in the query is not a path", fileFor("/images/a?/../../x", server), "www/img/a");
	checkText("'#' ends the path", fileFor("/images/a#/../../x", server), "www/img/a");

	checkText("%00 is refused", fileFor("/images/a%00.png", server), "error 400");
	checkText("bad %XX is refused", fileFor("/images/%zz", server), "error 400");
	checkText("/%2e%2e/%2e%2e/etc/passwd is refused", fileFor("/%2e%2e/%2e%2e/etc/passwd", server), "error 400");
	checkText("/..%2f..%2fetc/passwd is refused", fileFor("/..%2f..%2fetc/passwd", server), "error 400");
	checkText("/images/..%2f../etc/passwd is refused", fileFor("/images/..%2f../etc/passwd", server), "error 400");
}

// The location of a path, found in another way to compare with matchLocation:
// removes the last folder until what is left is the path of a location.
static std::string slowMatch(std::string path, const ServerConfig& server)
{
	while (true)
	{
		for (std::size_t i = 0; i < server.locations.size(); i++)
			if (server.locations[i].path == path)
				return path;
		if (path == "/" || path.empty())
			return "none";
		std::size_t slash = path.rfind('/');
		path = path.substr(0, slash);
		if (path.empty())
			path = "/";
	}
}

// True if file is root itself or is inside it, without ".." or "//".
static bool isInside(const std::string& file, const std::string& root)
{
	if (file.find("//") != std::string::npos || (file + "/").find("/../") != std::string::npos)
		return false;
	if (file == root)
		return true;
	return file.substr(0, root.size() + 1) == root + "/";
}

// Every target made of up to 4 of these parts (11110 targets): the router must agree with
// slowMatch, and the file must always be inside the root of its location.
static void testEveryCombination()
{
	ServerConfig server;
	server.root = "/srv/site";
	addLocation(server, "/", "");
	addLocation(server, "/a", "/srv/a");
	addLocation(server, "/a/b", "");
	addLocation(server, "/a/b/a", "/srv/aba");

	const std::vector<std::string> parts = {
		"/a", "/b", "/ab", "/..", "/.", "/", "/%2e%2e", "%2F", "/%61", "/..."};
	std::vector<std::string> targets = {""};
	std::size_t first = 0;	// Where the targets of the last length start.
	std::string wrong;		// The first target with a bad answer.
	int done = 0;
	for (int length = 1; length <= 4; length++)
	{
		std::size_t end = targets.size();
		for (; first < end; first++)
			for (std::size_t i = 0; i < parts.size(); i++)
				targets.push_back(targets[first] + parts[i]);
	}
	for (std::size_t i = 1; i < targets.size() && wrong.empty(); i++)
	{
		std::string buffer = "GET " + targets[i] + " HTTP/1.1\r\nHost: a\r\n\r\n";
		Request req;
		int errorStatus = 0;
		if (parseRequestHead(buffer, req, errorStatus) != ParseStatus::Done)
			continue;
		done++;
		const LocationConfig* loc = matchLocation(req.path, server);
		if (loc == nullptr || loc->path != slowMatch(req.path, server)
			|| !isInside(resolvePath(req.path, *loc, server), rootFor(*loc, server)))
			wrong = targets[i];
	}
	checkText("every combination of parts", wrong, "");
	check("most combinations reach the router", done > 5000, true);
}

// handleRequest, with the path that the parser gives.
static void testHandleRequest()
{
	ServerConfig server;
	Request req;
	req.method = Method::Get;
	req.path = "/a";
	check("no locations: 404", handleRequest(req, server).status == 404, true);

	addLocation(server, "/", "");
	// B6b reads the file from disk, so it must exist: C6's demo site.
    server.root = "www/site-a";
    req.path = "/index.html";
    check("with location /: 200", handleRequest(req, server).status == 200, true);

	// "/%3Cscript%3E" arrives decoded: it must not become a tag in an HTML page.
	req.path = "/<script>alert(1)</script>";
	Response response = handleRequest(req, server);
	bool html = response.headers["Content-Type"].find("text/html") == 0;
	bool hasTag = response.body.find("<script>") != std::string::npos;
	check("the path is not run as HTML (XSS)", html && hasTag, false);

	// The answers must not change the config.
	check("the config does not change", server.locations.size() == 1, true);
}

int main()
{
	testMatchesWholeFolder();
	testMatchLocation();
	testRootFor();
	testResolvePath();
	testWithParser();
	testMatchLocationEdgeCases();
	testResolvePathEdgeCases();
	testWithParserEdgeCases();
	testEveryCombination();
	testHandleRequest();
	if (failures > 0)
	{
		std::cout << failures << " failed\n";
		return 1;
	}
	std::cout << "all passed\n";
	return 0;
}
