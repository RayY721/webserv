#include "EventLoop.hpp"
#include <chrono>
#include "Client.hpp"
#include <poll.h>
#include <csignal>
#include <vector>
#include <iostream>
#include <sys/socket.h>
#include <fcntl.h>
#include <cstring>
#include <cerrno>
#include <unistd.h>
#include <exception>
#include "RequestParser.hpp"
#include "RequestHandler.hpp"
#include "ResponseWriter.hpp"
#include "Router.hpp"
#include "FdLimits.hpp"
#include <filesystem>
#include <cstddef>
#include <algorithm>
#include "Listener.hpp"
#include "CgiEnv.hpp"
#include "CgiRunner.hpp"
#include <sys/wait.h>
#include "CgiOutput.hpp"

static const int kPollTickMs = 1000;
static const int kReapRetryMs = 10;
static const std::chrono::seconds kIdleLimit(60);
static const std::chrono::seconds kCgiTimeLimit(30);
static const std::chrono::seconds kLingerLimit(5);
static const std::size_t kFileChunkSize = 64 * 1024;

static void closeIdleClients(std::map<int, Client> &clients)
{
	for (auto it = clients.begin(); it != clients.end();)
	{
		try
		{
			Client &client = it->second;
			// Before the kIdleLimit check, which skips every client idle for less than 60 s.
			if (client.state == ClientState::Lingering)
			{
				if (client.isIdleLongerThan(kLingerLimit))
					it = clients.erase(it);
				else
					++it;
				continue;
			}
			if (!client.isIdleLongerThan(kIdleLimit))
			{
				++it;
				continue;
			}
			if ((client.state == ClientState::ReadingHead && client.readBuffer.empty()) || client.state == ClientState::WritingResponse)
			{
				it = clients.erase(it);
			}
			else if ((client.state == ClientState::ReadingHead && !client.readBuffer.empty()) || client.state == ClientState::ReadingBody)
			{
				client.writeBuffer = serializeResponse(errorResponse(408, *client.server));
				client.lingerAfterWrite = true;
				client.state = ClientState::WritingResponse;
				client.touch();
				++it;
			}
			else
				++it;
		}
		catch (const std::exception &e)
		{
			std::cerr << "idle client " << it->first << ": " << e.what() << std::endl;
			it = clients.erase(it);
		}
		catch(...)
		{
			it = clients.erase(it);
		}
	}
}

// Returns the client's next state: WaitingCgi if a CGI was started,
// else WritingResponse (with writeBuffer ready).
[[nodiscard]] static ClientState buildResponse(Client& client)
{
	Response response = handleRequest(client.request, *client.server);
	// cgiScript wins over filePath and body (agreed with B16).
	if (!response.cgiScript.empty())
	{
		std::vector<std::string> env;
		try
		{
			env = buildCgiEnv(client.request, response.cgiScript, client.port);
		}
		catch (const std::invalid_argument &e)
		{
			std::cerr << "buildCgiEnv failed: " << e.what() << std::endl;
			client.writeBuffer = serializeResponse(errorResponse(500, *client.server));
			return ClientState::WritingResponse;
		}
		std::vector<char *> envp = envPointers(env);
		client.cgi = std::make_unique<CgiProcess>();
		if (startCgi(*client.cgi, response.cgiInterpreter, response.cgiScript, envp.data()))
		{
			if (client.request.body.empty())
			{
				close(client.cgi->input_fd);
				client.cgi->input_fd = -1;
			}
			return ClientState::WaitingCgi;
		}
		else
		{
			client.cgi.reset();
			std::cerr << "startCgi failed (pipe, fork or fd limit)" << std::endl;
			client.writeBuffer = serializeResponse(errorResponse(500, *client.server));
		}
	}
	else if (!response.filePath.empty())
	{
		std::error_code ec;
		client.fileFd = open(response.filePath.c_str(), O_RDONLY | O_NONBLOCK);
		if (client.fileFd >= MAX_FDS)
		{
			close(client.fileFd);
			client.fileFd = -1;
		}
		if (client.fileFd != -1)
		{
			auto fileSize = static_cast<std::size_t>(std::filesystem::file_size(response.filePath, ec));
			if (!ec)
			{
				client.fileBytesLeft = fileSize;
				client.writeBuffer = serializeHead(response, fileSize);
			}
			else
			{
				close(client.fileFd);
				client.fileFd = -1;
				client.writeBuffer = serializeResponse(errorResponse(500, *client.server));
			}
		}
		else
			client.writeBuffer = serializeResponse(errorResponse(500, *client.server));
	}
	else
		client.writeBuffer = serializeResponse(response);
	return ClientState::WritingResponse;
}

// Stops a CGI that must not answer (too much output, too slow) and sends status instead.
// Resetting cgi closes both pipes, then kills and reaps the child (~CgiProcess). That
// waitpid blocks, but only after SIGKILL, which the script cannot catch or ignore.
static void abortCgi(Client& client, int status)
{
	client.cgi.reset();
	client.writeBuffer = serializeResponse(errorResponse(status, *client.server));
	client.touch();
	client.state = ClientState::WritingResponse;
}

// Call once the CGI's output pipe is closed (EOF seen). Reaps the child without
// blocking: still running → nothing changes, try again next round. Otherwise builds
// the response from the script's output (502 if C9 refuses it) → WritingResponse.
// A script killed by a signal or exiting non-zero gets a 502 even if its output looks
// valid: it may have died in the middle of a body without Content-Length.
static void finishCgi(Client& client)
{
	int status = 0;
	pid_t reaped = waitpid(client.cgi->pid, &status, WNOHANG);
	if (reaped == 0)
		return ;
	client.cgi->pid = -1;
	bool exitedOk = reaped != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
	std::string error;
	if (!exitedOk)
	{
		std::cerr << "cgi: script crashed or exited with an error" << std::endl;
		client.writeBuffer = serializeResponse(errorResponse(502, *client.server));
	}
	else if (parseCgiOutput(client.cgi->output_buffer, client.response, error))
		client.writeBuffer = serializeResponse(client.response);
	else
	{
		std::cerr << "cgi output: " << error << std::endl;
		client.writeBuffer = serializeResponse(errorResponse(502, *client.server));
	}
	// The idle clock kept running while the script ran: without this, a script slower
	// than kIdleLimit would get its client closed by closeIdleClients before the answer.
	client.touch();
	client.state = ClientState::WritingResponse;
}

static void finishCgiClients(std::map<int, Client> &clients)
{
	for (auto it = clients.begin(); it !=clients.end();)
	{
		try
		{
			Client &client = it->second;

			if (client.state == ClientState::WaitingCgi && client.cgi->output_fd == -1 && client.cgi->pid != -1)
				finishCgi(client);
			// Counted from the start, not from the last output: a script that prints a byte
			// now and then, or closed its stdout, must not keep its client waiting forever.
			if (client.state == ClientState::WaitingCgi
				&& CgiProcess::Clock::now() - client.cgi->start_time > kCgiTimeLimit)
			{
				std::cerr << "cgi: script ran longer than " << kCgiTimeLimit.count() << " s" << std::endl;
				abortCgi(client, 504);
			}
			++it;
		}
		catch (const std::exception &e)
		{
			std::cerr << "finish cgi clients: " << it->first << ": " << e.what() << std::endl;
			it = clients.erase(it);
		}
		catch(...)
		{
			it = clients.erase(it);
		}
	}
}

void runEventLoop(const std::map<int, ListenerInfo> &listeners)
{
	// A client that closes mid-send must not kill the server: send() then just returns -1.
	signal(SIGPIPE, SIG_IGN);

	std::map<int, Client> clients;

	while(true)
	{
		// Rebuilt every round: the clients and what each waits for (its state) change between rounds.
		std::vector<pollfd> fds;
		std::vector<int> owner;
		bool reapPending = false;
		try
		{
			for (const auto &entry : listeners)
			{
				fds.push_back({entry.first, POLLIN, 0});
				owner.push_back(-1);
			}
			for (const auto &entry : clients)
			{
				fds.push_back({entry.first, entry.second.pollEvents(), 0});
				owner.push_back(-1);
				if (entry.second.state == ClientState::WaitingCgi && entry.second.cgi->output_fd != -1)
				{
					fds.push_back({entry.second.cgi->output_fd, POLLIN, 0});
					owner.push_back(entry.first);
				}
				if (entry.second.state == ClientState::WaitingCgi && entry.second.cgi->input_fd != -1)
				{
					fds.push_back({entry.second.cgi->input_fd, POLLOUT, 0});
					owner.push_back(entry.first);
				}
				if (entry.second.state == ClientState::WaitingCgi && entry.second.cgi->output_fd == -1)
					reapPending = true;
			}
		}
		catch (const std::exception &e)
		{
			std::cerr << "failed to build fds vector: " << e.what() << std::endl;
			continue;
		}

		// The only place the loop waits. The timeout lets the idle sweep run when no fd is ready.
		// A child whose output has ended but that wasn't reapable yet has no fd left to wake
		// poll, so finishCgiClients retries it soon instead of after a full tick.
		int ready = poll(fds.data(), fds.size(), reapPending ? kReapRetryMs : kPollTickMs);
		if (ready == -1)
		{
			std::cerr << "poll: " << std::strerror(errno) << std::endl;
			continue;
		}
		for (size_t i = 0; i < fds.size(); ++i)
		{
			if (fds[i].revents == 0)
				continue;

			// Listening socket: POLLIN means a new connection is waiting to be accepted.
			auto lit = listeners.find(fds[i].fd);
			if (lit != listeners.end())
			{
				if (fds[i].revents & POLLIN)
				{
					int clientFd = accept(lit->first, nullptr, nullptr);
					if (clientFd == -1)
						continue;
					// Over MAX_FDS the client would not fit in the fds limit, so drop it right away.
					if (clientFd >= MAX_FDS || fcntl(clientFd, F_SETFL, O_NONBLOCK) == -1)
					{
						close(clientFd);
						continue;
					}
					try
					{
						clients.try_emplace(clientFd, clientFd, lit->second.server, lit->second.port);
					}
					catch (...)
					{
						std::cerr << "accept: could not store the client, dropping it" << std::endl;
						close(clientFd);
					}
				}
				continue;
			}
			// Pipe branch
			if (owner[i] != -1)
			{
				auto ownerIt = clients.find(owner[i]);
				if (ownerIt == clients.end())
					continue;
				Client &client = ownerIt->second;
				try
				{
					if (client.state != ClientState::WaitingCgi)
						continue;
					if (fds[i].fd == client.cgi->output_fd)
					{
						char tmp[4096];
						ssize_t n = read(fds[i].fd, tmp, sizeof(tmp));
						if (n <= 0)
						{
							close(client.cgi->output_fd);
							client.cgi->output_fd = -1;
							finishCgi(client);
							continue;
						}
						client.cgi->output_buffer.append(tmp, n);
						// A script that never stops writing would fill memory: stop at C9's limit.
						if (client.cgi->output_buffer.size() > CGI_MAX_OUTPUT)
						{
							std::cerr << "cgi output over " << CGI_MAX_OUTPUT << " bytes" << std::endl;
							abortCgi(client, 502);
						}
					}
					else if (fds[i].fd == client.cgi->input_fd)
					{
						const std::string &body = client.request.body;
						ssize_t n = write(fds[i].fd, body.data() + client.cgi->body_bytes_written, body.size() - client.cgi->body_bytes_written);
						// A failed write ends the input, not the request: the script may answer without reading its stdin.
						if (n <= 0)
						{
							close(client.cgi->input_fd);
							client.cgi->input_fd = -1;
							continue;
						}
						client.cgi->body_bytes_written += n;
						// Closing is the script's EOF on stdin: without it, a script that reads all of stdin waits forever.
						if (client.cgi->body_bytes_written == body.size())
						{
							close(client.cgi->input_fd);
							client.cgi->input_fd = -1;
						}
					}
				}
				catch (const std::exception &e)
				{
					std::cerr << "cgi pipe " << fds[i].fd << ": " << e.what() << std::endl;
					clients.erase(ownerIt);
				}
				catch(...)
				{
					clients.erase(ownerIt);
				}
				continue;
			}
			auto cit = clients.find(fds[i].fd);
			if (cit == clients.end())
				continue;
			Client &client = cit->second;
			try
			{
				// Client socket readable: one recv() per round, then parse as far as the bytes allow.
				if (fds[i].revents & POLLIN)
				{
					int errorStatus = 0;
					char tmp[4096];
					ssize_t n = recv(fds[i].fd, tmp, sizeof(tmp), 0);
					if (n <= 0)
					{
						clients.erase(cit);
						continue;
					}
					// Discard, and no touch(): a client that never stops sending must still hit kLingerLimit.
					if (client.state == ClientState::Lingering)
						continue;
					client.readBuffer.append(tmp, n);
					ParseStatus status = ParseStatus::NeedMore;
					if (client.state == ClientState::ReadingHead)
					{
						status = parseRequestHead(client.readBuffer, client.request, errorStatus);
						if (status == ParseStatus::Done)
						{
							int error = bodyHeadersStatus(client.request, *client.server);
							if (error != 0)
							{
								errorStatus = error;
								status = ParseStatus::Error;
							}
							else
							{
								startBody(client.request, client.bodyReader, maxBodySizeFor(client.request.path, *client.server));
								client.state = ClientState::ReadingBody;
							}
						}
					}
					// Not "else if": a head that just finished may have its body already in readBuffer, and poll would not wake us for it.
					if (client.state == ClientState::ReadingBody)
					{
						status = parseRequestBody(client.readBuffer, client.request, client.bodyReader, errorStatus);
						if (status == ParseStatus::Done)
							client.state = buildResponse(client);
					}
					// One place for the errors of the head, the body headers and the body.
					if (status == ParseStatus::Error)
					{
						client.writeBuffer = serializeResponse(errorResponse(errorStatus, *client.server));
						client.lingerAfterWrite = true;
						client.state = ClientState::WritingResponse;
					}
					client.touch();
				}

				// Client socket writable: one send() per round. A file goes out in chunks, read only when writeBuffer is empty, so memory stays small.
				if (fds[i].revents & POLLOUT)
				{
					ssize_t n = send(fds[i].fd, client.writeBuffer.data() + client.bytesSent, client.writeBuffer.size() - client.bytesSent, 0);
					if (n <= 0)
					{
						clients.erase(cit);
						continue;
					}
					client.bytesSent += n;
					client.touch();
					if (client.bytesSent == client.writeBuffer.size())
					{
						if (client.fileBytesLeft == 0)
						{
							// close() with unread bytes makes the kernel send a reset, and the client can lose the
							// response. So only end our side, and keep reading until the client closes too.
							if (client.lingerAfterWrite && shutdown(client.fd, SHUT_WR) == 0)
								client.state = ClientState::Lingering;
							else
								clients.erase(cit);
							continue;
						}
						else
						{
							std::size_t want = std::min(kFileChunkSize, client.fileBytesLeft);
							char buf[kFileChunkSize];
							ssize_t r = read(client.fileFd, buf, want);
							if (r <= 0)
							{
								clients.erase(cit);
								continue;
							}
							else
							{
								client.writeBuffer.assign(buf, r);
								client.bytesSent = 0;
								client.fileBytesLeft -= r;
							}
						}
					}
				}

				// Hang-up or error with nothing left to read or write: the client is gone.
				if ((fds[i].revents & (POLLHUP | POLLERR)) && !(fds[i].revents & (POLLIN | POLLOUT)))
				{
					clients.erase(cit);
					continue;
				}
			}
			catch (const std::exception &e)
			{
				std::cerr << "client " << fds[i].fd << ": " << e.what() << std::endl;
				clients.erase(cit);
			}
			catch(...)
			{
				clients.erase(cit);
			}
		}
		// After every round, also when poll timed out: 408 or close for clients idle too long.
		closeIdleClients(clients);
		finishCgiClients(clients);
	}
}
