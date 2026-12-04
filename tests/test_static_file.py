"""Checks on serving static files (B6b): file types, through the
static_file_test program (tests/static_file_test.cpp)."""

import subprocess

from helpers import ROOT, TIMEOUT

TEST = ROOT / "static_file_test"


def test_static_file():
    """Builds static_file_test and runs it. It checks every case itself and
    exits with 0 only if all of them pass."""
    subprocess.run(["make", "-s", "static_file_test"], cwd=ROOT, check=True, timeout=60)
    result = subprocess.run([str(TEST)], cwd=ROOT,
                            capture_output=True, text=True, timeout=TIMEOUT)
    assert result.returncode == 0, result.stdout
