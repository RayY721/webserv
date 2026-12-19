"""Checks on the body size limit and body headers (B13), like NGINX 1.24:
- a Content-Length over client_max_body_size gets 413 before anything else
  (before 404, 405 and return), decided from the header alone;
- exactly the limit is accepted;
- a location's own client_max_body_size replaces the server's, smaller or bigger;
- a Transfer-Encoding other than chunked gets 501, chunked together with
  Content-Length gets 400 (request smuggling);
- Transfer-Encoding in an HTTP/1.0 request gets 400 (it doesn't exist in 1.0);
- no length at all means no body (RFC 9112): no 411;
- a client still sending its body when the 413 goes out can read it (lingering close)."""

import socket
import tempfile
from pathlib import Path

from helpers import HOST, TIMEOUT, read_response, send, webserv

PORT = 8100
LIMIT = 100

# / only allows GET, /up allows POST, /save saves uploads, /old redirects,
# /small and /big save uploads with their own limit. PORT, ROOT and LIMIT are replaced when the test writes the file.
LIMIT_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    client_max_body_size LIMIT;
    location / { methods GET; }
    location /up { methods GET POST; }
    location /save { methods POST; upload_store ROOT/save; }
    location /old { return 301 /new; }
    location /small { methods POST; upload_store ROOT/save; client_max_body_size 10; }
    location /big { methods POST; upload_store ROOT/save; client_max_body_size 1k; }
}
"""


def request(method, path, extra="", body=""):
    """Sends method path with extra header lines and a body, and returns the Response."""
    return send(f"{method} {path} HTTP/1.1\r\nHost: localhost\r\n{extra}\r\n{body}", port=PORT)


def setup(root):
    """Writes the config and two files into root, and returns the config."""
    config = root / "limit.conf"
    text = LIMIT_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(root)).replace("LIMIT", str(LIMIT))
    config.write_text(text)
    (root / "index.html").write_text("index")
    (root / "up").mkdir()
    (root / "up" / "a.txt").write_text("a")
    (root / "save").mkdir()
    return config


def test_too_big_gets_413():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # Refused from the header alone, so no body is sent.
            response = request("POST", "/up/a.txt", extra=f"Content-Length: {LIMIT + 1}\r\n")
            assert response.status == 413
            assert b"<h1>413 Content Too Large</h1>" in response.body


def test_413_comes_before_404_405_and_return():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        too_big = f"Content-Length: {LIMIT + 1}\r\n"
        with webserv(str(config), port=PORT):
            assert request("POST", "/nada", extra=too_big).status == 413          # else 404
            assert request("POST", "/index.html", extra=too_big).status == 413    # else 405
            assert request("POST", "/old", extra=too_big).status == 413           # else 301


def test_limit_itself_is_accepted():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = request("GET", "/up/a.txt", extra=f"Content-Length: {LIMIT}\r\n", body="x" * LIMIT)
            assert response.status == 200


def chunked(size):
    return f"{size:x}\r\n{'x' * size}\r\n0\r\n\r\n"


def test_location_limit_replaces_the_servers():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            for path, limit in (("/small/a", 10), ("/big/a", 1024), ("/save/a", LIMIT)):
                for size, status in ((limit, 201), (limit + 1, 413)):
                    length = f"Content-Length: {size}\r\n"
                    assert request("POST", path, extra=length, body="x" * size).status == status, (path, size)
                    # A chunked body has no length in the headers: checked while reading it.
                    response = request("POST", path, extra="Transfer-Encoding: chunked\r\n", body=chunked(size))
                    assert response.status == status, (path, size, "chunked")


def test_other_transfer_encoding_gets_501():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("POST", "/up/a.txt", extra="Transfer-Encoding: gzip\r\n").status == 501


def test_chunked_with_content_length_gets_400():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        both = "Content-Length: 5\r\nTransfer-Encoding: chunked\r\n"
        with webserv(str(config), port=PORT):
            assert request("POST", "/up/a.txt", extra=both, body="0\r\n\r\n").status == 400


def test_chunked_in_any_case_is_accepted():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # "0\r\n\r\n" is an empty chunked body: one chunk of size 0.
            response = request("GET", "/up/a.txt", extra="Transfer-Encoding: Chunked\r\n", body="0\r\n\r\n")
            assert response.status == 200


def test_no_length_is_not_refused():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # No Content-Length and no Transfer-Encoding: no body, so nothing to refuse (no 411).
            # The exact answer will change with uploads (B14), so only B13's codes are checked.
            response = request("POST", "/up/a.txt")
            assert response.status not in (400, 411, 413, 501)


def test_evaluation_curl_under_the_limit():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        body = "BODY IS HERE"
        extra = f"Content-Type: plain/text\r\nContent-Length: {len(body)}\r\n"
        with webserv(str(config), port=PORT):
            # Under the limit, the body is accepted: saved as an upload (B14b), 201 Created.
            # A POST to a regular file like /up/a.txt gets 405 since B18, like NGINX.
            assert request("POST", "/save/body.txt", extra=extra, body=body).status == 201
            assert (Path(tmp) / "save" / "body.txt").read_text() == body


def test_transfer_encoding_in_http10_gets_400():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # request() always writes HTTP/1.1, so these are written by hand.
            chunked = "POST /up/a.txt HTTP/1.0\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n"
            gzip = "POST /up/a.txt HTTP/1.0\r\nHost: localhost\r\nTransfer-Encoding: gzip\r\n\r\n"
            assert send(chunked, port=PORT).status == 400
            assert send(gzip, port=PORT).status == 400    # 400 before 501, like NGINX


def test_biggest_content_length_gets_413():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # The biggest value the parser lets through: stoull must handle it without crashing.
            response = request("POST", "/up/a.txt", extra="Content-Length: 9223372036854775807\r\n")
            assert response.status == 413


def test_501_comes_before_404_and_return():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        gzip = "Transfer-Encoding: gzip\r\n"
        with webserv(str(config), port=PORT):
            assert request("POST", "/nada", extra=gzip).status == 501    # else 404
            assert request("POST", "/old", extra=gzip).status == 501     # else 301


# Lingering close: closing a socket with unread bytes makes the kernel send a reset, and the client can
# lose the response. BIG_BODY is far more than the socket buffers hold, so sendall() only finishes if
# webserv keeps reading after its answer.
BIG_BODY = b"x" * (8 * 1024 * 1024)


def upload_then_read(head, body):
    """Sends the whole body before reading the answer, and checks that the connection ends without a reset."""
    with socket.create_connection((HOST, PORT), timeout=TIMEOUT) as connection:
        connection.sendall(head.encode())
        connection.sendall(body)
        response = read_response(connection)
        assert connection.recv(4096) == b""
        return response


def test_413_is_readable_after_a_big_upload():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        head = f"POST /up/a.txt HTTP/1.1\r\nHost: localhost\r\nContent-Length: {len(BIG_BODY)}\r\n\r\n"
        with webserv(str(config), port=PORT):
            assert upload_then_read(head, BIG_BODY).status == 413


def test_413_is_readable_after_a_big_chunked_upload():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        head = "POST /up/a.txt HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n"
        body = f"{len(BIG_BODY):x}\r\n".encode() + BIG_BODY + b"\r\n0\r\n\r\n"
        with webserv(str(config), port=PORT):
            assert upload_then_read(head, body).status == 413
