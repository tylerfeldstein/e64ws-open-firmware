"""A made-up radio module for test.sh: a pseudo-terminal whose far end is TREE/dev/ttySTM1, the line that
../trees.sh's radio_tree names uart5's. It reads the program's JSON objects, which come with no end of line, answers
each ping with a pong and RequestVersion with the stock's 01.11, and writes every StartFunction to TREE/radio.log,
one a line. While TREE/radio.silent is there it answers nothing; TREE/radio.version, when there, is the versionNo it
says instead.

    python3 -I radio-sim.py TREE
"""

import json
import os
import sys
import time

tree = sys.argv[1]
master, slave = os.openpty()  # the slave stays open here too, so that the master reads no end while the program is away
link = tree + "/dev/ttySTM1"
os.makedirs(os.path.dirname(link), exist_ok=True)
os.symlink(os.ttyname(slave), link + ".new")
os.replace(link + ".new", link)
os.set_blocking(master, False)
decoder = json.JSONDecoder()
buffer = ""
log = open(tree + "/radio.log", "a", buffering=1)
while True:
    try:
        buffer += os.read(master, 4096).decode(errors="replace")
    except BlockingIOError:
        time.sleep(0.005)
        continue
    while buffer:
        buffer = buffer.lstrip()
        try:
            message, end = decoder.raw_decode(buffer)
        except ValueError:
            break
        buffer = buffer[end:]
        if message.get("type") == "StartFunction":
            log.write(json.dumps(message, sort_keys=True, separators=(",", ":")) + "\n")
        if os.path.exists(tree + "/radio.silent"):
            continue
        if message.get("ping"):
            os.write(master, b'{"pong":true}')
        if message.get("type") == "RequestVersion":
            try:
                version = open(tree + "/radio.version").read().strip()
            except FileNotFoundError:
                version = "01.11"
            os.write(master, json.dumps({"versionNo": version, "versionDate": "16.12.2025"}).encode())
