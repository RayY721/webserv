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

static void testMatchesWholeFolder()
{
	check("/index.html is in /", matchesWholeFolder("/index.html", "/"), true);
	check("/img is not in /images", matchesWholeFolder("/img", "/images"), false);
	check("/ is not in /images", matchesWholeFolder("/", "/images"), false);
	check("/images is in /images", matchesWholeFolder("/images", "/images"), true);
	check("/images/ is in /images", matchesWholeFolder("/images/", "/images"), true);
	check("/images/a.png is in /images", matchesWholeFolder("/images/a.png", "/images"), true);
	check("/images-old/a.png is not in /images", matchesWholeFolder("/images-old/a.png", "/images"), false);
	check("/photos is not in /images", matchesWholeFolder("/photos", "/images"), false);
	check("/photos/a.png is not in /images", matchesWholeFolder("/photos/a.png", "/images"), false);
}

int main()
{
	testMatchesWholeFolder();
	if (failures > 0)
	{
		std::cout << failures << " failed\n";
		return 1;
	}
	std::cout << "all passed\n";
	return 0;
}