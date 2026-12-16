"""Runs the B14a unit test: the multipart_test program (tests/multipart_test.cpp)."""

import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEST = ROOT / "multipart_test"


def test_multipart():
    """Builds multipart_test and runs it. It checks every case itself and exits 0 if all passed."""
    subprocess.run(["make", "-s", "multipart_test"], cwd=ROOT, check=True, timeout=120)
    result = subprocess.run([str(TEST)], cwd=ROOT, capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout
