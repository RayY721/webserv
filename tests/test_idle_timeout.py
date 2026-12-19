"""Tests for A6: timeouts for idle clients, and for clients in a lingering close."""

import socket
import time

from helpers import HOST, read_response, webserv

CONFIG = "conf/default.conf"
PORT = 8080   # must be the same port as "listen" in CONFIG

# webserv closes a client 60 to 61 s after its last activity (60 s limit, checked every second).
# 70 s leaves room for a slow machine. A server that never closes makes recv() time out, so the test fails instead of hanging.
WAIT = 70


# Using the poll() timeout, a client silent for 60 s is closed (with 408 if it sent half a request,
# or a whole head and half its body: B15); nc localhost 8080 with no input does not hang forever
#
# All parts are in one test because each one takes 60 s. The clients' timers run at the same time,
# so checking the other clients adds almost no wait.

def test_idle_clients_are_closed():
    with webserv(CONFIG, port=PORT):
        silent = socket.create_connection((HOST, PORT), timeout=WAIT)
        half = socket.create_connection((HOST, PORT), timeout=WAIT)
        half_body = socket.create_connection((HOST, PORT), timeout=WAIT)
        with silent, half, half_body:
            half.sendall(b"GET / HTTP/1.1\r\nHost: loc")
            half_body.sendall(b"POST / HTTP/1.1\r\nHost: loc\r\nContent-Length: 100\r\n\r\nabc")

            assert silent.recv(4096) == b""

            response = read_response(half)
            assert response.status == 408
            assert half.recv(4096) == b""

            response = read_response(half_body)
            assert response.status == 408
            assert half_body.recv(4096) == b""


# After an early error webserv keeps reading for 5 s (checked every second), then closes.
# Sending more does not extend the limit: a client that never stops must not hold its fd forever.
def test_lingering_client_is_closed_even_if_it_keeps_sending():
    with webserv(CONFIG, port=PORT):
        with socket.create_connection((HOST, PORT), timeout=WAIT) as client:
            client.sendall(b"POST / HTTP/1.1\r\nHost: loc\r\nContent-Length: 99999999\r\n\r\n")
            assert read_response(client).status == 413

            start = time.monotonic()
            closed = False
            while not closed and time.monotonic() - start < 10:
                try:
                    client.sendall(b"x")
                    time.sleep(0.1)
                except OSError:
                    closed = True
            elapsed = time.monotonic() - start
            assert closed
            assert 4 < elapsed < 7
