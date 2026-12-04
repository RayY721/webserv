#include <iostream>
#include <string>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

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

// Like checkText, for yes/no answers.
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

// Writes a test file with exactly these bytes. Returns false if it can't.
static bool writeFile(const std::string& path, const std::string& data)
{
	int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd == -1)
		return false;
	ssize_t written = write(fd, data.data(), data.size());
	close(fd);
	return written == static_cast<ssize_t>(data.size());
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
	checkText("bmp: NGINX's own type", contentTypeFor("www/a/pic.bmp"), "image/x-ms-bmp");
	checkText("docx: a long type", contentTypeFor("www/a/cv.docx"),
		"application/vnd.openxmlformats-officedocument.wordprocessingml.document");
	checkText("TIFF in upper case", contentTypeFor("www/a/SCAN.TIFF"), "image/tiff");
}

static void testReadWholeFile()
{
	std::string dir = "/tmp/static_file_test";
	mkdir(dir.c_str(), 0755);
	std::string content;

	writeFile(dir + "/hello.txt", "hello\n");
	check("text file",
		readWholeFile(dir + "/hello.txt", content) && content == "hello\n", true);

	// Like in an image: '\0' bytes in the middle must not cut the file.
	std::string binary("a\0b\0c", 5);
	writeFile(dir + "/zeros.bin", binary);
	check("'\\0' bytes are kept",
		readWholeFile(dir + "/zeros.bin", content) && content == binary, true);

	// Bigger than the 4096-byte buffer: read in several pieces.
	std::string big(10000, 'x');
	big[9999] = 'y';
	writeFile(dir + "/big.txt", big);
	check("bigger than the buffer",
		readWholeFile(dir + "/big.txt", content) && content == big, true);

	writeFile(dir + "/empty.txt", "");
	content = "old";
	check("empty file: content is cleared",
		readWholeFile(dir + "/empty.txt", content) && content.empty(), true);

	check("missing file", readWholeFile(dir + "/missing.txt", content), false);
	check("a folder", readWholeFile(dir, content), false);

	// Note: as root this case can't fail, because root can read anything.
	writeFile(dir + "/secret.txt", "no");
	    // root can read anything: this check only makes sense for other users
    if (geteuid() != 0)
    {
        chmod((dir + "/secret.txt").c_str(), 0000);
        check("no read permission", readWholeFile(dir + "/secret.txt", content), false);
        chmod((dir + "/secret.txt").c_str(), 0644);
    }
}

static void testCheckFile()
{
	std::string dir = "/tmp/static_check_test";
	mkdir(dir.c_str(), 0755);

	writeFile(dir + "/page.html", "<h1>hi</h1>");
	check("a readable file: Ok", checkFile(dir + "/page.html") == FileCheck::Ok, true);
	check("missing: NotFound", checkFile(dir + "/missing.html") == FileCheck::NotFound, true);
	check("a folder: Folder", checkFile(dir) == FileCheck::Folder, true);
	check("a folder with a final '/': Folder", checkFile(dir + "/") == FileCheck::Folder, true);
	check("a file inside a file: NotFound",
		checkFile(dir + "/page.html/x") == FileCheck::NotFound, true);

	// Not regular files: never opened, so they can't block or flood the server.
	unlink((dir + "/pipe").c_str());
	mkfifo((dir + "/pipe").c_str(), 0644);
	check("a FIFO: NotFound", checkFile(dir + "/pipe") == FileCheck::NotFound, true);
	check("a device (/dev/zero): NotFound", checkFile("/dev/zero") == FileCheck::NotFound, true);

	// stat() follows symlinks: what counts is what they point to.
	unlink((dir + "/link").c_str());
	bool made = symlink((dir + "/page.html").c_str(), (dir + "/link").c_str()) == 0;
	check("a symlink to a file: Ok", made && checkFile(dir + "/link") == FileCheck::Ok, true);
	unlink((dir + "/zero").c_str());
	made = symlink("/dev/zero", (dir + "/zero").c_str()) == 0;
	check("a symlink to a device: NotFound",
		made && checkFile(dir + "/zero") == FileCheck::NotFound, true);

	// Note: as root these two can't work, because root can read anything.
	writeFile(dir + "/secret.txt", "no");
	chmod((dir + "/secret.txt").c_str(), 0000);
	check("no read permission: Forbidden",
		checkFile(dir + "/secret.txt") == FileCheck::Forbidden, true);
	chmod((dir + "/secret.txt").c_str(), 0644);

	// root can enter any folder: this check only makes sense for other users
    if (geteuid() != 0)
    {
        mkdir((dir + "/locked").c_str(), 0755);
        writeFile(dir + "/locked/a.txt", "a");
        chmod((dir + "/locked").c_str(), 0000);
        check("locked folder on the way: Forbidden",
                checkFile(dir + "/locked/a.txt") == FileCheck::Forbidden, true);
        chmod((dir + "/locked").c_str(), 0755);
    }
	// A symlink loop (loop1 -> loop2 -> loop1): stat() fails with ELOOP.
	unlink((dir + "/loop1").c_str());
	unlink((dir + "/loop2").c_str());
	made = symlink((dir + "/loop2").c_str(), (dir + "/loop1").c_str()) == 0
		&& symlink((dir + "/loop1").c_str(), (dir + "/loop2").c_str()) == 0;
	check("a symlink loop: Forbidden, like NGINX",
		made && checkFile(dir + "/loop1") == FileCheck::Forbidden, true);
}

int main()
{
	testExtensionOf();
	testContentTypeFor();
	testReadWholeFile();
	testCheckFile();
	if (failures > 0)
	{
		std::cout << failures << " failed\n";
		return 1;
	}
	std::cout << "all passed\n";
	return 0;
}
