"""Tests for A5: hand requests to B and send responses."""

import socket

from helpers import HOST, TIMEOUT, read_response, send, webserv

CONFIG = "conf/default.conf"
PORT = 8080        # must be the same ports as "listen" in CONFIG
OTHER_PORT = 8081

REQUEST = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n"


# Each client knows which ServerConfig its listening socket belongs to (8080 and 8081 serve different roots)

def test_each_port_answers_with_its_own_server():
    with webserv(CONFIG, port=PORT):
        first = send(REQUEST, port=PORT)
        other = send(REQUEST, port=OTHER_PORT)
        assert first.status == 200
        assert other.status == 200
        assert first.body != other.body


# When B's parser says a request is complete, A asks B for a Response and sends its bytes

def test_complete_request_gets_a_response():
    with webserv(CONFIG, port=PORT):
        response = send(REQUEST, port=PORT)
        assert response.status == 200


def test_response_has_exact_content_length():
    with webserv(CONFIG, port=PORT):
        response = send(REQUEST, port=PORT)
        assert int(response.headers["content-length"]) == len(response.body)


def test_request_sent_in_pieces_gets_one_response():
    with webserv(CONFIG, port=PORT):
        response = send("GET / HT", "TP/1.1\r\nHost: loc", "alhost\r\n\r\n", port=PORT)
        assert response.status == 200


def test_malformed_request_gets_an_error_response():
    with webserv(CONFIG, port=PORT):
        response = send("GARBAGE\r\n\r\n", port=PORT)
        assert response.status == 400


def test_client_that_stops_sending_still_gets_its_response():
    # Like printf ... | nc: the client sends the request, then closes its sending side.
    # poll() can report POLLIN and POLLHUP together for this client: the request must still be answered.
    with webserv(CONFIG, port=PORT):
        with socket.create_connection((HOST, PORT), timeout=TIMEOUT) as connection:
            connection.sendall(REQUEST.encode())
            connection.shutdown(socket.SHUT_WR)
            response = read_response(connection)
        assert response.status == 200


# After sending, the connection is closed (Connection: close)

def test_response_says_connection_close():
    with webserv(CONFIG, port=PORT):
        response = send(REQUEST, port=PORT)
        assert response.headers["connection"] == "close"


def test_error_response_says_connection_close():
    with webserv(CONFIG, port=PORT):
        response = send("GARBAGE\r\n\r\n", port=PORT)
        assert response.headers["connection"] == "close"


def test_server_closes_the_connection_after_the_response():
    with webserv(CONFIG, port=PORT):
        with socket.create_connection((HOST, PORT), timeout=TIMEOUT) as connection:
            connection.sendall(REQUEST.encode())
            read_response(connection)
            assert connection.recv(1) == b""


# Not tested here, shown in the PR instead:
# - "sends its bytes only when poll() reports the socket writable": a code rule, checked in review.
# - "partial sends resume where they stopped": today's responses are a few bytes and always leave
#   in one send(). It is tested with large files in A7.
