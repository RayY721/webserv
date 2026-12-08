#!/usr/bin/env python3
# Test CGI script (#73) and future demo asset. tests/cgi_test.cpp checks this
# exact output: change both together. Prints the request method, the fds it
# inherited, then echoes the request body unchanged.

import errno
import os
import sys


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


body = sys.stdin.buffer.read()
method = os.environ.get("REQUEST_METHOD", "none")
fds = " ".join(str(fd) for fd in open_fds())

out = sys.stdout.buffer
out.write(b"Content-Type: text/plain\r\n\r\n")
out.write(("method: %s\nfds: %s\n" % (method, fds)).encode())
out.write(body)
out.flush()
