"""Checks on sending CGI requests to the CGI (B16), following the cgi rule in docs/config.md:
- a GET or POST for a file whose extension has a cgi program in its location is a CGI
  request: until part A runs CGI (A9), it gets 501 Not Implemented;
- a missing script gets 404 and an unreadable one 403, like any file;
- a file with another extension in the same location is sent as usual;
- a folder whose name ends in the extension is not run.
When A9 runs the script, the two 501 tests change to check the script's output."""

import os
import tempfile
from pathlib import Path

from helpers import send, webserv

PORT = 8102

# PORT and ROOT are replaced when the test writes the file. /cgi-bin is rooted to ROOT/cgi.
CGI_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    location / { methods GET; }
    location /cgi-bin { methods GET POST; root ROOT/cgi; cgi .py /usr/bin/python3; }
}
"""


def request(method, path, body=""):
    """Sends method path (with Content-Length if there is a body) and returns the Response."""
    extra = ""
    if body:
        extra = f"Content-Length: {len(body)}\r\n"
    return send(f"{method} {path} HTTP/1.1\r\nHost: localhost\r\n{extra}\r\n{body}", port=PORT)


def setup(root):
    """Writes the config, a script, a text file and a folder named like a script."""
    config = root / "cgi.conf"
    config.write_text(CGI_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(root)))
    (root / "cgi").mkdir()
    (root / "cgi" / "hello.py").write_text("print('Content-Type: text/plain')\nprint()\nprint('hello')\n")
    (root / "cgi" / "readme.txt").write_text("hola")
    (root / "cgi" / "folder.py").mkdir()
    return config


def test_get_script_is_cgi():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("GET", "/cgi-bin/hello.py").status == 501


def test_post_script_is_cgi():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("POST", "/cgi-bin/hello.py", body="name=lucho").status == 501


def test_missing_script_gets_404():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("GET", "/cgi-bin/nothing.py").status == 404


def test_unreadable_script_gets_403():
    if os.geteuid() == 0:
        print("skipped: running as root")    # root can read any file
        return
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        (Path(tmp) / "cgi" / "hello.py").chmod(0o000)
        with webserv(str(config), port=PORT):
            assert request("GET", "/cgi-bin/hello.py").status == 403


def test_other_extension_is_sent():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = request("GET", "/cgi-bin/readme.txt")
            assert response.status == 200
            assert response.body == b"hola"


def test_folder_named_like_script_is_not_run():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # A folder with no index and autoindex off: 403, not the CGI's 501.
            assert request("GET", "/cgi-bin/folder.py/").status == 403
