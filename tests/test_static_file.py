"""Checks on serving static files (B6b).
- test_static_file: the functions one by one (file types, reading, checks),
  through the static_file_test program (tests/static_file_test.cpp).
- The others: the whole server, with the demo site of conf/default.conf (C6):
  www/site-a on 8080, www/site-b on 8081."""

import os
import subprocess

from helpers import ROOT, TIMEOUT, send, webserv

TEST = ROOT / "static_file_test"


def test_static_file():
    """Builds static_file_test and runs it. It checks every case itself and
    exits with 0 only if all of them pass."""
    subprocess.run(["make", "-s", "static_file_test"], cwd=ROOT, check=True, timeout=60)
    result = subprocess.run([str(TEST)], cwd=ROOT,
                            capture_output=True, text=True, timeout=TIMEOUT)
    assert result.returncode == 0, result.stdout

CONFIG = "conf/default.conf"
PORT = 8080          # www/site-a
OTHER_PORT = 8081    # www/site-b


def get(path, port=PORT):
    """Sends a GET for path and returns the Response."""
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=port)


def test_files_are_sent_as_they_are_with_their_type():
    files = [
        ("/index.html", "text/html"),
        ("/style.css", "text/css"),
        ("/image.png", "image/png"),
    ]
    with webserv(CONFIG, port=PORT):
        for path, content_type in files:
            response = get(path)
            assert response.status == 200, path
            assert response.headers["content-type"] == content_type, path
            assert response.body == (ROOT / "www/site-a" / path[1:]).read_bytes(), path


def test_each_port_sends_its_own_site():
    with webserv(CONFIG, port=PORT):
        response = get("/index.html", port=OTHER_PORT)
        assert response.status == 200
        assert response.body == (ROOT / "www/site-b/index.html").read_bytes()


def test_missing_file_gets_404():
    with webserv(CONFIG, port=PORT):
        assert get("/missing.html").status == 404


def test_file_without_read_permission_gets_403():
    if os.geteuid() == 0:
        return      # root can read anything: this case can't happen as root
    secret = ROOT / "www/site-a/b6b_test_secret.txt"
    secret.write_text("secret")
    secret.chmod(0o000)
    try:
        with webserv(CONFIG, port=PORT):
            assert get("/" + secret.name).status == 403
    finally:
        secret.chmod(0o644)
        secret.unlink()