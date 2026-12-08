"""The virtual grinder's load cell: its converter's buffer, a FIFO, fed at 20 kHz as the grinder's ADC fills it
(../programs/trees.sh scale_tree, with the stock's calibration there: 29776 counts empty, 0.0778 g a count, noise of
25.7 counts). The weight on the scale is the number in TREE/grams, read ten times a second; 0 when there is none.

    python3 -I scale.py TREE SECONDS
"""
import os
import random
import struct
import sys
import time

tree, seconds = sys.argv[1], float(sys.argv[2])
fd = os.open(tree + "/dev/iio:device1", os.O_RDWR)  # open for writing without waiting for a reader
os.set_blocking(fd, False)  # a full FIFO never holds the feed up
start = time.monotonic()
sent = 0
grams = 0.0
while time.monotonic() - start < seconds:
    try:
        with open(tree + "/grams") as f:
            grams = float(f.read())
    except (OSError, ValueError):
        grams = 0.0
    due = int((time.monotonic() - start) * 20000)
    out = [int(round(29776.0 - grams / 0.0777967947720554 + random.gauss(0, 25.7))) for _ in range(sent, due)]
    if out:
        try:
            os.write(fd, struct.pack("<%dH" % len(out), *out))
        except BlockingIOError:
            pass  # nobody reading: the samples are dropped, as a converter's are
    sent = due
    time.sleep(0.1)
