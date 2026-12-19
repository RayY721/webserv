#ifndef REQUEST_PARSER_HPP
#define REQUEST_PARSER_HPP

#include <string>
#include <cstddef>

#include "Request.hpp"

// Reads the first line of a request and fills method, path, query and version.
// Example: "GET /search?q=cats HTTP/1.1"
//   method = Get, path = "/search", query = "q=cats", version = "HTTP/1.1"
// The line comes without "\r\n" at the end: parseRequestHead cuts the lines and calls this function.
// Returns false (later 400 Bad Request) if the line is not three parts separated by spaces,
// if the method has other characters than A-Z, '_' and '-', if the target is not a path or a
// full URL, or if the version is not HTTP/<digits>.<digits> or is HTTP/0.x. All like NGINX.
bool parseRequestLine(const std::string& line, Request& req);

// What parseRequestHead and parseRequestBody say after looking at the bytes received so far.
enum class ParseStatus
{
	NeedMore,	// Not complete yet (head: no empty line; body: bytes still to come). Wait for more bytes.
	Done,		// Complete: the head filled req, or the body filled req.body.
	Error		// The head / body is wrong: errorStatus says which code to answer.
};

// Looks in buffer (the bytes received from the client) for a complete head:
// the first line, the headers and the empty line that ends them.
// Lines may end with "\r\n" or with "\n" alone.
// Done: fills req (header names in lowercase) and removes the head from buffer,
//   so what is left in buffer is whatever came after the empty line.
// NeedMore: changes nothing; call it again when more bytes arrive.
// Error: changes nothing in req; errorStatus is 414 (first line too long), 505 (HTTP/2.0 or
//   higher), 405 (unknown method, e.g. PUT or FOO) or 400 (anything else, e.g. HTTP/1.1
//   without Host).
// Known limitation: empty lines before the first line count toward the 32 KB limit,
//   so a client that sends only empty lines gets 400 when it reaches 32 KB.
ParseStatus parseRequestHead(std::string& buffer, Request& req, int& errorStatus);

// Where a request body is in its framing. Content-Length bodies use ReadingFixed;
// chunked bodies go ReadingSize -> ReadingData -> ReadingCRLF -> ReadingSize ... -> ReadingTrailers.
enum class BodyState
{
	ReadingFixed,		// Content-Length body: bytesLeft bytes still to come.
	ReadingSize,		// A chunk's hex size line, ended by "\r\n" or "\n". Size 0 ends the chunks.
	ReadingData,		// A chunk's data: bytesLeft bytes still to come.
	ReadingCRLF,		// The "\r\n" or "\n" after a chunk's data. Anything else is 400.
	ReadingTrailers,	// Lines after the 0 chunk, discarded; an empty line ends the body.
	Done				// Nothing (more) to read: request.body is complete.
};

// Progress of one request body. One per client (Client::bodyReader), so it survives
// between recv() calls; reset for every request.
struct BodyReader
{
	BodyState state = BodyState::Done;
	std::size_t bytesLeft = 0; // Used in ReadingFixed and ReadingData only.
	std::size_t maxSize = 0; // client_max_body_size, set by startBody.
};

// Prepares reader for the body, from req's headers. Call it right after
// parseRequestHead returns Done and bodyHeadersStatus (RequestHandler.hpp)
// returns 0, with a fresh reader (state Done). It cannot fail: the headers
// it would refuse are already refused there.
// Always stores maxBodySize (the server's client_max_body_size) in reader.maxSize.
// Then, from the headers:
//   1. no Content-Length or Transfer-Encoding, or Content-Length: 0
//      → no body: state stays Done;
//   2. Content-Length: N (N > 0) → state ReadingFixed, bytesLeft = N;
//   3. Transfer-Encoding: chunked (any case, e.g. "Chunked") → state ReadingSize.
void startBody(const Request& req, BodyReader& reader, std::size_t maxBodySize);

// Moves the body bytes from buffer into req.body, as far as they have arrived,
// following reader.state. Call it after startBody; with no body (reader.state
// Done) it returns Done at once.
// Chunked bodies are decoded: req.body gets only the chunks' data, never the
// size lines, the line end after each chunk or the trailers. Like the head, a
// line may end in "\r\n" or a bare "\n", and spaces or tabs may follow the size.
// Every byte it uses is removed from buffer; bytes after the end of the body
// stay in buffer and are never used: we close after each response.
// Done: req.body is complete and reader.state is Done.
// NeedMore: keeps what it has read so far (in req.body and reader); a piece it
//   cannot use yet, such as half a size line, stays in buffer. Call it again
//   when more bytes arrive.
// Error: errorStatus is
//   400 for a size line that is not hex or is 2^59 or more (like NGINX), no line
//     end after a chunk's data, or a size or trailer line longer than 8 KB
//     (NGINX has no such limit; we keep the line in memory, so we need one);
//   413 when the next chunk would take req.body over reader.maxSize
//     (client_max_body_size), checked before its data arrives.
// Both Content-Length and Transfer-Encoding (400) and a Transfer-Encoding other
// than chunked (501) are refused by bodyHeadersStatus (RequestHandler.hpp),
// before this is called.
ParseStatus parseRequestBody(std::string& buffer, Request& req, BodyReader& reader, int& errorStatus);

#endif
