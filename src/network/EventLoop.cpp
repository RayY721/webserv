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
#include "FdLimits.hpp"

static const int kPollTickMs = 1000;
static const std::chrono::seconds kIdleLimit(60);

static void closeIdleClients(std::map<int, Client> &clients)
{
	for (auto it = clients.begin(); it !=clients.end();)
	{
		try
		{
			Client &client = it->second;
			if (!client.isIdleLongerThan(kIdleLimit))
			{
				++it;
				continue;
			}
			if ((client.state == ClientState::ReadingRequest && client.readBuffer.empty()) || client.state == ClientState::WritingResponse)
			{
				it = clients.erase(it);
			}
			else if (client.state == ClientState::ReadingRequest && !client.readBuffer.empty())
			{
				client.writeBuffer = serializeResponse(errorResponse(408, *client.server));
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

void runEventLoop(const std::map<int, const ServerConfig*> &listeners)
{
	signal(SIGPIPE, SIG_IGN);

	std::map<int, Client> clients;

	while(true)
	{
		std::vector<pollfd> fds;
		try
		{
			for (const auto &entry : listeners)
				fds.push_back({entry.first, POLLIN, 0});
			for (const auto &entry : clients)
				fds.push_back({entry.first, entry.second.pollEvents(), 0});
		}
		catch (const std::exception &e)
		{
			std::cerr << "failed to build fds vector: " << e.what() << std::endl;
			continue;
		}

		int ready = poll(fds.data(), fds.size(), kPollTickMs);
		if (ready == -1)
		{
			std::cerr << "poll: " << std::strerror(errno) << std::endl;
			continue;
		}
		for (size_t i = 0; i < fds.size(); ++i)
		{
			if (fds[i].revents == 0)
				continue;

			auto lit = listeners.find(fds[i].fd);
			if (lit != listeners.end())
			{
				if (fds[i].revents & POLLIN)
				{
					int clientFd = accept(lit->first, nullptr, nullptr);
					if (clientFd == -1)
						continue;
					if (clientFd >= MAX_FDS || fcntl(clientFd, F_SETFL, O_NONBLOCK) == -1)
					{
						close(clientFd);
						continue;
					}
					try
					{
						clients.try_emplace(clientFd, clientFd, lit->second);
					}
					catch (...)
					{
						std::cerr << "accept: could not store the client, dropping it" << std::endl;
						close(clientFd);
					}
				}
				continue;
			}

			auto cit = clients.find(fds[i].fd);
			if (cit == clients.end())
				continue;
			Client &client = cit->second;
			try
			{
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
					client.readBuffer.append(tmp, n);
					ParseStatus status = parseRequestHead(client.readBuffer, client.request, errorStatus);
					if (status == ParseStatus::Done)
					{
						client.writeBuffer = serializeResponse(handleRequest(client.request, *client.server));
						client.state = ClientState::WritingResponse;
					}
					else if (status == ParseStatus::Error)
					{
						client.writeBuffer = serializeResponse(errorResponse(errorStatus, *client.server));
						client.state = ClientState::WritingResponse;
					}
					client.touch();
				}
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
						clients.erase(cit);
						continue;
					}
				}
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
		closeIdleClients(clients);
	}
}
