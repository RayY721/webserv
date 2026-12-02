"""Checks on the router (B6a): which location a path belongs to and which file
on disk it points to, through the router_test program (tests/router_test.cpp)."""

import subprocess

from helpers import ROOT, TIMEOUT

TEST = ROOT / "router_test"


def test_router():
    """Builds router_test and runs it. It checks every case itself and
    exits with 0 only if all of them pass."""
    subprocess.run(["make", "-s", "router_test"], cwd=ROOT, check=True, timeout=60)
    result = subprocess.run([str(TEST)], cwd=ROOT,
                            capture_output=True, text=True, timeout=TIMEOUT)
    assert result.returncode == 0, result.stdout
	