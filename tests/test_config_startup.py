"""Tests for C5: a broken config stops webserv with a clear error; no argument loads conf/default.conf."""

import os
import subprocess
import tempfile

from helpers import ROOT, TIMEOUT, WEBSERV, run_webserv, wait_until_listening

PORT = 8080   # must be the same port as "listen" in conf/default.conf


def run_with_config(text):
    with tempfile.NamedTemporaryFile("w", suffix=".conf") as config:
        config.write(text)
        config.flush()
        return run_webserv(config.name), config.name


# A config with a typo prints "<path>: line N: <error>" and exits with 1

def test_typo_prints_path_and_line():
    result, path = run_with_config("server {\n    listen 8090;\n    roo www;\n}\n")
    assert result.returncode == 1, result.stderr
    assert f"webserv: {path}: line 3: unknown directive 'roo'" in result.stderr


def test_missing_brace_prints_line():
    result, _ = run_with_config("server {\n    listen 8090;\n")
    assert result.returncode == 1, result.stderr
    assert "line 2: missing '}'" in result.stderr


def test_server_without_listen_prints_its_line():
    result, _ = run_with_config("\nserver {\n    root www;\n}\n")
    assert result.returncode == 1, result.stderr
    assert "line 2: server block has no listen directive" in result.stderr


# A config that cannot be read is an error, never a crash
# (a negative return code would mean webserv was killed by a signal)

def test_missing_file_is_an_error():
    result = run_webserv("conf/does_not_exist.conf")
    assert result.returncode == 1, result.stderr
    assert "cannot read config file 'conf/does_not_exist.conf'" in result.stderr


def test_directory_as_config_is_an_error():
    result = run_webserv("conf")
    assert result.returncode == 1, result.stderr
    assert "cannot read config file 'conf'" in result.stderr


def test_fifo_as_config_is_rejected_without_blocking():
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, "config.fifo")
        os.mkfifo(path)
        # No writer: opening this FIFO would block until run_webserv times out.
        result = run_webserv(path)
        assert result.returncode == 1, result.stderr
        assert f"webserv: cannot read config file '{path}'" in result.stderr


def test_empty_file_is_an_error():
    result, _ = run_with_config("")
    assert result.returncode == 1, result.stderr
    assert "line 1: no server block" in result.stderr


# ./webserv with no argument loads conf/default.conf

def test_no_argument_loads_default_conf():
    process = subprocess.Popen(
        [str(WEBSERV)],
        cwd=ROOT,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        text=True,
    )
    try:
        wait_until_listening(process, PORT)
    finally:
        process.terminate()
        output, _ = process.communicate(timeout=TIMEOUT)
    assert "using conf/default.conf" in output
