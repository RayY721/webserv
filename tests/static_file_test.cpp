#include <iostream>
#include <string>

#include "StaticFile.hpp"

// Test for B6b, without network: calls the static file functions with
// hand-written paths and checks every answer.
// Build: make static_file_test   Run: ./static_file_test   (exit code 0 = all passed)

static int failures = 0;

// Prints one result, and counts it if it is wrong. On a failure it also prints what came out.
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

static void testExtensionOf()
{
	checkText("style.css", extensionOf("www/site-a/style.css"), "css");
	checkText("the last dot counts", extensionOf("www/a/photo.min.png"), "png");
	checkText("a dot in a folder is not an extension", extensionOf("www/v1.2/README"), "");
	checkText("no dot", extensionOf("www/site-a/Makefile"), "");
	checkText("a dot at the end", extensionOf("www/a/file."), "");
	checkText("a hidden file", extensionOf("www/a/.htaccess"), "htaccess");
	checkText("kept as written", extensionOf("www/a/IMAGE.PNG"), "PNG");
}

static void testContentTypeFor()
{
	checkText("html", contentTypeFor("www/site-a/index.html"), "text/html");
	checkText("css", contentTypeFor("www/site-a/style.css"), "text/css");
	checkText("png", contentTypeFor("www/site-a/image.png"), "image/png");
	checkText("jpg and jpeg", contentTypeFor("www/a/b.jpeg"), "image/jpeg");
	checkText("woff2", contentTypeFor("www/a/font.woff2"), "font/woff2");
	checkText("upper case, like NGINX", contentTypeFor("www/a/IMAGE.PNG"), "image/png");
	checkText("mixed case", contentTypeFor("www/a/Page.Html"), "text/html");
	checkText("unknown extension", contentTypeFor("www/a/notes.md"), "application/octet-stream");
	checkText("ttf, not in NGINX's list", contentTypeFor("www/a/font.ttf"), "application/octet-stream");
	checkText("no extension", contentTypeFor("www/site-a/Makefile"), "application/octet-stream");
	checkText("double extension: the last one", contentTypeFor("www/a/backup.tar.gz"), "application/octet-stream");
	checkText("a non-ASCII byte", contentTypeFor("www/a/caf\xc3\xa9.\xc3\x89"), "application/octet-stream");
}

int main()
{
	testExtensionOf();
	testContentTypeFor();
	if (failures > 0)
	{
		std::cout << failures << " failed\n";
		return 1;
	}
	std::cout << "all passed\n";
	return 0;
}
