#!/usr/bin/env python3
# CGI with arguments: the query string reaches the script, e.g. ?name=lucho.

import os
from urllib.parse import parse_qs

arguments = parse_qs(os.environ.get("QUERY_STRING", ""))
name = arguments.get("name", ["world"])[0]
print("Content-Type: text/plain")
print()
print("Hello, %s" % name)
