#include <iostream>
#include <string>

#include "Router.hpp"

// Test for B6a, without network: calls the router functions with
// hand-written paths and checks every answer.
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

// Adds one location to a hand-filled server, like the config parser would.
static void addLocation(ServerConfig& server, const std::string& path, const std::string& root)
{
	LocationConfig loc;
	loc.path = path;
	loc.root = root;
	server.locations.push_back(loc);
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

int main()
{
	testMatchesWholeFolder();
	testMatchLocation();
	if (failures > 0)
	{
		std::cout << failures << " failed\n";
		return 1;
	}
	std::cout << "all passed\n";
	return 0;
}
