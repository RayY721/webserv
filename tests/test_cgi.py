"""Checks on running a CGI script (C7): fork, execve and two pipes, through the
cgi_test program (tests/cgi_test.cpp) and cgi-bin/test.py."""

import subprocess

from helpers import ROOT

TEST = ROOT / "cgi_test"


def test_cgi():
    """Builds cgi_test and runs it. It checks every case itself and exits
    with 0 only if all of them pass. stdin is /dev/null and close_fds stays on,
    so it starts with only fds 0, 1 and 2 open (startCgi's precondition).
    The timeout is longer than all its 5 s case deadlines plus cleanup."""
    subprocess.run(["make", "-s", "cgi_test"], cwd=ROOT, check=True, timeout=60)
    result = subprocess.run([str(TEST)], cwd=ROOT, stdin=subprocess.DEVNULL,
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout
