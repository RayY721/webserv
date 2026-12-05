"""Checks on error pages (B7), with the demo site of conf/default.conf (C6):
- 8080 has error_page 404 www/errors/404.html: a 404 sends that file.
- Without an error_page for a status, or if its file can't be read, a built-in
  page. The status is the error's in both cases, for B's errors and for A's."""

import pathlib
import shutil
import tempfile

from helpers import ROOT, send, webserv

CONFIG = "conf/default.conf"
PORT = 8080          # www/site-a, error_page 404
OTHER_PORT = 8081    # www/site-b, no error_page
SITE = ROOT / "www/site-a"


def get(path, port=PORT):
    """Sends a GET for path and returns the Response."""
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=port)


def test_configured_page_is_sent_with_the_error_status():
    with webserv(CONFIG, port=PORT):
        response = get("/missing.html")
        assert response.status == 404
        assert response.headers["content-type"] == "text/html"
        assert response.body == (ROOT / "www/errors/404.html").read_bytes()


def test_built_in_page_without_error_page():
    with webserv(CONFIG, port=PORT):
        response = get("/missing.html", port=OTHER_PORT)
        assert response.status == 404
        assert response.headers["content-type"] == "text/html"
        assert b"<h1>404 Not Found</h1>" in response.body


def test_built_in_page_for_every_status():
    folder = SITE / "b7_test_empty"
    shutil.rmtree(folder, ignore_errors=True)
    try:
        folder.mkdir()
        with webserv(CONFIG, port=PORT):
            # 8080 has a page for 404 only: the others get the built-in one,
            # also the errors found by the parser (part A sends those).
            cases = [
                ("GET /b7_test_empty/ HTTP/1.1\r\nHost: localhost\r\n\r\n", 403),
                ("GET /b7_test_empty HTTP/1.1\r\nHost: localhost\r\n\r\n", 301),
                ("GARBAGE\r\n\r\n", 400),
                ("PUT / HTTP/1.1\r\nHost: localhost\r\n\r\n", 405),
                ("GET / HTTP/2.0\r\nHost: localhost\r\n\r\n", 505),
            ]
            for request, status in cases:
                response = send(request, port=PORT)
                assert response.status == status, request
                assert f"<h1>{status} ".encode() in response.body, request
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def test_built_in_page_never_shows_the_path():
    with webserv(CONFIG, port=PORT):
        response = get("/%3Cscript%3Ealert(1)%3C/script%3E", port=OTHER_PORT)
        assert response.status == 404
        assert b"<script>" not in response.body


CUSTOM_PORT = 8096
CUSTOM_CONFIG = """server {
    listen 127.0.0.1:8096;
    root www/site-a;
    error_page 400 PAGES/400.html;
    error_page 403 PAGES/403.html;
    error_page 404 PAGES/missing.html;
    error_page 405 PAGES/a_folder;
}
"""


def test_error_pages_of_a_config():
    folder = SITE / "b7_test_empty"
    shutil.rmtree(folder, ignore_errors=True)
    with tempfile.TemporaryDirectory() as pages:
        # 400 and 403 are real pages; missing.html is never created; a_folder is a folder
        (pathlib.Path(pages) / "400.html").write_text("<h1>our 400</h1>")
        (pathlib.Path(pages) / "403.html").write_text("<h1>our 403</h1>")
        (pathlib.Path(pages) / "a_folder").mkdir()
        config = pathlib.Path(pages) / "test.conf"
        config.write_text(CUSTOM_CONFIG.replace("PAGES", pages))
        try:
            folder.mkdir()
            with webserv(str(config), port=CUSTOM_PORT):
                # the page of the config, with the error's status: for B's errors...
                response = get("/b7_test_empty/", port=CUSTOM_PORT)
                assert response.status == 403
                assert response.body == b"<h1>our 403</h1>"
                # ...and for A's (the parser's 400)
                response = send("GARBAGE\r\n\r\n", port=CUSTOM_PORT)
                assert response.status == 400
                assert response.body == b"<h1>our 400</h1>"
                # a page that doesn't exist, or is a folder: the built-in one, same status
                response = get("/missing.html", port=CUSTOM_PORT)
                assert response.status == 404
                assert b"<h1>404 " in response.body
                response = send("PUT / HTTP/1.1\r\nHost: localhost\r\n\r\n", port=CUSTOM_PORT)
                assert response.status == 405
                assert b"<h1>405 " in response.body
        finally:
            shutil.rmtree(folder, ignore_errors=True)
