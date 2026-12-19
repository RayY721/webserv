#!/usr/bin/env python3
# The script runs in its own folder, so a relative path finds relative.txt next to it.

with open("relative.txt") as file:
    content = file.read()
print("Content-Type: text/plain")
print()
print(content, end="")
