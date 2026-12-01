#include <iostream>
#include <string>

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

int main()
{
	testMatchesWholeFolder();
	testMatchLocation();
	testRootFor();
	testResolvePath();
	testWithParser();
	if (failures > 0)
	{
		std::cout << failures << " failed\n";
		return 1;
	}
	std::cout << "all passed\n";
	return 0;
}
