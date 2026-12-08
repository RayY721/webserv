"""Tests for A7: stream large files without stalling the loop."""

import contextlib
import socket
import subprocess
import time

from helpers import HOST, ROOT, send, webserv

CONFIG = "conf/default.conf"
PORT = 8080   # must be the same port as "listen" in CONFIG
BIG_FILE = ROOT / "www/site-a/a7_big.bin"
BIG_SIZE = 100 * 1024 * 1024
SMALL_PAGE_LIMIT = 1.0      # seconds
MEMORY_LIMIT_KB = 20 * 1024  # the whole file would be 100 MB, twice


@contextlib.contextmanager
def big_file():
    """A 100 MB file in the site, deleted at the end even if the test fails."""
    pattern = bytes(range(256))
    BIG_FILE.write_bytes(pattern * (BIG_SIZE // len(pattern)))
    try:
        yield
    finally:
        BIG_FILE.unlink()


def request(path):
    return f"GET /{path} HTTP/1.1\r\nHost: localhost\r\n\r\n".encode()


def read_head(connection):
    """Reads until the end of the headers. Returns the headers and the body bytes already received."""
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = connection.recv(65536)
        if not chunk:
            raise AssertionError(f"connection closed before the end of the headers: {data!r}")
        data += chunk
    head, body = data.split(b"\r\n\r\n", 1)
    headers = {}
    for line in head.decode().split("\r\n")[1:]:
        name, value = line.split(":", 1)
        headers[name.strip().lower()] = value.strip()
    return headers, bytearray(body)


def read_body(connection, body, length):
    """helpers.send() is too slow for 100 MB, so the body is read here into a bytearray."""
    while len(body) < length:
        chunk = connection.recv(1024 * 1024)
        if not chunk:
            break
        body += chunk
    return body


def memory_kb(process):
    result = subprocess.run(["ps", "-o", "rss=", "-p", str(process.pid)], capture_output=True, text=True)
    return int(result.stdout.strip())


def test_big_file_arrives_complete():
    with big_file(), webserv(CONFIG, port=PORT):
        with socket.create_connection((HOST, PORT), timeout=10) as big:
            big.sendall(request(BIG_FILE.name))
            headers, body = read_head(big)
            assert headers["content-length"] == str(BIG_SIZE)
            body = read_body(big, body, BIG_SIZE)
            assert body == BIG_FILE.read_bytes()


def test_small_page_is_not_delayed_by_big_download():
    with big_file(), webserv(CONFIG, port=PORT):
        with socket.create_connection((HOST, PORT), timeout=10) as big:
            big.sendall(request(BIG_FILE.name))
            read_head(big)
            # The big download is now running, and stays unfinished: nobody reads it.

            start = time.monotonic()
            response = send(request("index.html").decode(), port=PORT)
            elapsed = time.monotonic() - start
            assert response.status == 200
            assert elapsed < SMALL_PAGE_LIMIT


def test_big_download_still_completes_after_small_page():
    with big_file(), webserv(CONFIG, port=PORT):
        with socket.create_connection((HOST, PORT), timeout=10) as big:
            big.sendall(request(BIG_FILE.name))
            headers, body = read_head(big)
            send(request("index.html").decode(), port=PORT)
            body = read_body(big, body, BIG_SIZE)
            assert len(body) == BIG_SIZE


def test_memory_stays_small_during_big_download():
    with big_file(), webserv(CONFIG, port=PORT) as process:
        with socket.create_connection((HOST, PORT), timeout=10) as big:
            big.sendall(request(BIG_FILE.name))
            read_head(big)
            time.sleep(0.5)  # let webserv fill the socket buffers and wait for POLLOUT
            assert memory_kb(process) < MEMORY_LIMIT_KB
