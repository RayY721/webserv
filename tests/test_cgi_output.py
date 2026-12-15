"""Checks on parsing CGI output into a Response (C9), through the
cgi_output_test program (tests/cgi_output_test.cpp)."""

import subprocess

from helpers import ROOT

TEST = ROOT / "cgi_output_test"


def test_cgi_output():
    """Builds cgi_output_test and runs it. It checks every case itself and
    exits with 0 only if all of them pass."""
    subprocess.run(["make", "-s", "cgi_output_test"], cwd=ROOT, check=True, timeout=120)
    result = subprocess.run([str(TEST)], cwd=ROOT, capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, result.stdout
