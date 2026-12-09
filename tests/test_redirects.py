"""Checks on redirects with "return" (B10), checked against NGINX 1.24:
- a location with return answers with its code and a Location with its target,
  copied as it is: without the query, and the same for every path under it;
- return comes before anything on disk (a file, a folder with autoindex on)."""

import tempfile
from pathlib import Path

from helpers import send, webserv

DEFAULT_CONFIG = "conf/default.conf"
DEFAULT_PORT = 8080
PORT = 8097

# One location per case. PORT and ROOT are replaced when the test writes the file.
REDIRECT_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    location /r301 { return 301 /new; }
    location /r302 { return 302 /new; }
    location /r303 { return 303 /new; }
    location /r307 { return 307 /new; }
    location /r308 { return 308 /new; }
    location /out { return 302 http://example.com/x; }
    location /file { return 301 /new; }
    location /list { autoindex on; return 302 /new; }
}
"""


def get(path, port=DEFAULT_PORT):
    """Sends a GET for path and returns the Response."""
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=port)


def write_config(folder):
    """Writes REDIRECT_CONFIG into folder, with folder as the root, and returns its path."""
    config = folder / "redirects.conf"
    config.write_text(REDIRECT_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(folder)))
    return config


def test_return_sends_its_code_and_target():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        response = get("/old")
        assert response.status == 301
        assert response.headers["location"] == "/new"
        assert response.headers["content-type"] == "text/html"
        assert b"<h1>301 Moved Permanently</h1>" in response.body


def test_target_is_copied_without_the_query():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        assert get("/old?x=1").headers["location"] == "/new"


def test_every_path_under_the_location_goes_to_the_same_target():
    with webserv(DEFAULT_CONFIG, port=DEFAULT_PORT):
        response = get("/old/foto.png")
        assert response.status == 301
        assert response.headers["location"] == "/new"


def test_every_redirect_code():
    codes = [(301, "Moved Permanently"), (302, "Found"), (303, "See Other"),
             (307, "Temporary Redirect"), (308, "Permanent Redirect")]
    with tempfile.TemporaryDirectory() as tmp:
        config = write_config(Path(tmp))
        with webserv(str(config), port=PORT):
            for code, phrase in codes:
                response = get(f"/r{code}", port=PORT)
                assert response.status == code, f"/r{code}"
                assert response.headers["location"] == "/new", f"/r{code}"
                assert f"<h1>{code} {phrase}</h1>".encode() in response.body


def test_a_full_url_is_copied_as_it_is():
    with tempfile.TemporaryDirectory() as tmp:
        config = write_config(Path(tmp))
        with webserv(str(config), port=PORT):
            response = get("/out", port=PORT)
            assert response.status == 302
            assert response.headers["location"] == "http://example.com/x"


def test_return_comes_before_a_file_on_disk():
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        config = write_config(folder)
        (folder / "file").write_text("x")    # without return, this would be a 200
        with webserv(str(config), port=PORT):
            response = get("/file", port=PORT)
            assert response.status == 301
            assert response.headers["location"] == "/new"


def test_return_comes_before_the_folder_listing():
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        config = write_config(folder)
        (folder / "list").mkdir()            # no index and autoindex on: without return, the listing
        with webserv(str(config), port=PORT):
            response = get("/list/", port=PORT)
            assert response.status == 302
            assert response.headers["location"] == "/new"
