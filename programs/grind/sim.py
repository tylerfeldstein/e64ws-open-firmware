"""A made-up TIM2 for test.sh, on the file that coffee-grind maps as /dev/mem: it counts as TIM2 counts, at
209.877 MHz over PSC + 1, while CR1's CEN is set, to 0 at EGR's UG, stops at ARR in one-pulse mode, and works out channel 3's output
from OC3M, CCR3 and CC3E as RM0436 says: a PWM mode entered straight from forced inactive leaves it low. Each change
of the output goes into TREE/motor.log as "on T" or "off T", T in seconds by the clock.

    python3 -I sim.py TREE [--clock-off]

--clock-off makes a timer whose clock is off: every register reads 0, whatever is written.
"""

import mmap
import os
import struct
import sys
import time

tree = sys.argv[1]
clock_off = "--clock-off" in sys.argv
base = 0x40000000
CR1, EGR, CCMR2, CCER, CNT, PSC, ARR, CCR3 = 0x00, 0x14, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x3C
UG = 1
kernel_hz = 999415.93 * 210

fd = os.open(tree + "/dev/mem", os.O_RDWR)
regs = mmap.mmap(fd, 0x1000, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=base)
log = open(tree + "/motor.log", "w", buffering=1)


def get(offset):
    return struct.unpack_from("<I", regs, offset)[0]


# Written whole, in one copy of its four bytes: struct.pack_into clears them before it packs, and a program reading the
# count in between saw 0 mid-run, then moved the pulse's end back to the start and found it ran out [bench].
def put(offset, value):
    regs[offset:offset + 4] = struct.pack("<I", value & 0xFFFFFFFF)


level = False
ref = False
was_mode, was_below = 4, False
last = time.monotonic()
carry = 0.0
while True:
    now = time.monotonic()
    if clock_off:
        regs[0:0x100] = bytes(0x100)
    # EGR's UG, as the timer does it (RM0436): the count to 0, and the bit cleared by itself. A program starting a run
    # writes it before its count: so a count of this loop's that was written back over the program's 0, while this
    # loop was between reading the count and writing it, is undone here, a turn later, before the run's pulse begins.
    if get(EGR) & UG:
        put(CNT, 0)
        put(EGR, 0)
        carry = 0.0
    cr1 = get(CR1)
    if cr1 & 1:
        # A real timer never stalls; this loop can, on a busy host. Its time stands still across a stall of its own
        # (at most 20 ms a turn), so that a program reading the count never sees it jump past what it last read.
        carry += min(now - last, 0.02) * kernel_hz / (get(PSC) + 1)
        step = int(carry)
        carry -= step
        was = get(CNT)
        count = was + step
        stopped = count > get(ARR)
        if stopped:
            count = 0
        # A program that writes CNT while this turn works (a new run sets it to 0) must not have its write undone by
        # this turn's older count: the count is written only if CNT is still what this turn read.
        if get(CNT) == was:
            put(CNT, count)
            if stopped and cr1 & 8:
                put(CR1, cr1 & ~1)
    else:
        carry = 0.0
    last = now
    mode = (get(CCMR2) >> 4) & 7
    below = get(CNT) < get(CCR3)
    if mode == 4:
        ref = False
    elif mode == 5:
        ref = True
    elif mode in (6, 7) and (was_mode == 0 or (was_mode in (6, 7) and below != was_below)):
        # RM0436: in PWM mode the reference changes only when the comparison's result does while in PWM mode, or
        # when the mode passes from frozen into PWM. Frozen (0) keeps it, and so does entering PWM from forced.
        ref = below if mode == 6 else not below
    was_mode, was_below = mode, below
    out = ref and bool(get(CCER) & 0x100)  # no output: the pull-down
    if out != level:
        level = out
        log.write("%s %.4f\n" % ("on" if level else "off", now))
    time.sleep(0.0005)
