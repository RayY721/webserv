"""Checks on allowed methods per route (B11):
- a method the location doesn't accept gets 405 with an Allow header listing the
  ones it does accept, in the order GET, POST, DELETE;
- it comes before anything else: before the disk, and before a return (B10).
NGINX has no exact equivalent of "methods" (limit_except gives 403), so this
follows the subject and the issue."""

import tempfile
from pathlib import Path

from helpers import send, webserv

DEFAULT_CONFIG = "conf/default.conf"
DEFAULT_PORT = 8080
PORT = 8098

# Methods written out of order on purpose. PORT and ROOT are replaced when the test writes the file.
METHODS_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    location /reversed { methods POST GET; }
    location /nopost { methods DELETE GET; }
}
"""


def request(method, path, port=DEFAULT_PORT, extra=""):
    """Sends method path and returns the Response. extra: more header lines."""
    return send(f"{method} {path} HTTP/1.1\r\nHost: localhost\r\n{extra}\r\n", port=port)


def write_config(folder):
    """Writes METHODS_CONFIG into folder, with folder as the root, and returns its path."""
    config = folder / "methods.conf"
    config.write_text(METHODS_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(folder)))
    return config


def test_method_not_allowed_gets_405_with_allow():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        response = request("DELETE", "/index.html")
        assert response.status == 405
        assert response.headers["allow"] == "GET"
        assert response.headers["content-type"] == "text/html"
        assert b"<h1>405 Method Not Allowed</h1>" in response.body


def test_post_where_only_get_is_allowed():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        # Content-Length: 0, so a later check for a POST without a length (411) doesn't get in the way.
        response = request("POST", "/index.html", extra="Content-Length: 0\r\n")
        assert response.status == 405
        assert response.headers["allow"] == "GET"


def test_allowed_method_goes_on():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        assert request("GET", "/index.html").status == 200


def test_405_comes_before_the_disk():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        # The file doesn't exist, but the method is checked first: 405, not 404.
        response = request("DELETE", "/b11_test_missing.html")
        assert response.status == 405
        assert response.headers["allow"] == "GET"


def test_405_comes_before_return():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        # /old has "return 301 /new" and only allows GET.
        response = request("DELETE", "/old")
        assert response.status == 405
        assert response.headers["allow"] == "GET"
        assert "location" not in response.headers
        assert request("GET", "/old").status == 301


def test_allow_follows_the_enum_order():
    with tempfile.TemporaryDirectory() as tmp:
        config = write_config(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("DELETE", "/reversed", port=PORT).headers["allow"] == "GET, POST"
            response = request("DELETE", "/reversed", port=PORT)
            assert response.status == 405
            assert response.headers["allow"] == "GET, POST"
