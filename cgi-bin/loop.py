#!/usr/bin/env python3
# An infinite loop: the server kills it after 30 s and answers 504, still serving other requests meanwhile.

import time

while True:
    time.sleep(1)
