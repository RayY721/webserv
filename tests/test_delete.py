"""Checks on DELETE (B12), like NGINX 1.24 with dav_methods DELETE:
- a file is deleted with 204 (no Content-Length, no Content-Type, no body);
  its own permissions don't matter, only the folder's (403 if not writable);
- a missing file gives 404, a FIFO is deleted like a file;
- a folder without the final '/' gives 409; with it, it's deleted with everything
  inside (204), or 500 if something inside can't be deleted;
- the folder of the location itself can be deleted too, like in NGINX."""

import os
import tempfile
from pathlib import Path

from helpers import send, webserv

PORT = 8099

# /files accepts DELETE, / only GET. PORT and ROOT are replaced when the test writes the file.
DELETE_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    location / { methods GET; }
    location /files { methods GET DELETE; }
}
"""


def request(method, path, extra=""):
    """Sends method path as it is and returns the Response. extra: more header lines."""
    return send(f"{method} {path} HTTP/1.1\r\nHost: localhost\r\n{extra}\r\n", port=PORT)


def setup(root):
    """Writes the config into root and creates root/files. Returns the config and the files folder."""
    config = root / "delete.conf"
    config.write_text(DELETE_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(root)))
    files = root / "files"
    files.mkdir()
    return config, files


def is_root():
    """Root can write anywhere, so the permission cases can't happen as root."""
    return os.geteuid() == 0


def test_deleted_file_gets_204_without_body_or_length():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        (files / "a.txt").write_text("hola")
        with webserv(str(config), port=PORT):
            response = request("DELETE", "/files/a.txt")
            assert response.status == 204
            assert "content-length" not in response.headers
            assert "content-type" not in response.headers
            assert response.body == b""
        assert not (files / "a.txt").exists()


def test_missing_file_gets_404():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("DELETE", "/files/nada.txt").status == 404


def test_file_permissions_dont_matter():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        (files / "secreto.txt").write_text("x")
        (files / "secreto.txt").chmod(0o000)    # no permissions at all: still deleted
        with webserv(str(config), port=PORT):
            assert request("DELETE", "/files/secreto.txt").status == 204
        assert not (files / "secreto.txt").exists()


def test_file_in_unwritable_folder_gets_403():
    if is_root():
        print("skipped: running as root")
        return
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        locked = files / "locked"
        locked.mkdir()
        (locked / "b.txt").write_text("y")
        locked.chmod(0o555)                    # can't write: can't delete inside
        try:
            with webserv(str(config), port=PORT):
                assert request("DELETE", "/files/locked/b.txt").status == 403
            assert (locked / "b.txt").exists()
        finally:
            locked.chmod(0o755)                # so the temporary folder can be removed


def test_fifo_is_deleted():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        os.mkfifo(files / "tubo")
        with webserv(str(config), port=PORT):
            assert request("DELETE", "/files/tubo").status == 204
        assert not (files / "tubo").exists()


def test_folder_without_slash_gets_409():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        (files / "carpeta").mkdir()
        with webserv(str(config), port=PORT):
            response = request("DELETE", "/files/carpeta")
            assert response.status == 409
            assert b"<h1>409 Conflict</h1>" in response.body
        assert (files / "carpeta").exists()


def test_folder_with_slash_is_deleted_with_its_content():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        (files / "llena" / "sub").mkdir(parents=True)
        (files / "llena" / "a.txt").write_text("a")
        (files / "llena" / "sub" / "b.txt").write_text("b")
        with webserv(str(config), port=PORT):
            assert request("DELETE", "/files/llena/").status == 204
        assert not (files / "llena").exists()


def test_folder_that_cant_be_fully_deleted_gets_500():
    if is_root():
        print("skipped: running as root")
        return
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        blocked = files / "mixta" / "bloqueada"
        blocked.mkdir(parents=True)
        (blocked / "x.txt").write_text("x")
        blocked.chmod(0o555)                   # x.txt can't be deleted
        try:
            with webserv(str(config), port=PORT):
                # Like NGINX: 500, and the folder stays half deleted. What goes before
                # the error depends on the order of the folder, so only the code is checked.
                assert request("DELETE", "/files/mixta/").status == 500
            assert (blocked / "x.txt").exists()
        finally:
            blocked.chmod(0o755)


def test_location_folder_itself_is_deleted():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        (files / "z.txt").write_text("z")
        with webserv(str(config), port=PORT):
            # Like NGINX: the folder of the location goes too (see the PR for how to restore it).
            assert request("DELETE", "/files/").status == 204
        assert not files.exists()


def test_dot_dot_cant_escape_the_location():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        config, files = setup(root)
        (root / "secret.txt").write_text("s")
        with webserv(str(config), port=PORT):
            # The parser turns it into /secret.txt, which is in "location /": GET only.
            assert request("DELETE", "/files/../secret.txt").status == 405
        assert (root / "secret.txt").exists()
def test_file_with_slash_gets_409():
    with tempfile.TemporaryDirectory() as tmp:
        config, files = setup(Path(tmp))
        (files / "a.txt").write_text("hola")
        with webserv(str(config), port=PORT):
            # A file asked for as a folder: 409, like NGINX.
            assert request("DELETE", "/files/a.txt/").status == 409
        assert (files / "a.txt").exists()


def test_link_to_a_folder_with_slash_deletes_nothing():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        config, files = setup(root)
        outside = root / "outside"             # a folder outside the location
        outside.mkdir()
        (outside / "x.txt").write_text("x")
        (files / "dlink").symlink_to(outside)
        with webserv(str(config), port=PORT):
            # NGINX empties the folder the link points to. We never follow the link: 409.
            assert request("DELETE", "/files/dlink/").status == 409
        assert (outside / "x.txt").exists()
        assert (files / "dlink").is_symlink()


def test_link_without_slash_removes_only_the_link():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        config, files = setup(root)
        outside = root / "outside"
        outside.mkdir()
        (outside / "x.txt").write_text("x")
        (files / "dlink").symlink_to(outside)
        with webserv(str(config), port=PORT):
            assert request("DELETE", "/files/dlink").status == 204
        assert not (files / "dlink").is_symlink()
        assert (outside / "x.txt").exists()