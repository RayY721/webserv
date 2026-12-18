#include "Client.hpp"
#include <unistd.h>
#include <poll.h>

Client::Client(int fd, const ServerConfig* server, unsigned short port)
	: fd(fd), server(server), port(port), lastActivity(Clock::now())
{
}

Client::~Client()
{
	close(fd);
	if (fileFd != -1)
		close(fileFd);
}

short Client::pollEvents() const
{
	if (state == ClientState::ReadingHead || state == ClientState::ReadingBody || state == ClientState::Lingering)
		return POLLIN;
	else if (state == ClientState::WritingResponse)
		return POLLOUT;
	else
		return 0;
}

void Client::touch()
{
	lastActivity = Clock::now();
}

bool Client::isIdleLongerThan(std::chrono::seconds limit) const
{
	return ((Clock::now() - lastActivity) > limit);
}

void Client::resetForNextRequest()
{
	state = ClientState::ReadingHead;
	writeBuffer.clear();
	bytesSent = 0;
	request = Request();
	response = Response();
	bodyReader = BodyReader();
	cgi.reset();
	if (fileFd != -1)
		close(fileFd);
	fileFd = -1;
	fileBytesLeft = 0;
	closeAfterWrite = false;
	lingerAfterWrite = false;
}