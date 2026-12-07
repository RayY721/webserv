"""Checks on folders (B8), with the demo site of conf/default.conf (C6):
www/site-a on 8080, www/site-b on 8081.
- A folder sends its index file, or 403 if it has none we can send.
- A folder asked for without the final '/' gets a 301 to the same path with it."""

import os
import shutil
import pathlib

from helpers import ROOT, send, webserv

CONFIG = "conf/default.conf"
PORT = 8080          # www/site-a
OTHER_PORT = 8081    # www/site-b
SITE = ROOT / "www/site-a"


def get(path, port=PORT):
    """Sends a GET for path and returns the Response."""
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=port)


def remove(folder):
    """Deletes a test folder and everything in it, also if a test left it locked."""
    if folder.exists():
        folder.chmod(0o755)
        shutil.rmtree(folder, ignore_errors=True)


def test_each_port_sends_its_own_index():
    with webserv(CONFIG, port=PORT):
        for port, site in [(PORT, "www/site-a"), (OTHER_PORT, "www/site-b")]:
            response = get("/", port=port)
            assert response.status == 200, port
            assert response.headers["content-type"] == "text/html", port
            assert response.body == (ROOT / site / "index.html").read_bytes(), port


def test_subfolder_sends_its_index():
    folder = SITE / "b8_test_sub"
    remove(folder)
    try:
        folder.mkdir()
        (folder / "index.html").write_text("<h1>sub</h1>")
        with webserv(CONFIG, port=PORT):
            response = get("/b8_test_sub/")
            assert response.status == 200
            assert response.headers["content-type"] == "text/html"
            assert response.body == b"<h1>sub</h1>"
    finally:
        remove(folder)


def test_folder_without_index_gets_403():
    folder = SITE / "b8_test_empty"
    remove(folder)
    try:
        folder.mkdir()
        with webserv(CONFIG, port=PORT):
            assert get("/b8_test_empty/").status == 403
    finally:
        remove(folder)


def test_index_without_read_permission_gets_403():
    if os.geteuid() == 0:
        return      # root can read anything: this case can't happen as root
    folder = SITE / "b8_test_secret"
    remove(folder)
    try:
        folder.mkdir()
        index = folder / "index.html"
        index.write_text("<h1>secret</h1>")
        index.chmod(0o000)
        with webserv(CONFIG, port=PORT):
            assert get("/b8_test_secret/").status == 403
    finally:
        remove(folder)


def test_locked_folder_gets_403():
    if os.geteuid() == 0:
        return      # root can enter any folder: this case can't happen as root
    folder = SITE / "b8_test_locked"
    remove(folder)
    try:
        folder.mkdir()
        (folder / "index.html").write_text("<h1>locked</h1>")
        folder.chmod(0o000)
        with webserv(CONFIG, port=PORT):
            # with and without the final '/': 403 before any redirect, like NGINX
            for path in ["/b8_test_locked/", "/b8_test_locked"]:
                assert get(path).status == 403, path
    finally:
        remove(folder)


def test_folder_without_final_slash_gets_301():
    folder = SITE / "b8_test_dir"
    remove(folder)
    try:
        folder.mkdir()
        with webserv(CONFIG, port=PORT):
            cases = [
                ("/b8_test_dir", "/b8_test_dir/"),
                ("/b8_test_dir?x=1&y=2", "/b8_test_dir/?x=1&y=2"),
                ("/uploads", "/uploads/"),      # a location with its own root
            ]
            for path, location in cases:
                response = get(path)
                assert response.status == 301, path
                assert response.headers["location"] == location, path
    finally:
        remove(folder)


def test_redirect_encodes_the_path_again():
    cases = [
        # (folder name on disk, what the client asks for, the Location we expect)
        ("b8 test dir", "/b8%20test%20dir", "/b8%20test%20dir/"),
        ("b8_test_año", "/b8_test_a%C3%B1o", "/b8_test_a%C3%B1o/"),
        ("b8_test_50%", "/b8_test_50%25", "/b8_test_50%25/"),
        # a line break must not reach the header: no Set-Cookie header in the response
        ("b8_test_x\r\nSet-Cookie: a=b", "/b8_test_x%0d%0aSet-Cookie:%20a=b",
         "/b8_test_x%0D%0ASet-Cookie%3A%20a%3Db/"),
    ]
    for name, _, _ in cases:
        remove(SITE / name)
    try:
        for name, _, _ in cases:
            (SITE / name).mkdir()
        with webserv(CONFIG, port=PORT):
            for _, path, location in cases:
                response = get(path)
                assert response.status == 301, path
                assert response.headers["location"] == location, path
                assert "set-cookie" not in response.headers, path
    finally:
        for name, _, _ in cases:
            remove(SITE / name)

CUSTOM_PORT = 8095
CUSTOM_CONFIG = """server {
    listen 127.0.0.1:8095;
    root www/site-a;
    index index.html;

    location /b8_test_custom {
        index home.htm;
    }
}
"""


def test_location_index_wins_over_the_servers():
    folder = SITE / "b8_test_custom"
    config = pathlib.Path("/tmp/b8_test.conf")
    remove(folder)
    try:
        folder.mkdir()
        (folder / "index.html").write_text("<h1>server index</h1>")
        (folder / "home.htm").write_text("<h1>location index</h1>")
        config.write_text(CUSTOM_CONFIG)
        with webserv(str(config), port=CUSTOM_PORT):
            # the location has its own index: home.htm, not index.html
            response = get("/b8_test_custom/", port=CUSTOM_PORT)
            assert response.status == 200
            assert response.headers["content-type"] == "text/html"
            assert response.body == b"<h1>location index</h1>"
            # "/" has no index of its own: the server's index.html
            response = get("/", port=CUSTOM_PORT)
            assert response.body == (SITE / "index.html").read_bytes()
    finally:
        remove(folder)
        config.unlink(missing_ok=True)

def test_index_that_is_a_folder_gets_301():
    folder = SITE / "b8_test_idxdir"
    remove(folder)
    try:
        (folder / "index.html").mkdir(parents=True)
        with webserv(CONFIG, port=PORT):
            cases = [
                ("/b8_test_idxdir/", "/b8_test_idxdir/index.html/"),
                ("/b8_test_idxdir/?x=1", "/b8_test_idxdir/index.html/?x=1"),
            ]
            for path, location in cases:
                response = get(path)
                assert response.status == 301, path
                assert response.headers["location"] == location, path
            # following it: a folder without an index
            assert get("/b8_test_idxdir/index.html/").status == 403
    finally:
        remove(folder)


def test_index_that_is_a_fifo_gets_404():
    folder = SITE / "b8_test_idxfifo"
    remove(folder)
    try:
        folder.mkdir()
        os.mkfifo(folder / "index.html")
        with webserv(CONFIG, port=PORT):
            assert get("/b8_test_idxfifo/").status == 404
    finally:
        remove(folder)
