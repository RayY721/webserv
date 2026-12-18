"""Checks on CGI errors and timeouts (C10), following the C10 section of docs/config.md:
- a missing script gets 404;
- a script that crashes or exits non-zero gets 502, even after valid output;
- garbage output and an interpreter that can't be run get 502;
- a script still running 30 s after it started is killed and gets 504, also when it
  closed its stdout first; the child is reaped (no zombie) and the server keeps answering."""

import socket
import subprocess
import tempfile
import threading
import time
from pathlib import Path

from helpers import HOST, read_response, send, webserv

PORT = 8104
CGI_TIME_LIMIT = 30

# PORT and ROOT are replaced when the test writes the file.
CGI_CONFIG = """server {
    listen 127.0.0.1:PORT;
    root ROOT;
    location / { methods GET; }
    location /cgi-bin { root ROOT/cgi; cgi .py /usr/bin/python3; }
    location /cgi-bad { root ROOT/cgi; cgi .py /no/such/python3; }
}
"""

HEAD = "print('Content-Type: text/plain')\nprint()\n"

SCRIPTS = {
    "hello.py": HEAD + "print('hello')\n",
    # A valid head and the start of a body without Content-Length, then a crash (SIGABRT).
    "crash.py": "import os, sys\n" + HEAD + "print('half a bo')\nsys.stdout.flush()\nos.abort()\n",
    "fail.py": "import sys\n" + HEAD + "print('done')\nsys.stdout.flush()\nsys.exit(1)\n",
    "garbage.py": "print('this is not a CGI header')\n",
    # The script runs in its own folder, so the pid files land next to it.
    "loop.py": "import os, time\nopen('loop.pid', 'w').write(str(os.getpid()))\n"
               "while True:\n    time.sleep(1)\n",
    "closed.py": "import os, time\nopen('closed.pid', 'w').write(str(os.getpid()))\n"
                 "os.close(1)\nwhile True:\n    time.sleep(1)\n",
}


def setup(root):
    config = root / "cgi.conf"
    config.write_text(CGI_CONFIG.replace("PORT", str(PORT)).replace("ROOT", str(root)))
    (root / "cgi").mkdir()
    for name, code in SCRIPTS.items():
        (root / "cgi" / name).write_text(code)
    return config


def get(path):
    return send(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n", port=PORT)


def process_exists(pid):
    """True while pid is a running process or a zombie (not reaped yet)."""
    return subprocess.run(["ps", "-o", "stat=", "-p", str(pid)],
                          capture_output=True, text=True).stdout.strip() != ""


def test_missing_script_gets_404():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert get("/cgi-bin/missing.py").status == 404


def test_crash_after_valid_output_gets_502():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert get("/cgi-bin/crash.py").status == 502
            assert get("/cgi-bin/hello.py").status == 200


def test_error_exit_gets_502():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert get("/cgi-bin/fail.py").status == 502


def test_garbage_output_gets_502():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert get("/cgi-bin/garbage.py").status == 502


def test_interpreter_that_cannot_run_gets_502():
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        with webserv(str(config), port=PORT):
            assert get("/cgi-bad/hello.py").status == 502


def test_slow_scripts_get_504_and_are_reaped():
    # Both scripts run at the same time, so the test takes about 30 s, not 60.
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        config = setup(root)
        with webserv(str(config), port=PORT):
            results = {}

            def slow_request(name):
                start = time.monotonic()
                with socket.create_connection((HOST, PORT), timeout=CGI_TIME_LIMIT + 10) as conn:
                    conn.sendall(f"GET /cgi-bin/{name} HTTP/1.1\r\nHost: localhost\r\n\r\n".encode())
                    results[name] = (read_response(conn).status, time.monotonic() - start)

            threads = [threading.Thread(target=slow_request, args=(name,))
                       for name in ("loop.py", "closed.py")]
            for thread in threads:
                thread.start()

            # The server is not blocked while the scripts run.
            time.sleep(2)
            assert get("/cgi-bin/hello.py").status == 200

            for thread in threads:
                thread.join()
            for name in ("loop.py", "closed.py"):
                status, elapsed = results[name]
                assert status == 504, name
                assert elapsed >= CGI_TIME_LIMIT - 1, name

            # Killed and reaped: no process and no zombie left.
            for pidfile in ("loop.pid", "closed.pid"):
                pid = int((root / "cgi" / pidfile).read_text())
                assert not process_exists(pid), pidfile

            assert get("/cgi-bin/hello.py").status == 200
