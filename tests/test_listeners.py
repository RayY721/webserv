"""Tests for A8: duplicate interface:port in a config, and a port already in use."""

import contextlib
import socket
import tempfile

from helpers import HOST, run_webserv, webserv

PORT = 8090


# Each argument is one server block: a listen value, or a tuple of listen values.
@contextlib.contextmanager
def config_file(*servers):
    text = ""
    for listens in servers:
        if isinstance(listens, str):
            listens = (listens,)
        text += "server {\n"
        text += "".join(f"    listen {listen};\n" for listen in listens)
        text += "}\n"
    with tempfile.NamedTemporaryFile("w", suffix=".conf") as config:
        config.write(text)
        config.flush()
        yield config.name


def run_with_listens(*servers):
    with config_file(*servers) as path:
        return run_webserv(path), path


# Two listeners that resolve to the same interface:port stop webserv before any bind().
# config_file puts the listens of two servers on lines 2 and 5, of one server on lines 2 and 3.
# The error is reported on the later line and names the earlier one.

def test_exact_duplicate_is_an_error():
    result, path = run_with_listens(f"127.0.0.1:{PORT}", f"127.0.0.1:{PORT}")
    assert result.returncode == 1, result.stderr
    assert (f"webserv: {path}: line 5: 127.0.0.1:{PORT} conflicts with "
            f"127.0.0.1:{PORT} on line 2") in result.stderr


def test_wildcard_conflicts_with_specific_address():
    result, path = run_with_listens(f"127.0.0.1:{PORT}", f"0.0.0.0:{PORT}")
    assert result.returncode == 1, result.stderr
    assert (f"webserv: {path}: line 5: 0.0.0.0:{PORT} conflicts with "
            f"127.0.0.1:{PORT} on line 2") in result.stderr


def test_bare_port_conflicts_with_specific_address():
    result, path = run_with_listens(f"{PORT}", f"127.0.0.1:{PORT}")
    assert result.returncode == 1, result.stderr
    assert (f"webserv: {path}: line 5: 127.0.0.1:{PORT} conflicts with "
            f"0.0.0.0:{PORT} on line 2") in result.stderr


def test_localhost_conflicts_with_its_resolved_address():
    result, path = run_with_listens(f"localhost:{PORT}", f"127.0.0.1:{PORT}")
    assert result.returncode == 1, result.stderr
    assert (f"webserv: {path}: line 5: 127.0.0.1:{PORT} conflicts with "
            f"localhost:{PORT} on line 2") in result.stderr


def test_exact_duplicate_inside_one_server_is_an_error():
    result, path = run_with_listens((f"127.0.0.1:{PORT}", f"127.0.0.1:{PORT}"))
    assert result.returncode == 1, result.stderr
    assert (f"webserv: {path}: line 3: 127.0.0.1:{PORT} conflicts with "
            f"127.0.0.1:{PORT} on line 2") in result.stderr


def test_wildcard_inside_one_server_is_an_error():
    result, path = run_with_listens((f"127.0.0.1:{PORT}", f"0.0.0.0:{PORT}"))
    assert result.returncode == 1, result.stderr
    assert (f"webserv: {path}: line 3: 0.0.0.0:{PORT} conflicts with "
            f"127.0.0.1:{PORT} on line 2") in result.stderr


# Listeners that do not overlap still start

def test_same_address_on_different_ports_starts():
    with config_file(f"0.0.0.0:{PORT}", f"127.0.0.1:{PORT + 1}") as path:
        with webserv(path, port=PORT):
            socket.create_connection((HOST, PORT + 1), timeout=1).close()


# A second webserv on a busy port prints the bind() failure and exits with 1

def test_port_already_in_use_prints_bind_error():
    with config_file(f"127.0.0.1:{PORT}") as path:
        with webserv(path, port=PORT) as first:
            result = run_webserv(path)
            assert result.returncode == 1, result.stderr
            assert f"127.0.0.1:{PORT}: bind: Address already in use" in result.stderr
            assert first.poll() is None, "the first webserv must keep running"
