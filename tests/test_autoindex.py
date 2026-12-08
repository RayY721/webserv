"""Checks on folder listings (B9), with conf/default.conf: /uploads has
autoindex on (root www/uploads), / has it off (root www/site-a).
- A folder without an index file in /uploads gets its listing, like NGINX's.
- Without autoindex, or if the folder or its index can't be read: 403."""

import os
import shutil

from helpers import ROOT, send, webserv

CONFIG = "conf/default.conf"
PORT = 8080
UPLOADS = ROOT / "www/uploads"
SITE = ROOT / "www/site-a"


def get(path):
    """Sends a GET for path and returns the Response."""
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)


def remove(path):
    """Deletes a test file or folder, also if a test left it locked."""
    if path.is_dir():
        path.chmod(0o755)
        shutil.rmtree(path, ignore_errors=True)
    elif path.exists():
        path.unlink()


def test_listing_like_nginx():
    names = ["b9_test_sub", "b9_test_b.txt", "b9_test_a.txt", "b9_test c.txt",
             "<b9_test>.txt", ".b9_test_hidden"]
    for name in names:
        remove(UPLOADS / name)
    try:
        (UPLOADS / "b9_test_sub").mkdir()
        for name in names[1:]:
            (UPLOADS / name).write_text("x")
        with webserv(CONFIG, port=PORT):
            response = get("/uploads/")
            assert response.status == 200
            assert response.headers["content-type"] == "text/html"
            assert b"<title>Index of /uploads/</title>" in response.body
            # "../" first, then folders, then files, each group in byte order;
            # links encoded, names escaped
            lines = [
                b'<a href="../">../</a>',
                b'<a href="b9_test_sub/">b9_test_sub/</a>',
                b'<a href="%3Cb9_test%3E.txt">&lt;b9_test&gt;.txt</a>',
                b'<a href="b9_test%20c.txt">b9_test c.txt</a>',
                b'<a href="b9_test_a.txt">b9_test_a.txt</a>',
                b'<a href="b9_test_b.txt">b9_test_b.txt</a>',
            ]
            positions = [response.body.find(line) for line in lines]
            assert -1 not in positions, response.body
            assert positions == sorted(positions), response.body
            # hidden names are left out
            assert b"b9_test_hidden" not in response.body
    finally:
        for name in names:
            remove(UPLOADS / name)


def test_title_is_escaped():
    folder = UPLOADS / "<b9_test_dir>"
    remove(folder)
    try:
        folder.mkdir()
        with webserv(CONFIG, port=PORT):
            response = get("/uploads/%3Cb9_test_dir%3E/")
            assert response.status == 200
            assert b"Index of /uploads/&lt;b9_test_dir&gt;/" in response.body
            assert b"<b9_test_dir>" not in response.body
    finally:
        remove(folder)


def test_no_listing_with_autoindex_off():
    folder = SITE / "b9_test_empty"
    remove(folder)
    try:
        folder.mkdir()
        with webserv(CONFIG, port=PORT):
            assert get("/b9_test_empty/").status == 403
    finally:
        remove(folder)


def test_index_file_wins_over_the_listing():
    folder = UPLOADS / "b9_test_withindex"
    remove(folder)
    try:
        folder.mkdir()
        (folder / "index.html").write_text("<h1>index</h1>")
        with webserv(CONFIG, port=PORT):
            response = get("/uploads/b9_test_withindex/")
            assert response.status == 200
            assert response.body == b"<h1>index</h1>"
    finally:
        remove(folder)


def test_unreadable_folder_or_index_gets_403():
    if os.geteuid() == 0:
        return      # root can read anything: these cases can't happen as root
    locked = UPLOADS / "b9_test_locked"
    secret = UPLOADS / "b9_test_secret"
    remove(locked)
    remove(secret)
    try:
        locked.mkdir()
        locked.chmod(0o311)      # we can go in, but not list it
        secret.mkdir()
        (secret / "index.html").write_text("<h1>secret</h1>")
        (secret / "index.html").chmod(0o000)
        with webserv(CONFIG, port=PORT):
            # a folder we can't list: 403, like NGINX
            assert get("/uploads/b9_test_locked/").status == 403
            # an index we can't read: 403, not the listing, like NGINX
            assert get("/uploads/b9_test_secret/").status == 403
    finally:
        remove(locked)
        remove(secret)
