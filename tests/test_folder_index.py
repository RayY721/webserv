"""Checks on folders (B8), with the demo site of conf/default.conf (C6):
www/site-a on 8080, www/site-b on 8081.
- A folder sends its index file, or 403 if it has none we can send.
- A folder asked for without the final '/' gets a 301 to the same path with it."""

import os

from helpers import ROOT, send, webserv

CONFIG = "conf/default.conf"
PORT = 8080          # www/site-a
OTHER_PORT = 8081    # www/site-b
SITE = ROOT / "www/site-a"


def get(path, port=PORT):
    """Sends a GET for path and returns the Response."""
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=port)


def test_each_port_sends_its_own_index():
    with webserv(CONFIG, port=PORT):
        for port, site in [(PORT, "www/site-a"), (OTHER_PORT, "www/site-b")]:
            response = get("/", port=port)
            assert response.status == 200, port
            assert response.headers["content-type"] == "text/html", port
            assert response.body == (ROOT / site / "index.html").read_bytes(), port


def test_folder_without_index_gets_403():
    folder = SITE / "b8_test_empty"
    folder.mkdir(exist_ok=True)
    try:
        with webserv(CONFIG, port=PORT):
            assert get("/b8_test_empty/").status == 403
    finally:
        folder.rmdir()


def test_index_without_read_permission_gets_403():
    if os.geteuid() == 0:
        return      # root can read anything: this case can't happen as root
    folder = SITE / "b8_test_secret"
    index = folder / "index.html"
    folder.mkdir(exist_ok=True)
    index.write_text("<h1>secret</h1>")
    index.chmod(0o000)
    try:
        with webserv(CONFIG, port=PORT):
            assert get("/b8_test_secret/").status == 403
    finally:
        index.chmod(0o644)
        index.unlink()
        folder.rmdir()


def test_locked_folder_gets_403():
    if os.geteuid() == 0:
        return      # root can enter any folder: this case can't happen as root
    folder = SITE / "b8_test_locked"
    index = folder / "index.html"
    folder.mkdir(exist_ok=True)
    index.write_text("<h1>locked</h1>")
    folder.chmod(0o000)
    try:
        with webserv(CONFIG, port=PORT):
            assert get("/b8_test_locked/").status == 403
    finally:
        folder.chmod(0o755)
        index.unlink()
        folder.rmdir()

def test_folder_without_final_slash_gets_301():
    folder = SITE / "b8_test_dir"
    folder.mkdir(exist_ok=True)
    try:
        with webserv(CONFIG, port=PORT):
            cases = [
                ("/b8_test_dir", "/b8_test_dir/"),
                ("/b8_test_dir?x=1&y=2", "/b8_test_dir/?x=1&y=2"),
            ]
            for path, location in cases:
                response = get(path)
                assert response.status == 301, path
                assert response.headers["location"] == location, path
    finally:
        folder.rmdir()


def test_redirect_encodes_the_path_again():
    folders = [
        (SITE / "b8 test dir", "/b8%20test%20dir", "/b8%20test%20dir/"),
        (SITE / "b8_test_año", "/b8_test_a%C3%B1o", "/b8_test_a%C3%B1o/"),
    ]
    for folder, _, _ in folders:
        folder.mkdir(exist_ok=True)
    try:
        with webserv(CONFIG, port=PORT):
            for _, path, location in folders:
                response = get(path)
                assert response.status == 301, path
                assert response.headers["location"] == location, path
    finally:
        for folder, _, _ in folders:
            folder.rmdir()