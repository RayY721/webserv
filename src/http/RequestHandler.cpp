#include "RequestHandler.hpp"
#include "ResponseWriter.hpp"
#include "Router.hpp"
#include "StaticFile.hpp"
#include "Multipart.hpp"

#include <string>
#include <cctype>
#include <unistd.h>
#include <algorithm>
#include <filesystem>
#include <vector>
#include <set>
#include <system_error>
#include <fstream>

// The path written back as a URL: "/my docs" -> "/my%20docs".
// Letters, digits, '/' and "-._~" stay; any other byte becomes %XX, so a space,
// an 'ñ' or a line break can't break the Location header.
// NGINX keeps a few more signs as they are ("/a+b"), we encode them ("/a%2Bb"):
// the browser reads both the same way.
static std::string encodePath(const std::string& path)
{
	const char* hex = "0123456789ABCDEF";
	std::string encoded;
	for (size_t i = 0; i < path.size(); i++)
	{
		unsigned char c = static_cast<unsigned char>(path[i]);
		if (std::isalnum(c) || c == '/' || c == '-' || c == '.' || c == '_' || c == '~')
			encoded += c;
		else
		{
			encoded += '%';
			encoded += hex[c >> 4];
			encoded += hex[c & 15];
		}
	}
	return encoded;
}

// Text written safely inside HTML: "<b>" -> "&lt;b&gt;". The browser shows it
// as text and never reads it as a tag. Without this, a file uploaded as
// "<img src=x onerror=alert(1)>.txt" would run its code in the browser of
// anyone who opens the folder listing (an XSS attack).
static std::string htmlEscape(const std::string& text)
{
	std::string escaped;
	for (size_t i = 0; i < text.size(); i++)
	{
		if (text[i] == '<')
			escaped += "&lt;";
		else if (text[i] == '>')
			escaped += "&gt;";
		else if (text[i] == '&')
			escaped += "&amp;";
		else if (text[i] == '"')
			escaped += "&quot;";
		else
			escaped += text[i];
	}
	return escaped;
}

// The names inside a folder, for its listing, like NGINX: folders first (with
// a final '/'), then files, each group in byte order ("B" before "a").
// Hidden names (starting with '.') and links to places we can't enter are
// left out. False if the folder can't be read.
static bool listFolder(const std::string& folder, std::vector<std::string>& names)
{
	std::error_code error;
	std::filesystem::directory_iterator entry(folder, error);
	if (error)
		return false;

	std::vector<std::string> folders;
	std::vector<std::string> files;
	while (entry != std::filesystem::directory_iterator())
	{
		std::string name = entry->path().filename().string();
		if (name[0] != '.')
		{
			bool isFolder = entry->is_directory(error);
			// a link to a place we can't enter: left out, like NGINX
			if (error != std::errc::permission_denied)
			{
				if (isFolder)
					folders.push_back(name + "/");
				else
					files.push_back(name);
			}
		}
		entry.increment(error);
		if (error)
			return false;
	}

	std::sort(folders.begin(), folders.end());
	std::sort(files.begin(), files.end());
	names = folders;
	for (size_t i = 0; i < files.size(); i++)
		names.push_back(files[i]);
	return true;
}

// The listing page of a folder, like NGINX's but without dates and sizes:
// "../" and then a link for each name. path is what the client asked for
// ("/uploads/"): it goes in the title, so it is escaped too.
static Response listingResponse(const std::string& path, const std::vector<std::string>& names)
{
	std::string title = "Index of " + htmlEscape(path);
	Response response;
	response.status = 200;
	response.headers["Content-Type"] = "text/html";
	response.body = "<html>\n<head><title>" + title + "</title></head>\n";
	response.body += "<body>\n<h1>" + title + "</h1><hr><pre><a href=\"../\">../</a>\n";
	for (size_t i = 0; i < names.size(); i++)
		response.body += "<a href=\"" + encodePath(names[i]) + "\">" + htmlEscape(names[i]) + "</a>\n";
	response.body += "</pre><hr></body>\n</html>\n";
	return response;
}

// The 301 to path with a final '/', like NGINX: "/docs?x=1" -> "/docs/?x=1".
// The query is kept as it is: the parser already gives 400 to control
// characters and spaces in it.
static Response redirectWithSlash(const std::string& path, const std::string& query, const ServerConfig& server)
{
	Response response = errorResponse(301, server);
	std::string location = encodePath(path) + "/";
	if (!query.empty())
		location += "?" + query;
	response.headers["Location"] = location;
	return response;
}

// The name of a location's index file: its own, or else the server's
// ("index.html" by default).
static std::string indexNameOf(const LocationConfig& loc, const ServerConfig& server)
{
	if (!loc.index.empty())
		return loc.index;
	return server.index;
}

// The index file of a folder on disk: "www/site-a/docs" + "index.html"
// -> "www/site-a/docs/index.html".
static std::string indexFileOf(const std::string& folder, const std::string& name)
{
	if (folder.back() == '/')
		return folder + name;
	return folder + "/" + name;
}

// The 200 Response with a file we already checked (checkFile said Ok).
// Only the path is set, not the bytes: A opens the file and sends it in pieces.
static Response fileResponse(const std::string& file)
{
	Response response;
	response.filePath = file;
	response.status = 200;
	response.headers["Content-Type"] = contentTypeFor(file);
	return response;
}

// B6a finds the location of req.path and the file on disk it points to.
// B6b checks what is there: a file is sent with its Content-Type, a missing
// path gives 404, a file we can't read gives 403.
// B8: a folder asked for without the final '/' gets a 301 to the same path with it;
// otherwise it sends its index file, or 403 if it has none we can send.
// B9: with autoindex on and no index file, the folder's listing instead of 403.
// B10: a location with "return" sends its redirect right after B6a, before anything on disk.
// B11: a method the location doesn't accept gets 405 with Allow, right after B6a and before B10.
// B12: a DELETE goes to deleteResponse right after resolvePath, instead of sending the file.
// B13: a body the headers refuse (413, 400 or 501) is answered first, before B6a.
// B16: a file (or a folder's index file) whose extension has a cgi program in its location
// goes to cgiResponse instead of being sent (fileOrCgi).
// B14b: a POST to a location with upload_store goes to uploadResponse right after DELETE,
// unless it asks for a script that exists (isScript): that one still goes to the CGI.
// B18: a POST to a regular file (or to a folder's index file that isn't a script) gets 405
// in fileOrCgi, like NGINX.
// A POST to a folder listing (autoindex, no index file) gets 403, like NGINX.

// Method::Get -> "GET". methods only holds Get, Post and Delete (LocationConfig.hpp).
static std::string methodName(Method method)
{
	if (method == Method::Get)
		return "GET";
	if (method == Method::Post)
		return "POST";
	if (method == Method::Delete)
		return "DELETE";
	return "";
}

// The methods of a location as an Allow value, in the order of the enum: "GET, POST".
static std::string allowedList(const std::set<Method>& methods)
{
	std::string list;
	for (Method method : methods)
	{
		if (!list.empty())
			list += ", ";
		list += methodName(method);
	}
	return list;
}

// B12: deletes what file points to, like NGINX with dav_methods DELETE.
// path is the URL: a folder is only deleted if it ends in '/' (else 409).
static Response deleteResponse(const std::string& file, const std::string& path, const ServerConfig& server)
{
	// Without the final '/', so a symlink is looked at itself and never followed:
	// "link/" would mean what's inside the folder it points to, maybe outside the root.
	std::string target = file;
	while (target.size() > 1 && target.back() == '/')
		target.pop_back();
	std::error_code error;
	std::filesystem::file_status info = std::filesystem::symlink_status(target, error);
	if (info.type() == std::filesystem::file_type::not_found)
		return errorResponse(404, server);
	if (error)
		return errorResponse(403, server);	// we can't even look at it
	bool isFolder = info.type() == std::filesystem::file_type::directory;
	if (isFolder && path.back() != '/')
		return errorResponse(409, server);	// a folder asked for as a file
	if (!isFolder && path.back() == '/')
		return errorResponse(409, server);	// a file or a link asked for as a folder
	if (isFolder)
	{
		std::filesystem::remove_all(target, error);
		if (error)
			return errorResponse(500, server);	// something inside couldn't be deleted
	}
	else
	{
		std::filesystem::remove(target, error);
		if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted)
			return errorResponse(403, server);	// the folder it is in isn't writable
		if (error)
			return errorResponse(500, server);
	}
	Response response;
	response.status = 204;
	return response;
}

// B13: see RequestHandler.hpp for what each status means. The checks follow NGINX's order.
int bodyHeadersStatus(const Request& req, const ServerConfig& server)
{
	bool hasLength = req.headers.count("content-length") == 1;
	if (req.headers.count("transfer-encoding") == 1)
	{
		if (req.version == "HTTP/1.0")
			return 400;	// Transfer-Encoding doesn't exist in HTTP/1.0, so don't guess where the body ends
		std::string encoding = req.headers.at("transfer-encoding");
		for (std::size_t i = 0; i < encoding.size(); i++)
			encoding[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(encoding[i])));
		if (encoding != "chunked")
			return 501;	// compressed or anything else: we can't decode it
		if (hasLength)
			return 400;	// two ways to say where the body ends (request smuggling)
	}
	// Safe: the parser only lets through 1 to 19 digits, up to 9223372036854775807
	// (isContentLength), so stoull can't throw here.
	if (hasLength && std::stoull(req.headers.at("content-length")) > maxBodySizeFor(req.path, server))
		return 413;
	return 0;
}

// B16: the Response that tells part A to run file with interpreter (see Response.hpp).
// A ignores its status and body once cgiScript is set; the 501 is only what a client
// would get if a caller ever sent this Response as it is.
static Response cgiResponse(const std::string& file, const std::string& interpreter, const ServerConfig& server)
{
	Response response = errorResponse(501, server);
	response.cgiScript = file;
	response.cgiInterpreter = interpreter;
	return response;
}

// B16: a file checkFile said Ok for: run as CGI if its extension has a cgi program in
// this location, else sent as a file. Used for the file asked for and for a folder's index.
// Only GET and POST get here: 405 and DELETE are answered before.
static Response fileOrCgi(const std::string& file, Method method, const LocationConfig& loc, const ServerConfig& server)
{
	std::string extension = "." + extensionOf(file);
	if (loc.cgi.count(extension) > 0)
		return cgiResponse(file, loc.cgi.at(extension), server);
	// B18: a POST to a regular file gets 405, like NGINX: nothing here could use its body.
	if (method == Method::Post)
		return errorResponse(405, server);
	return fileResponse(file);
}

// B14b: the name without any folder part (docs/config.md): "../../etc/passwd" -> "passwd".
static std::string baseName(const std::string& name)
{
	std::size_t slash = name.rfind('/');
	if (slash == std::string::npos)
		return name;
	return name.substr(slash + 1);
}

// B14b: a name we can save a file under: not empty, not "." or "..", and no control
// characters (a '\0' would cut the name short).
static bool isGoodName(const std::string& name)
{
	if (name.empty() || name == "." || name == "..")
		return false;
	for (std::size_t i = 0; i < name.size(); i++)
	{
		unsigned char c = static_cast<unsigned char>(name[i]);
		if (c < 32 || c == 127)
			return false;
	}
	return true;
}

// B14b: writes content to path, replacing what was there. False if it can't.
static bool writeFile(const std::string& path, const std::string& content)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (!file)
		return false;
	file.write(content.data(), static_cast<std::streamsize>(content.size()));
	file.close();	// the last bytes are handed to the system here, so a write error shows up only now
	if (file.fail())
		return false;
	return true;
}

// B14b: text with every letter in lowercase: ".PY" -> ".py".
static std::string lowercase(const std::string& text)
{
	std::string result = text;
	for (std::size_t i = 0; i < result.size(); i++)
		result[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(result[i])));
	return result;
}

// B14b: true if this location runs files with name's extension, ignoring case. On macOS
// "evil.PY" and "evil.py" are the same file, so a GET for evil.py would run an upload
// called evil.PY. Only for refusing uploads: fileOrCgi still compares exactly (B16).
static bool hasCgiExtension(const std::string& name, const LocationConfig& loc)
{
	std::string extension = lowercase("." + extensionOf(name));
	for (const auto& entry : loc.cgi)	// a map has no index; entry.first is ".py"
	{
		if (lowercase(entry.first) == extension)
			return true;
	}
	return false;
}

// B14b: checks that one uploaded file can be saved as store/name, and puts that path in path.
// 0 if it can, else the status to answer:
// 400 for a name we can't use (empty, "..", control characters, too long), 403 for a script
// this location would run (a GET could run it later), a folder we can't write or look into,
// or a file we may not change, 409 if a folder, a link or a FIFO already has that name
// (never written through), 500 for any other failure.
static int checkUpload(const std::string& store, const std::string& name, const LocationConfig& loc,
	std::string& path)
{
	std::string base = baseName(name);
	if (!isGoodName(base))
		return 400;
	if (hasCgiExtension(base, loc))
		return 403;
	std::error_code error;
	if (!std::filesystem::is_directory(store, error))
		return 500;   // upload_store doesn't exist: a config problem
	if (access(store.c_str(), W_OK) == -1)
		return 403;
	path = indexFileOf(store, base);   // store + '/' + base
	std::filesystem::file_status info = std::filesystem::symlink_status(path, error);
	// none: we couldn't even look. (A new file is not_found, which is fine.)
	if (info.type() == std::filesystem::file_type::none)
	{
		if (error == std::errc::filename_too_long)
			return 400;   // over 255 bytes: not a usable name
		if (error == std::errc::permission_denied)
			return 403;   // a folder we may write but not look into (no x bit)
		return 500;
	}
	if (info.type() != std::filesystem::file_type::not_found
		&& info.type() != std::filesystem::file_type::regular)
		return 409;
	if (info.type() == std::filesystem::file_type::regular && access(path.c_str(), W_OK) == -1)
		return 403;   // a read-only file: we may not change it, like DELETE's 403
	return 0;
}

// B14b: a POST to a location with upload_store. Saves the form's files, or the raw body
// under the URL's last name ("POST /uploads/notes.txt" -> notes.txt), in upload_store.
// Every name is checked before anything is written, so a 4xx saves nothing (a 500, a
// failed write, may leave some files behind). Two files with the same name: the last one
// wins, like an existing file is replaced.
// 201 if all were saved; 400 if there's nothing to save or no name; else checkUpload's status,
// or 500 if a write fails.
static Response uploadResponse(const Request& req, const LocationConfig& loc, const ServerConfig& server)
{
	std::string type;
	if (req.headers.count("content-type") == 1)
		type = req.headers.at("content-type");
	int status = 0;
	if (isMultipart(type))
	{
		std::vector<UploadedFile> files;
		if (!parseMultipart(type, req.body, files) || files.empty())
			return errorResponse(400, server);   // a broken form, or no file chosen
		std::vector<std::string> paths(files.size());   // paths[i]: where files[i] goes
		for (std::size_t i = 0; status == 0 && i < files.size(); i++)
			status = checkUpload(loc.upload_store, files[i].filename, loc, paths[i]);
		for (std::size_t i = 0; status == 0 && i < files.size(); i++)
		{
			if (!writeFile(paths[i], files[i].content))
				status = 500;
		}
	}
	else
	{
		// The name is what the URL has after the location's prefix, without folders:
		// "/uploads/notes.txt" -> "notes.txt". Nothing there ("/uploads", "/uploads/")
		// gives an empty name, so checkUpload answers 400.
		std::string rest;
		if (req.path.size() > loc.path.size())
			rest = req.path.substr(loc.path.size());
		std::string path;
		status = checkUpload(loc.upload_store, rest, loc, path);
		if (status == 0 && !writeFile(path, req.body))
			status = 500;
	}
	if (status != 0)
		return errorResponse(status, server);
	return errorResponse(201, server);   // the default page says "201 Created", like a 301's body
}

// B14b: true if a POST must run a script instead of uploading: file is a script this
// location runs (it exists and its extension has a cgi program), or it's a folder asked
// for with its final '/' whose index file is one, like the folder part below. That's how
// a POST worked before uploads, and the evaluation tests the CGI with POST.
static bool isScript(const std::string& file, const std::string& path, const LocationConfig& loc,
	const ServerConfig& server)
{
	std::string script = file;
	if (checkFile(file) == FileCheck::Folder && path.back() == '/')
		script = indexFileOf(file, indexNameOf(loc, server));
	if (checkFile(script) != FileCheck::Ok)
		return false;
	return loc.cgi.count("." + extensionOf(script)) > 0;
}

Response handleRequest(const Request& req, const ServerConfig& server)
{
	// B13: a body we can't accept is refused before anything else, like NGINX.
	int bodyStatus = bodyHeadersStatus(req, server);
	if (bodyStatus != 0)
		return errorResponse(bodyStatus, server);

	const LocationConfig* loc = matchLocation(req.path, server);
	if (loc == nullptr)
		return errorResponse(404, server);

	// B11: a method the location doesn't accept gets 405, with the ones it does accept
	// in Allow. It comes before B10's return, like NGINX's limit_except.
	if (loc->methods.count(req.method) == 0)
	{
		Response response = errorResponse(405, server);
		response.headers["Allow"] = allowedList(loc->methods);
		return response;
	}

	// The return address is sent exactly as the config wrote it, without the
	// query, like NGINX: "/old?x=1" -> "/new".
	if (loc->return_status != 0)
	{
		Response response = errorResponse(loc->return_status, server);
		response.headers["Location"] = loc->return_target;
		return response;
	}

	std::string file = resolvePath(req.path, *loc, server);

	// B12: DELETE removes what file points to instead of sending it.
	if (req.method == Method::Delete)
		return deleteResponse(file, req.path, server);

	// B14b: a POST to a location with upload_store saves what it carries instead,
	// unless it asks for a script this location runs: that one goes to the CGI below (B16).
	if (req.method == Method::Post && !loc->upload_store.empty() && !isScript(file, req.path, *loc, server))
		return uploadResponse(req, *loc, server);

	FileCheck kind = checkFile(file);
	// Nothing there, or not a regular file (a FIFO, a device...): 404, like NGINX.
	if (kind == FileCheck::NotFound || kind == FileCheck::Special)
		return errorResponse(404, server);
	if (kind == FileCheck::Forbidden)
		return errorResponse(403, server);
	if (kind == FileCheck::Ok)
		return fileOrCgi(file, req.method, *loc, server);

	// A folder asked for without the final '/': 301 to the same path with it, like NGINX.
	if (req.path.back() != '/')
	{
		// A folder we may not read gets 403 before the redirect, like NGINX.
		if (access(file.c_str(), R_OK) == -1)
			return errorResponse(403, server);
		return redirectWithSlash(req.path, req.query, server);
	}

	// A folder: what we answer depends on its index file, like NGINX.
	std::string indexName = indexNameOf(*loc, server);
	std::string index = indexFileOf(file, indexName);
	FileCheck indexKind = checkFile(index);
	if (indexKind == FileCheck::Ok)
		return fileOrCgi(index, req.method, *loc, server);
	// The index is a folder: 301 to it ("/docs/" -> "/docs/index.html/").
	if (indexKind == FileCheck::Folder)
		return redirectWithSlash(req.path + indexName, req.query, server);
	// The index is a FIFO, a device...: 404.
	if (indexKind == FileCheck::Special)
		return errorResponse(404, server);
	// No index, and the location lists its folders: the listing, like NGINX.
	if (indexKind == FileCheck::NotFound && loc->autoindex && req.method == Method::Get)
	{
		std::vector<std::string> names;
		if (!listFolder(file, names))
			return errorResponse(403, server);   // a folder we can't read
		return listingResponse(req.path, names);
	}
	// No index, or one we can't read: 403, like NGINX.
	return errorResponse(403, server);
}

// The page for an error: the server's error_page for that status if we can
// read it, or else a built-in one like NGINX's. The status stays the error's.
Response errorResponse(int status, const ServerConfig& server)
{
	Response response;
	response.status = status;

	// The page set in the config, read whole into body: error pages are sent with
	// serializeResponse, which sends body and ignores filePath.
	if (server.error_page.count(status) == 1)
	{
		const std::string& page = server.error_page.at(status);
		if (checkFile(page) == FileCheck::Ok && readWholeFile(page, response.body))
		{
			response.headers["Content-Type"] = contentTypeFor(page);
			return response;
		}
	}

	// The built-in page. It never shows anything the client sent.
	std::string title = std::to_string(status) + " " + reasonPhrase(status);
	response.headers["Content-Type"] = "text/html";
	response.body = "<html>\n";
	response.body += "<head><title>" + title + "</title></head>\n";
	response.body += "<body>\n";
	response.body += "<center><h1>" + title + "</h1></center>\n";
	response.body += "<hr><center>webserv by Daniel, Kunlei and Lucho - no NGINX was harmed in the making of this page</center>\n";
	response.body += "</body>\n";
	response.body += "</html>\n";
	return response;
}
