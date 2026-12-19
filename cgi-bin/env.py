#!/usr/bin/env python3
# The CGI environment: the CGI variables and every HTTP_* header, one per line.

import os

CGI_VARIABLES = ["GATEWAY_INTERFACE", "SERVER_PROTOCOL", "SERVER_PORT",
                 "SERVER_SOFTWARE", "SERVER_NAME",
                 "REQUEST_METHOD", "QUERY_STRING", "CONTENT_LENGTH",
                 "CONTENT_TYPE", "REQUEST_URI", "SCRIPT_FILENAME",
                 "SCRIPT_NAME", "PATH_INFO"]

names = [n for n in os.environ if n in CGI_VARIABLES or n.startswith("HTTP_")]
print("Content-Type: text/plain")
print()
for name in sorted(names):
    print("%s=%s" % (name, os.environ[name]))
