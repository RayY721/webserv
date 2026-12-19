"""Checks on CGI errors and timeouts (C10), following the C10 section of docs/config.md:
- a missing script gets 404;
- a script that crashes or exits non-zero gets 502, even after valid output;
- garbage output and an interpreter that can't be run get 502;
- a script still running 30 s after it started is killed and gets 504, also when it
  closed its stdout first; the child is reaped (no zombie) and the server keeps answering;
- a script's error output never reaches a visitor, even if webserv starts with fds 0, 1 and 2 closed."""

import socket
import subprocess
import tempfile
import threading
import time
from pathlib import Path

from helpers import HOST, TIMEOUT, WEBSERV, read_response, send, wait_until_listening, webserv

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
    "traceback.py": "raise RuntimeError('secret')\n",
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


def test_script_errors_do_not_reach_visitors_when_started_without_stdio():
    # With fds 0, 1 and 2 closed, a visitor's socket could get fd 2, which scripts and std::cerr write to.
    with tempfile.TemporaryDirectory() as tmp:
        config = setup(Path(tmp))
        server = subprocess.Popen(["sh", "-c", 'exec "$0" "$1" <&- >&- 2>&-', str(WEBSERV), str(config)])
        visitors = []
        try:
            wait_until_listening(server, PORT)
            # Connected before the failing request, so they get the lowest free fds.
            for _ in range(3):
                visitors.append(socket.create_connection((HOST, PORT), timeout=TIMEOUT))
            assert get("/cgi-bin/traceback.py").status == 502

            for visitor in visitors:
                visitor.sendall(b"GET /cgi-bin/hello.py HTTP/1.1\r\nHost: localhost\r\n\r\n")
                start = visitor.recv(4096, socket.MSG_PEEK)
                assert start.startswith(b"HTTP/1.1 200"), start
        finally:
            for visitor in visitors:
                visitor.close()
            server.terminate()
            try:
                server.wait(timeout=TIMEOUT)
            except subprocess.TimeoutExpired:
                server.kill()
                server.wait()
