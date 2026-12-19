"""Checks on a POST to a regular file (B18), like NGINX:
- a POST to a regular file, or to a folder whose index file is a regular file, gets 405;
- a POST to a folder listing (autoindex on, no index file) gets 403, like NGINX;
- a missing file still gets 404, and a folder without '/' still gets 301 (NGINX looks at the file first);
- a GET to the same file still gets 200, and the file is not changed."""

import tempfile
from pathlib import Path

from helpers import send, webserv

PORT = 8101

# PORT and ROOT are replaced when the test writes the file.
POST_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    index index.html;
    location / { methods GET POST; }
    location /list { methods GET POST; autoindex on; }
}
"""


def request(method, path, body=""):
    """Sends method path with this body, and returns the Response."""
    head = f"{method} {path} HTTP/1.1\r\nHost: localhost\r\nContent-Length: {len(body)}\r\n\r\n"
    return send(head + body, port=PORT)


def setup(root):
    """Writes the config, a file and a folder with an index file, and returns the config."""
    config = root / "post.conf"
    config.write_text(POST_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(root)))
    (root / "a.txt").write_text("a")
    (root / "folder").mkdir()
    (root / "folder" / "index.html").write_text("index")
    (root / "list").mkdir()
    (root / "list" / "a.txt").write_text("a")
    return config


def test_post_to_a_file_gets_405():
    # Nothing could use the body, so it isn't answered like a GET.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("POST", "/a.txt", body="hola").status == 405
            assert (Path(tmp) / "a.txt").read_text() == "a"    # the file is not changed


def test_post_to_a_folder_index_gets_405():
    # The folder's index file is a regular file too.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("POST", "/folder/", body="hola").status == 405


def test_post_to_a_missing_file_gets_404():
    # NGINX looks at the file before the method.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("POST", "/missing.txt", body="hola").status == 404


def test_post_to_a_folder_without_slash_gets_301():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = request("POST", "/folder", body="hola")
            assert response.status == 301
            assert response.headers["location"] == "/folder/"


def test_get_to_the_same_file_still_works():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = request("GET", "/a.txt")
            assert response.status == 200
            assert response.body == b"a"


def test_post_to_a_folder_listing_gets_403():
    # Only a GET gets the listing; a POST ends on the 403 for a folder without index, like NGINX.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("POST", "/list/", body="hola").status == 403
            response = request("GET", "/list/")
            assert response.status == 200
            assert b"a.txt" in response.body
