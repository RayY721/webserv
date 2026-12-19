#!/usr/bin/env python3
# CGI with GET: a tiny HTML page. The script sends no Content-Length; the server reads to EOF and adds one.

import os

method = os.environ.get("REQUEST_METHOD", "")
print("Content-Type: text/html")
print()
print("<!DOCTYPE html>")
print("<html><body><h1>Hello from CGI</h1><p>Method: %s</p></body></html>" % method)
