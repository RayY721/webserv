#include <iostream>
#include <string>
#include <vector>

#include "Multipart.hpp"

// Test for B14a: parseMultipart on bodies given as strings (no server).
// Build: make multipart_test   Run: ./multipart_test   (exit 0 = all passed)

static int failures = 0;

static void check(const std::string& what, bool ok)
{
	if (ok)
		std::cout << "PASS  " << what << "\n";
	else
	{
		std::cout << "FAIL  " << what << "\n";
		failures++;
	}
}

static UploadedFile file(const std::string& filename, const std::string& content)
{
	UploadedFile result;
	result.filename = filename;
	result.content = content;
	return result;
}

static const std::string TYPE = "multipart/form-data; boundary=XYZ";

// A file part's headers and content, as a browser writes them (without the delimiters).
static std::string filePart(const std::string& filename, const std::string& content)
{
	return "Content-Disposition: form-data; name=\"file\"; filename=\"" + filename + "\"\r\n"
		"Content-Type: application/octet-stream\r\n\r\n" + content;
}

// The parts joined with the delimiters of TYPE, as the body of a request.
static std::string bodyOf(const std::vector<std::string>& parts)
{
	std::string body;
	for (std::size_t i = 0; i < parts.size(); i++)
	{
		if (i > 0)
			body += "\r\n";
		body += "--XYZ\r\n" + parts[i];
	}
	return body + "\r\n--XYZ--\r\n";
}

// The body parses, into exactly these files, in this order.
static void parses(const std::string& what, const std::string& type, const std::string& body,
	const std::vector<UploadedFile>& expected)
{
	std::vector<UploadedFile> files;
	bool same = parseMultipart(type, body, files) && files.size() == expected.size();
	for (std::size_t i = 0; same && i < files.size(); i++)
		same = files[i].filename == expected[i].filename && files[i].content == expected[i].content;
	check(what, same);
}

// The body is refused, and the files already in the list stay as they were.
static void rejects(const std::string& what, const std::string& type, const std::string& body)
{
	std::vector<UploadedFile> files;
	files.push_back(file("before.txt", "x"));
	bool ok = parseMultipart(type, body, files);
	check(what, !ok && files.size() == 1 && files[0].filename == "before.txt");
}

int main()
{
	// The body curl sent in our nc capture (B14a, step 1).
	const std::string curlType = "multipart/form-data; boundary=------------------------fnGLzwTXhLYug55cK4qrRj";
	const std::string curlBody =
		"--------------------------fnGLzwTXhLYug55cK4qrRj\r\n"
		"Content-Disposition: form-data; name=\"file\"; filename=\"hola.txt\"\r\n"
		"Content-Type: text/plain\r\n"
		"\r\n"
		"Hola!\n"
		"\r\n--------------------------fnGLzwTXhLYug55cK4qrRj\r\n"
		"Content-Disposition: form-data; name=\"name\"\r\n"
		"\r\n"
		"lucho"
		"\r\n--------------------------fnGLzwTXhLYug55cK4qrRj--\r\n";
	parses("curl's body: the file, not the text field", curlType, curlBody, {file("hola.txt", "Hola!\n")});

	// Built with its length, so the '\0' bytes are kept: "PNG" \0\0\0 \r\n \x1a \n "--XYZ" \0 "end".
	const std::string binary("PNG\0\0\0\r\n\x1a\n--XYZ\0end", 19);
	parses("binary bytes: \\0, \\r\\n, and a delimiter without \\r\\n before it", TYPE,
		bodyOf({filePart("a.png", binary)}), {file("a.png", binary)});

	parses("two files, in order", TYPE, bodyOf({filePart("a.txt", "AAA"), filePart("b.txt", "BB")}),
		{file("a.txt", "AAA"), file("b.txt", "BB")});
	parses("an empty file", TYPE, bodyOf({filePart("empty.txt", "")}), {file("empty.txt", "")});
	parses("no file chosen (filename=\"\") is skipped", TYPE, bodyOf({filePart("", "")}), {});
	parses("quoted boundary", "multipart/form-data; boundary=\"XYZ\"", bodyOf({filePart("a.txt", "A")}),
		{file("a.txt", "A")});
	parses("a parameter after the boundary", "multipart/form-data; boundary=XYZ; charset=utf-8",
		bodyOf({filePart("a.txt", "A")}), {file("a.txt", "A")});
	parses("names in any case, the filename's case kept", "Multipart/Form-Data; BOUNDARY=XYZ",
		"--XYZ\r\nCONTENT-DISPOSITION: form-data; name=\"f\"; FILENAME=\"Hola.TXT\"\r\n\r\nA\r\n--XYZ--\r\n",
		{file("Hola.TXT", "A")});
	parses("text before the first delimiter and after the last one is ignored", TYPE,
		"preamble\r\n" + bodyOf({filePart("a.txt", "A")}) + "epilogue", {file("a.txt", "A")});

	rejects("not multipart/form-data", "text/plain", bodyOf({filePart("a.txt", "A")}));
	rejects("no boundary", "multipart/form-data", bodyOf({filePart("a.txt", "A")}));
	rejects("no delimiter in the body", TYPE, "just some bytes");
	rejects("a part without its blank line", TYPE,
		"--XYZ\r\nContent-Disposition: form-data; name=\"f\"; filename=\"a.txt\"\r\n--XYZ--\r\n");
	rejects("no final delimiter (the body was cut)", TYPE, "--XYZ\r\n" + filePart("a.txt", "AAA"));
	rejects("something else right after a delimiter", TYPE, "--XYZ!!\r\n" + filePart("a.txt", "A") + "\r\n--XYZ--\r\n");
	rejects("a broken second part adds nothing, not even the first", TYPE,
		"--XYZ\r\n" + filePart("a.txt", "A") + "\r\n--XYZ\r\nno blank line here");

		// The bug found in review: the blank line of a later part must not be taken as this part's.
	rejects("a part without its blank line, followed by another part", TYPE,
		"--XYZ\r\nContent-Disposition: form-data; name=\"f\"; filename=\"one.txt\"\r\nX"
		"\r\n--XYZ\r\n" + filePart("two.txt", "DATA") + "\r\n--XYZ--\r\n");
	parses("a name that ends in filename= isn't the filename", TYPE,
		"--XYZ\r\nContent-Disposition: form-data; name=\"xfilename=\"; filename=\"real.txt\"\r\n\r\nA\r\n--XYZ--\r\n",
		{file("real.txt", "A")});
	parses("content that ends in \\r\\n, and content that is just --", TYPE,
		bodyOf({filePart("a.txt", "line\r\n"), filePart("b.txt", "--")}),
		{file("a.txt", "line\r\n"), file("b.txt", "--")});

	// What Chrome sends for a form with one file (its boundary and headers).
	const std::string chromeType = "multipart/form-data; boundary=----WebKitFormBoundary7MA4YWxkTrZu0gW";
	const std::string chromeBody =
		"------WebKitFormBoundary7MA4YWxkTrZu0gW\r\n"
		"Content-Disposition: form-data; name=\"file\"; filename=\"foto.png\"\r\n"
		"Content-Type: image/png\r\n"
		"\r\n" + binary + "\r\n------WebKitFormBoundary7MA4YWxkTrZu0gW--\r\n";
	parses("a Chrome-style body with a binary file", chromeType, chromeBody, {file("foto.png", binary)});

			// From Daniel's review: any amount of whitespace after the ';' is valid, none too.
	parses("no space before filename= (;filename=)", TYPE,
		"--XYZ\r\nContent-Disposition: form-data; name=\"f\";filename=\"a.txt\"\r\n\r\nA\r\n--XYZ--\r\n",
		{file("a.txt", "A")});
	parses("a tab and spaces before filename=", TYPE,
		"--XYZ\r\nContent-Disposition: form-data; name=\"f\";\t  filename=\"b.txt\"\r\n\r\nB\r\n--XYZ--\r\n",
		{file("b.txt", "B")});

	if (failures > 0)
		return 1;
	return 0;
}
