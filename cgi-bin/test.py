#!/usr/bin/env python3
# Test CGI script (#73, #74, #88) and future demo asset. tests/cgi_test.cpp checks this
# exact output: change both together. Prints the request method, the fds it
# inherited, then echoes the request body unchanged.

import errno
import os
import sys
import time


def open_fds():
    # listdir opens /dev/fd itself and has closed it again before the loop;
    # fstat drops that number, so every fd left really was inherited.
    result = []
    for name in os.listdir("/dev/fd"):
        fd = int(name)
        try:
            os.fstat(fd)
        except OSError as error:
            if error.errno != errno.EBADF:
                raise
            continue
        result.append(fd)
    return sorted(result)


CGI_VARIABLES = ["GATEWAY_INTERFACE", "SERVER_PROTOCOL", "SERVER_PORT",
                 "SERVER_SOFTWARE", "SERVER_NAME",
                 "REQUEST_METHOD", "QUERY_STRING", "CONTENT_LENGTH",
                 "CONTENT_TYPE", "REQUEST_URI", "SCRIPT_FILENAME",
                 "SCRIPT_NAME", "PATH_INFO"]


def env_report(body):
    # Query "env" (#74): the CGI variables, every HTTP_* header, the body, and
    # relative.txt opened by a relative path (works only in the script's folder).
    names = [n for n in os.environ if n in CGI_VARIABLES or n.startswith("HTTP_")]
    lines = ["%s=%s" % (n, os.environ[n]) for n in sorted(names)]
    with open("relative.txt", "rb") as file:
        relative = file.read()
    return ("\n".join(lines) + "\nbody: ").encode() + body + b"\nrelative: " + relative


def write_in_pieces(body):
    # Query "pieces" (#88): the head in several writes, with the blank line
    # split between two of them, then a NUL byte and the body echoed back.
    out = sys.stdout.buffer
    pieces = [b"Status: 201 Cre", b"ated\r\nContent-Type: appli",
              b"cation/octet-stream\r\nX-Piece: yes\r", b"\n\r", b"\n",
              b"\x00start\r\n", body]
    for piece in pieces:
        out.write(piece)
        out.flush()
        time.sleep(0.05)


body = sys.stdin.buffer.read()
if os.environ.get("QUERY_STRING") == "pieces":
    write_in_pieces(body)
    sys.exit(0)
if os.environ.get("QUERY_STRING") == "env":
    out = sys.stdout.buffer
    out.write(b"Content-Type: text/plain\r\n\r\n")
    out.write(env_report(body))
    out.flush()
    sys.exit(0)

method = os.environ.get("REQUEST_METHOD", "none")
fds = " ".join(str(fd) for fd in open_fds())

out = sys.stdout.buffer
out.write(b"Content-Type: text/plain\r\n\r\n")
out.write(("method: %s\nfds: %s\n" % (method, fds)).encode())
out.write(body)
out.flush()
