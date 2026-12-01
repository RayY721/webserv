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
