#ifndef CLIENT_HPP
#define CLIENT_HPP

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>

#include "CgiProcess.hpp"
#include "Request.hpp"
#include "RequestParser.hpp"
#include "Response.hpp"
#include "ServerConfig.hpp"

// Where a client is in its life. Each client is in exactly one state, and the
// poll() loop looks only at the state to know what to wait for.
// See "Client states" in the sprint plan.
enum class ClientState
{
	ReadingHead,		// Wait for POLLIN until the head is complete.		Next: ReadingBody or WritingResponse (error)
	ReadingBody,		// Wait for POLLIN until the body is complete.		Next: WaitingCgi (CGI) or WritingResponse
	Processing,			// B builds the Response. No socket I/O.			Next: WritingResponse or WaitingCgi
	WaitingCgi,			// Wait on the CGI pipes, not on this socket.		Next: WritingResponse
	WritingResponse,	// Wait for POLLOUT until every byte is sent.		Next: Closing, Lingering (lingerAfterWrite), or ReadingHead (keep-alive)
	Lingering,			// Response sent, our side shut down. Wait for POLLIN and discard the bytes.	Next: Closing (EOF or time limit)
	Closing				// Nothing to wait for: the loop removes the client.
};

// One connected client. Part A owns the loop; part B reads and writes
// request and response.
//
// A Client owns its socket fd, and fileFd while it sends a file, and closes
// both when destroyed. Copying is forbidden, because two copies would close
// the same fds twice. Store clients where they never move, and build them in place:
// 	std::map<int, Client> clients;
// 	clients.try_emplace(fd, fd, server);
class Client
{
	public:
		using Clock = std::chrono::steady_clock;

		// server: the config of the listening socket that accepted this client.
		// port: the port of that listening socket.
		Client(int fd, const ServerConfig* server, unsigned short port);
		~Client();

		// One fd, one owner. A copy would close the socket twice, and the second close could hit another client's fd.
		Client(const Client&) = delete;
		Client& operator=(const Client&) = delete;

		// The poll() events this client needs now, from its state:
		// POLLIN while ReadingHead, ReadingBody or Lingering, POLLOUT while WritingResponse, 0 otherwise.
		// poll() reports POLLHUP and POLLERR whatever we ask for.
		short pollEvents() const;

		// Call after every recv() or send() on this socket that returned more than 0,
		// except while Lingering: its time limit counts from the last send().
		void touch();
		// For the idle timeout (A6, 408).
		bool isIdleLongerThan(std::chrono::seconds limit) const;

		// Keep-alive: get ready for the next request on the same connection.
		// Clears request, response, bodyReader, writeBuffer, bytesSent, cgi, closeAfterWrite, lingerAfterWrite, and fileBytesLeft
		// and sets the state to ReadingHead. Closes fileFd. Keeps readBuffer: the bytes left in
		// it may already be the start of the next request.
		void resetForNextRequest();

		const int				fd;
		const ServerConfig*		server;				// Not owned. Set at accept(), never changes.
		const unsigned short	port;				// Port of the listener that accepted it (SERVER_PORT for CGI). Set at accept(), never changes.
		ClientState				state = ClientState::ReadingHead;

		std::string				readBuffer;			// Bytes received, not yet used by the parser.
		std::string				writeBuffer;		// Response bytes to send.
		std::size_t				bytesSent = 0;		// Bytes of writeBuffer already sent.
		int						fileFd = -1;		// Fd of opened file, if any.
		std::size_t				fileBytesLeft = 0;	// Bytes of the file still to read. 0: file done.
		Clock::time_point		lastActivity;		// Set by the constructor and touch().

		Request					request;
		Response				response;
		BodyReader				bodyReader;

		std::unique_ptr<CgiProcess> cgi;		// Empty when no CGI is running.
		bool					closeAfterWrite = false;	// true: Closing after the response.
															// false: keep-alive.
		bool					lingerAfterWrite = false;	// true: Lingering after the response, because the client
															// may still be sending (early error).
};

#endif