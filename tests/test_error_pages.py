"""Checks on error pages (B7), with the demo site of conf/default.conf (C6):
- 8080 has error_page 404 www/errors/404.html: a 404 sends that file.
- Without an error_page for a status, or if its file can't be read, a built-in
  page. The status is the error's in both cases."""

import pathlib
import shutil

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
            # 8080 has a page for 404 only: a 403 gets the built-in one
            response = get("/b7_test_empty/")
            assert response.status == 403
            assert b"<h1>403 Forbidden</h1>" in response.body
            # a bad request, found by the parser, goes through the same function
            response = send("GARBAGE\r\n\r\n", port=OTHER_PORT)
            assert response.status == 400
            assert b"<h1>400 Bad Request</h1>" in response.body
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def test_built_in_page_never_shows_the_path():
    with webserv(CONFIG, port=PORT):
        response = get("/%3Cscript%3Ealert(1)%3C/script%3E", port=OTHER_PORT)
        assert b"<script>" not in response.body


CUSTOM_PORT = 8096
CUSTOM_CONFIG = """server {
    listen 127.0.0.1:8096;
    root www/site-a;
    error_page 403 /tmp/b7_test_403.html;
    error_page 404 /tmp/b7_test_missing.html;
}
"""


def test_error_page_for_another_status_and_a_missing_page():
    folder = SITE / "b7_test_empty"
    page = pathlib.Path("/tmp/b7_test_403.html")
    config = pathlib.Path("/tmp/b7_test.conf")
    shutil.rmtree(folder, ignore_errors=True)
    try:
        folder.mkdir()
        page.write_text("<h1>our 403</h1>")
        config.write_text(CUSTOM_CONFIG)
        with webserv(str(config), port=CUSTOM_PORT):
            # error_page 403: that file, with 403
            response = get("/b7_test_empty/", port=CUSTOM_PORT)
            assert response.status == 403
            assert response.body == b"<h1>our 403</h1>"
            # error_page 404 points to a file that doesn't exist:
            # the built-in page, still with 404
            response = get("/missing.html", port=CUSTOM_PORT)
            assert response.status == 404
            assert b"<h1>404 Not Found</h1>" in response.body
    finally:
        shutil.rmtree(folder, ignore_errors=True)
        page.unlink(missing_ok=True)
        config.unlink(missing_ok=True)