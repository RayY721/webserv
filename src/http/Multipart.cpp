#include "Multipart.hpp"

#include <cctype>
#include <utility>

// "Content-Type" -> "content-type": header names and parameter names don't care about case.
static std::string toLowercase(std::string text)
{
	for (std::size_t i = 0; i < text.size(); i++)
		text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
	return text;
}

bool isMultipart(const std::string& contentType)
{
	const std::string type = "multipart/form-data";
	if (toLowercase(contentType).compare(0, type.size(), type) == 0)
		return true;
	return false;
}

// The separator from the Content-Type value, without quotes:
// "multipart/form-data; boundary=XYZ" -> "XYZ" (boundary="XYZ" gives XYZ too).
// Empty if the value doesn't start with multipart/form-data or has no boundary=.
static std::string boundaryOf(const std::string& contentType)
{
	const std::string key = "boundary=";
	if (!isMultipart(contentType))
		return "";
	std::string lower = toLowercase(contentType);
	std::size_t start = lower.find(key);
	if (start == std::string::npos)
		return "";
	start += key.size();
	std::size_t end = contentType.find(';', start);
	if (end == std::string::npos)
		end = contentType.size();
	std::string boundary = contentType.substr(start, end - start);
	if (boundary.size() >= 2 && boundary.front() == '"' && boundary.back() == '"')
		boundary = boundary.substr(1, boundary.size() - 2);
	return boundary;
}

// True if a parameter starts at pos: before it there are only spaces or tabs, and then a ';'.
// "; filename=" and ";filename=" both are; the "filename=" inside name="xfilename=" isn't.
static bool isParameterStart(const std::string& text, std::size_t pos)
{
	std::size_t i = pos;
	while (i > 0 && (text[i - 1] == ' ' || text[i - 1] == '\t'))
		i--;
	if (i > 0 && text[i - 1] == ';')
		return true;
	return false;
}

// The value of filename="..." in a part's headers, with its case kept ("Hola.TXT").
// Only a parameter of its own counts, with any spaces or tabs after its ';' (RFC 7578).
// Empty if there is none: then the part is a text field, not a file.
static std::string filenameOf(const std::string& headers)
{
	const std::string key = "filename=\"";
	std::string lower = toLowercase(headers);
	std::size_t start = lower.find(key);
	while (start != std::string::npos && !isParameterStart(lower, start))
		start = lower.find(key, start + 1);
	if (start == std::string::npos)
		return "";
	start += key.size();
	std::size_t end = headers.find('"', start);
	if (end == std::string::npos)
		return "";
	return headers.substr(start, end - start);
}

bool parseMultipart(const std::string& contentType, const std::string& body, std::vector<UploadedFile>& files)
{
	std::string boundary = boundaryOf(contentType);
	if (boundary.empty())
		return false;
	const std::string delimiter = "--" + boundary;          // starts the first part
	const std::string nextDelimiter = "\r\n" + delimiter;   // ends a part; its \r\n isn't content

	std::size_t pos = body.find(delimiter);
	if (pos == std::string::npos)
		return false;
	pos += delimiter.size();

	// Filled first and added to files only at the end, so a broken body adds nothing.
	std::vector<UploadedFile> found;
	while (body.compare(pos, 2, "--") != 0)   // "--" right after a delimiter: there are no more parts
	{
		if (body.compare(pos, 2, "\r\n") != 0)
			return false;
		std::size_t partEnd = body.find(nextDelimiter, pos);    // where this part ends
		std::size_t headersEnd = body.find("\r\n\r\n", pos);    // the part's blank line
		if (partEnd == std::string::npos || headersEnd == std::string::npos)
			return false;
		// The blank line must be inside this part: else it belongs to a later part.
		if (headersEnd + 4 > partEnd)
			return false;
		std::size_t contentStart = headersEnd + 4;

		std::string filename = filenameOf(body.substr(pos, headersEnd - pos));
		if (!filename.empty())
		{
			found.push_back(UploadedFile());
			found.back().filename = filename;
			found.back().content = body.substr(contentStart, partEnd - contentStart);   // the only copy of the bytes
		}
		pos = partEnd + nextDelimiter.size();
	}
	// Moved, not copied: a 5 MB file isn't copied again.
	for (std::size_t i = 0; i < found.size(); i++)
		files.push_back(std::move(found[i]));
	return true;
}
