#!/usr/bin/env python3
# CGI with POST (also chunked: the server un-chunks it, the script reads until EOF).
# Sends a Content-Length, which must match the body exactly.

import os
import sys

body = sys.stdin.buffer.read()
method = os.environ.get("REQUEST_METHOD", "")
reply = ("method: %s\nlength: %d\nbody: " % (method, len(body))).encode() + body

out = sys.stdout.buffer
out.write(b"Content-Type: text/plain\r\n")
out.write(b"Content-Length: %d\r\n\r\n" % len(reply))
out.write(reply)
