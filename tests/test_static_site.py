"""Tests for X4: the static demo site end to end, through the real config."""

from helpers import ROOT, send, webserv

CONFIG = "conf/default.conf"
PORT = 8080   # must be the same port as "listen" in CONFIG
OTHER_PORT = 8081


def test_site_a_index_returns_200():
    with webserv(CONFIG, port=PORT):
        response = send("GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)
        assert response.status == 200


def test_site_a_index_is_the_real_page():
    with webserv(CONFIG, port=PORT):
        response = send("GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)
        assert b"Site A" in response.body


def test_site_a_css_returns_200():
    with webserv(CONFIG, port=PORT):
        response = send("GET /style.css HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)
        assert response.status == 200


def test_site_a_css_has_css_content_type():
    with webserv(CONFIG, port=PORT):
        response = send("GET /style.css HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)
        assert response.headers["content-type"].startswith("text/css")


def test_site_a_image_returns_200():
    with webserv(CONFIG, port=PORT):
        response = send("GET /image.png HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)
        assert response.status == 200


def test_site_a_png_has_png_content_type():
    with webserv(CONFIG, port=PORT):
        response = send("GET /image.png HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)
        assert response.headers["content-type"].startswith("image/png")


def test_site_a_image_is_the_real_file():
    with webserv(CONFIG, port=PORT):
        response = send("GET /image.png HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)
        assert (ROOT / "www/site-a/image.png").read_bytes() == response.body


def test_site_b_index_returns_200():
    with webserv(CONFIG, port=OTHER_PORT):
        response = send("GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n", port=OTHER_PORT)
        assert response.status == 200


def test_site_b_index_is_the_real_page():
    with webserv(CONFIG, port=OTHER_PORT):
        response = send("GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n", port=OTHER_PORT)
        assert b"Site B" in response.body
