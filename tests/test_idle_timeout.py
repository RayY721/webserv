"""Tests for A6: timeouts for idle clients."""

import socket

from helpers import HOST, read_response, webserv

CONFIG = "conf/default.conf"
PORT = 8080   # must be the same port as "listen" in CONFIG

# webserv closes a client 60 to 61 s after its last activity (60 s limit, checked every second).
# 70 s leaves room for a slow machine. A server that never closes makes recv() time out, so the test fails instead of hanging.
WAIT = 70


# Using the poll() timeout, a client silent for 60 s is closed (with 408 if it sent half a request);
# nc localhost 8080 with no input does not hang forever
#
# Both parts are in one test because each one takes 60 s. The two clients' timers run at the same time,
# so checking the second client adds almost no wait.

def test_idle_clients_are_closed():
    with webserv(CONFIG, port=PORT):
        silent = socket.create_connection((HOST, PORT), timeout=WAIT)
        half = socket.create_connection((HOST, PORT), timeout=WAIT)
        with silent, half:
            half.sendall(b"GET / HTTP/1.1\r\nHost: loc")

            assert silent.recv(4096) == b""

            response = read_response(half)
            assert response.status == 408
            assert half.recv(4096) == b""
