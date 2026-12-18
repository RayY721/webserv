"""Checks on sending CGI requests to the CGI (B16), following the cgi rule in docs/config.md:
- a GET or POST for a file whose extension has a cgi program in its location is a CGI
  request: part A runs the script (A9) and sends what it writes;
- a folder's index file with that extension is a CGI request too (NGINX runs it);
- a missing script gets 404 and an unreadable one 403, like any file;
- a file with another extension in the same location is sent as usual;
- a folder whose name ends in the extension is not run;
- DELETE removes the script without running it, and return comes before the CGI;
- a POST body reaches the script's stdin whole (A9): echo.py sends back exactly what it read,
  also for a body bigger than the 64 KB pipe and for a chunked body (decoded first, B15);
- the script runs in its own folder, gets the port the client connected to as SERVER_PORT,
  may answer without reading its body, and gets 502 for output C9 refuses or that never ends.
hello.py prints "hello" with no Status, so a script that ran gives 200 and the body "hello\n"."""

import os
import tempfile
from pathlib import Path

from helpers import send, webserv

PORT = 8102
OTHER_PORT = 8103   # the second listen of the same server, for SERVER_PORT

# PORT and ROOT are replaced when the test writes the file. Every CGI location is rooted to ROOT/cgi.
CGI_CONFIG = """server {
    listen 127.0.0.1:PORT;
    listen 127.0.0.1:OTHER_PORT;
    root ROOT;
    location / { methods GET; }
    location /cgi-bin { methods GET POST; root ROOT/cgi; cgi .py /usr/bin/python3; }
    location /cgi-del { methods GET DELETE; root ROOT/cgi; cgi .py /usr/bin/python3; }
    location /cgi-old { root ROOT/cgi; cgi .py /usr/bin/python3; return 301 /new; }
    location /cgi-idx { root ROOT/cgi; index hello.py; cgi .py /usr/bin/python3; }
}
"""


def request(method, path, body=""):
    """Sends method path (with Content-Length if there is a body) and returns the Response."""
    extra = ""
    if body:
        extra = f"Content-Length: {len(body)}\r\n"
    return send(f"{method} {path} HTTP/1.1\r\nHost: localhost\r\n{extra}\r\n{body}", port=PORT)


def script(root, name, code):
    (root / "cgi" / name).write_text(code)


def setup(root):
    """Writes the config, the scripts, the text files and a folder named like a script."""
    config = root / "cgi.conf"
    config.write_text(CGI_CONFIG.replace("OTHER_PORT", str(OTHER_PORT))
                      .replace("PORT", str(PORT)).replace("ROOT", str(root)))
    (root / "cgi").mkdir()
    (root / "cgi" / "hello.py").write_text("print('Content-Type: text/plain')\nprint()\nprint('hello')\n")
    (root / "cgi" / "echo.py").write_text(
        "import sys\n"
        "body = sys.stdin.buffer.read()\n"
        "sys.stdout.buffer.write(b'Content-Type: text/plain\\r\\n\\r\\n' + body)\n")
    script(root, "port.py", "import os\nprint('Content-Type: text/plain')\nprint()\nprint(os.environ['SERVER_PORT'])\n")
    script(root, "relative.py", "print('Content-Type: text/plain')\nprint()\nprint(open('data.txt').read(), end='')\n")
    (root / "cgi" / "data.txt").write_text("next to the script")
    # Answers at once and exits without reading its stdin.
    script(root, "early.py", "print('Content-Type: text/plain')\nprint()\nprint('early')\n")
    # No blank line after the head: C9 refuses it.
    script(root, "broken.py", "print('no head here')\n")
    # Writes until it is stopped: more than CGI_MAX_OUTPUT (128 MB).
    script(root, "endless.py",
           "import sys\nsys.stdout.write('Content-Type: text/plain\\r\\n\\r\\n')\n"
           "chunk = 'x' * 65536\nwhile True:\n    sys.stdout.write(chunk)\n")
    (root / "cgi" / "readme.txt").write_text("hola")
    (root / "cgi" / "folder.py").mkdir()
    return config


def test_get_script_is_cgi():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = request("GET", "/cgi-bin/hello.py")
            assert response.status == 200
            assert response.body == b"hello\n"


def test_post_script_is_cgi():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # hello.py does not read its stdin; the body reaching the script is checked separately.
            response = request("POST", "/cgi-bin/hello.py", body="name=lucho")
            assert response.status == 200
            assert response.body == b"hello\n"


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
            # A folder with no index and autoindex off: 403, not run as a CGI.
            assert request("GET", "/cgi-bin/folder.py/").status == 403


def test_delete_removes_the_script_without_running_it():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("DELETE", "/cgi-del/hello.py").status == 204
        assert not (Path(tmp) / "cgi" / "hello.py").exists()


def test_return_wins_over_cgi():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("GET", "/cgi-old/hello.py").status == 301


def test_index_script_is_cgi():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # The folder's index is hello.py: it is run, never sent as text.
            response = request("GET", "/cgi-idx/")
            assert response.status == 200
            assert response.body == b"hello\n"


def test_post_body_reaches_script():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = request("POST", "/cgi-bin/echo.py", body="name=dan")
            assert response.status == 200
            assert response.body == b"name=dan"


def test_post_body_bigger_than_pipe_reaches_script():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # 200 KB: the pipe holds 64 KB, so the body is written over several rounds.
            body = "a" * 200_000
            response = request("POST", "/cgi-bin/echo.py", body=body)
            assert response.status == 200
            assert response.body == body.encode()


def test_chunked_body_reaches_script_decoded():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = send("POST /cgi-bin/echo.py HTTP/1.1\r\nHost: localhost\r\n"
                            "Transfer-Encoding: chunked\r\n\r\n"
                            "4\r\nname\r\n4\r\n=dan\r\n0\r\n\r\n", port=PORT)
            assert response.status == 200
            assert response.body == b"name=dan"


def test_script_runs_in_its_own_folder():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            response = request("GET", "/cgi-bin/relative.py")
            assert response.status == 200
            assert response.body == b"next to the script"


def test_server_port_is_the_port_the_client_used():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            for port in (PORT, OTHER_PORT):
                response = send("GET /cgi-bin/port.py HTTP/1.1\r\nHost: localhost\r\n\r\n", port=port)
                assert response.status == 200
                assert response.body == f"{port}\n".encode()


def test_script_may_answer_without_reading_a_large_body():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            # 500 KB: more than the pipe holds, so writing it fails once the script is gone.
            response = request("POST", "/cgi-bin/early.py", body="a" * 500_000)
            assert response.status == 200
            assert response.body == b"early\n"


def test_output_c9_refuses_gets_502():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("GET", "/cgi-bin/broken.py").status == 502


def test_endless_output_gets_502():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert request("GET", "/cgi-bin/endless.py").status == 502
