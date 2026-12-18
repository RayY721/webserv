"""Checks on saving uploaded files (B14b), following the upload rule in docs/config.md:
- a POST to a location with upload_store saves the form's files, or a raw body under
  the name the URL has after the location's prefix, and gets 201; the saved file is
  identical to what was sent;
- the folder part of a name is removed, so nothing is written outside upload_store;
- no name (or one too long), a broken form or no file chosen gets 400; a script name (in any
  case) where the location runs CGI, a folder we can't write or look into, or a read-only
  file gets 403;
  a link, a folder or a FIFO with that name gets 409;
- every name is checked first, so a refused form saves nothing;
- an existing file is replaced;
- a POST to a script that exists, or to a folder whose index file is one, runs it (CGI),
  even where upload_store is set."""

import os
import tempfile
from pathlib import Path

from helpers import send, webserv

PORT = 8103
BOUNDARY = "----WebKitFormBoundary7MA4YWxkTrZu0gW"

# PORT and ROOT are replaced when the test writes the file. The limit is 10 MB, for the 5 MB upload.
UPLOAD_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    client_max_body_size 10485760;
    location / { methods GET; }
    location /uploads { methods GET POST DELETE; root ROOT/up; upload_store ROOT/up; }
    location /scripts { methods GET POST; root ROOT/sc; upload_store ROOT/sc; index run.py; cgi .py /usr/bin/python3; }
    location /put { methods POST; upload_store ROOT/up; }
}
"""


def part(filename, data):
    """One file part of a form, as a browser writes it (without the delimiters)."""
    head = (f'Content-Disposition: form-data; name="file"; filename="{filename}"\r\n'
            "Content-Type: application/octet-stream\r\n\r\n")
    return head.encode() + data


def form(*parts):
    """A multipart/form-data body with these parts, and its Content-Type."""
    body = b""
    for number, one in enumerate(parts):
        if number > 0:
            body += b"\r\n"
        body += f"--{BOUNDARY}\r\n".encode() + one
    body += f"\r\n--{BOUNDARY}--\r\n".encode()
    return body, f"multipart/form-data; boundary={BOUNDARY}"


def post(path, body, content_type):
    """Sends a POST with this body (bytes) and returns the Response."""
    head = (f"POST {path} HTTP/1.1\r\nHost: localhost\r\n"
            f"Content-Type: {content_type}\r\nContent-Length: {len(body)}\r\n\r\n")
    return send(head.encode() + body, port=PORT)


def get(path):
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)


def setup(root):
    """Writes the config and the two upload folders, and returns the config."""
    config = root / "upload.conf"
    config.write_text(UPLOAD_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(root)))
    (root / "up").mkdir()
    (root / "sc").mkdir()
    return config


def test_5_mb_form_upload_is_identical_and_can_be_downloaded():
    # The issue's Done when: 201, the same bytes on disk (like cmp), and the same bytes with GET.
    data = os.urandom(5 * 1024 * 1024)    # random bytes: \0, \r\n and anything else
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/uploads", *form(part("big.bin", data))).status == 201
            assert (Path(tmp) / "up" / "big.bin").read_bytes() == data
            assert get("/uploads/big.bin").body == data


def test_raw_body_is_saved_under_the_url_name():
    # The evaluation's curl -X POST -H "Content-Type: plain/text" --data "BODY IS HERE".
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/uploads/notes.txt", b"BODY IS HERE", "plain/text").status == 201
            assert (Path(tmp) / "up" / "notes.txt").read_bytes() == b"BODY IS HERE"


def test_raw_body_without_a_name_gets_400():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/uploads/", b"x", "text/plain").status == 400
            assert post("/uploads", b"x", "text/plain").status == 400    # the folder itself


def test_several_files_in_one_form():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/uploads", *form(part("a.txt", b"AAA"), part("b.txt", b"BB"))).status == 201
            assert (Path(tmp) / "up" / "a.txt").read_bytes() == b"AAA"
            assert (Path(tmp) / "up" / "b.txt").read_bytes() == b"BB"


def test_folder_part_of_the_name_is_removed():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/uploads", *form(part("../../evil.txt", b"A"))).status == 201
            assert (Path(tmp) / "up" / "evil.txt").read_bytes() == b"A"
            assert not (Path(tmp) / "evil.txt").exists()


def test_broken_form_or_no_file_gets_400():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        content_type = f"multipart/form-data; boundary={BOUNDARY}"
        with webserv(str(config), port=PORT):
            assert post("/uploads", b"no delimiter here", content_type).status == 400
            assert post("/uploads", *form(part("", b""))).status == 400    # no file chosen


def test_script_name_where_cgi_runs_gets_403():
    # Saved, it could be run later with a GET: so it isn't saved.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/scripts", *form(part("x.py", b"print()"))).status == 403
            assert not (Path(tmp) / "sc" / "x.py").exists()


def test_existing_file_is_replaced():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        (Path(tmp) / "up" / "a.txt").write_bytes(b"old")
        with webserv(str(config), port=PORT):
            assert post("/uploads/a.txt", b"new", "text/plain").status == 201
            assert (Path(tmp) / "up" / "a.txt").read_bytes() == b"new"


def test_link_with_that_name_gets_409():
    # Writing through a link could write outside upload_store.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        (Path(tmp) / "outside.txt").write_bytes(b"keep")
        (Path(tmp) / "up" / "link.txt").symlink_to(Path(tmp) / "outside.txt")
        with webserv(str(config), port=PORT):
            assert post("/uploads/link.txt", b"x", "text/plain").status == 409
            assert (Path(tmp) / "outside.txt").read_bytes() == b"keep"


def test_unwritable_folder_gets_403():
    if os.geteuid() == 0:
        print("skipped: running as root")    # root can write anywhere
        return
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        (Path(tmp) / "up").chmod(0o555)
        try:
            with webserv(str(config), port=PORT):
                assert post("/uploads/a.txt", b"x", "text/plain").status == 403
        finally:
            (Path(tmp) / "up").chmod(0o755)    # so the temp folder can be deleted


def test_name_too_long_gets_400():
    # Over 255 bytes the system can't create the file, so it's not a usable name.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/uploads", *form(part("a" * 300, b"x"))).status == 400


def test_folder_we_cant_look_into_gets_403():
    if os.geteuid() == 0:
        print("skipped: running as root")    # root can look anywhere
        return
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        (Path(tmp) / "up").chmod(0o600)    # writable, but no x: we can't look inside
        try:
            with webserv(str(config), port=PORT):
                assert post("/uploads/a.txt", b"x", "text/plain").status == 403
        finally:
            (Path(tmp) / "up").chmod(0o755)    # so the temp folder can be deleted


def test_read_only_file_gets_403():
    if os.geteuid() == 0:
        print("skipped: running as root")    # root can write anywhere
        return
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        old = Path(tmp) / "up" / "a.txt"
        old.write_bytes(b"old")
        old.chmod(0o444)
        with webserv(str(config), port=PORT):
            assert post("/uploads/a.txt", b"new", "text/plain").status == 403
            assert old.read_bytes() == b"old"


def test_refused_form_saves_nothing():
    # x.py is refused, so a.txt, which comes first, isn't saved either.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            body, content_type = form(part("a.txt", b"A"), part("x.py", b"print()"))
            assert post("/scripts", body, content_type).status == 403
            assert not (Path(tmp) / "sc" / "a.txt").exists()


def test_fifo_with_that_name_gets_409():
    # Opening a FIFO to write would block the whole server, so it's never opened.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        os.mkfifo(Path(tmp) / "up" / "pipe")
        with webserv(str(config), port=PORT):
            assert post("/uploads/pipe", b"x", "text/plain").status == 409


def test_raw_body_name_comes_after_the_location_prefix():
    # /put has no root of its own, so its root (ROOT) is not its upload_store (ROOT/up).
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        (Path(tmp) / "up" / "docs").mkdir()
        with webserv(str(config), port=PORT):
            assert post("/put", b"x", "text/plain").status == 400    # no name, not a file called "put"
            assert not (Path(tmp) / "up" / "put").exists()
            assert post("/put/n.txt", b"N", "text/plain").status == 201
            assert (Path(tmp) / "up" / "n.txt").read_bytes() == b"N"
            assert post("/put/docs", b"x", "text/plain").status == 409    # a folder in upload_store


SCRIPT = 'import sys\nsys.stdin.read()\nsys.stdout.write("Content-Type: text/plain\\r\\n\\r\\nran\\n")\n'


def test_post_to_an_existing_script_runs_it():
    # The evaluation tests the CGI with POST: upload_store in the same location must not stop it.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        script = Path(tmp) / "sc" / "run.py"
        script.write_text(SCRIPT)
        script.chmod(0o755)
        with webserv(str(config), port=PORT):
            response = post("/scripts/run.py", *form(part("a.txt", b"A")))
            assert response.status == 200
            assert response.body == b"ran\n"
            assert not (Path(tmp) / "sc" / "a.txt").exists()    # the form went to the script, not to disk
            assert post("/scripts/run.py", b"x", "text/plain").status == 200

def test_script_name_in_upper_case_gets_403():
    # On macOS x.PY and x.py are the same file, so a GET for x.py would run the upload.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert post("/scripts", *form(part("x.PY", b"print()"))).status == 403
            assert post("/scripts/y.Py", b"print()", "text/plain").status == 403
            assert not (Path(tmp) / "sc" / "x.PY").exists()
            assert not (Path(tmp) / "sc" / "y.Py").exists()


def test_post_to_a_folder_whose_index_is_a_script_runs_it():
    # Before uploads, POST /scripts/ ran the folder's index script: it still must.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        script = Path(tmp) / "sc" / "run.py"
        script.write_text(SCRIPT)
        script.chmod(0o755)
        with webserv(str(config), port=PORT):
            response = post("/scripts/", *form(part("a.txt", b"A")))
            assert response.status == 200
            assert response.body == b"ran\n"
            assert not (Path(tmp) / "sc" / "a.txt").exists()    # the form went to the script
