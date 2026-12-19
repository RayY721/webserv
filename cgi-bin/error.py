#!/usr/bin/env python3
# A script with an error: it raises after a valid head, Python exits with 1 and the server answers 502.

print("Content-Type: text/plain")
print()
raise RuntimeError("this script is broken on purpose")
