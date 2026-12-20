#include "Router.hpp"

// True if path is inside the folder locPath: "/images" matches "/images" and
// "/images/a.png", but not "/images-old/a.png". "/" matches every path.
bool matchesWholeFolder(const std::string& path, const std::string& locPath)
{
	// "/" is the folder of everything.
	if (locPath == "/")
		return true;

	// The path must start with the location: "/img" is not inside "/images".
	std::string start = path.substr(0, locPath.size());
	if (start != locPath)
		return false;

	// Same length: the path is the location's folder itself.
	if (path.size() == locPath.size())
		return true;

	// The path is longer: look at the character right after the location.
	// "/images/a.png" -> '/' -> inside. "/images-old/a.png" -> '-' -> another folder.
	char next = path[locPath.size()];
	if (next == '/')
		return true;
	return false;
}

// Returns the location for this path: the longest one that matches.
// nullptr only if no location matches. That can't happen with a config from
// the parser (it always adds "location /"), but it can with a hand-filled one.
const LocationConfig* matchLocation(const std::string& path, const ServerConfig& server)
{
	const LocationConfig* best = nullptr;

	for (std::size_t i = 0; i < server.locations.size(); i++)
	{
		const LocationConfig* loc = &server.locations[i];
		if (matchesWholeFolder(path, loc->path))
		{
			if (best == nullptr)
				best = loc;
			else if (loc->path.size() > best->path.size())
				best = loc;
		}
	}
	return best;
}

// The root for a location: its own, or the server's if it has none
// (C2 contract: an empty root means "use the server's value").
// If both are empty, "." (the server's default), so a path is never
// turned into an absolute one like "/etc/passwd".
std::string rootFor(const LocationConfig& loc, const ServerConfig& server)
{
	if (!loc.root.empty())
		return loc.root;
	if (!server.root.empty())
		return server.root;
	return ".";
}

std::size_t maxBodySizeFor(const std::string& path, const ServerConfig& server)
{
	const LocationConfig* loc = matchLocation(path, server);
	if (loc != nullptr && loc->client_max_body_size != 0)
		return loc->client_max_body_size;
	return server.client_max_body_size;
}

// The file on disk for this path.
// - The location has its own root: its prefix is replaced by that root, as in
//   the subject. location /recipes { root /home/lucho/recipes; }:
//   "/recipes/tortilla.html" -> "/home/lucho/recipes/tortilla.html"
// - The location uses the server's root: the whole path goes after it, as in
//   NGINX. server root www/site-a, location /uploads { }:
//   "/uploads/a.txt" -> "www/site-a/uploads/a.txt"
std::string resolvePath(const std::string& path, const LocationConfig& loc, const ServerConfig& server)
{
	std::string root = rootFor(loc, server);

	// What goes after the root: the whole path, or the path without the
	// location's prefix if the location has its own root.
	std::string rest = path;
	if (!loc.root.empty() && loc.path != "/")
		rest = path.substr(loc.path.size());

	// Nothing after the prefix ("/recipes"): the root folder itself.
	if (rest.empty())
		return root;

	// rest starts with '/', so remove every '/' at the end of root to avoid "//".
	while (!root.empty() && root.back() == '/')
		root.pop_back();
	return root + rest;
}
