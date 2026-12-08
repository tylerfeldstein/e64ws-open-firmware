"""A made-up adjustment motor for test.sh: while the driver is awake and the pin is high, it turns the hall counter
one count a millisecond, up with the direction line high (coarser), down with it low; stopped, it coasts 3 counts.
The counter is 16 bits, as TIM8's is.

    python3 -I sim.py TREE [--phase-reversed] [--runs-at-zero] [--floor N]

--phase-reversed turns it the other way for each level; --runs-at-zero runs it with the pin low instead of high;
--floor N stops the counter at N, where the discs touch: the motor stalls there.
"""

import os
import sys
import time

tree = sys.argv[1]
reversed_phase = "--phase-reversed" in sys.argv
runs_at_zero = "--runs-at-zero" in sys.argv
floor = int(sys.argv[sys.argv.index("--floor") + 1]) if "--floor" in sys.argv else None
soc = tree + "/sys/devices/platform/soc/5c007000.bus"
count_file = soc + "/44001000.timer/44001000.timer:counter/counter2/count0/count"
duty_file = soc + "/44000000.timer/44000000.timer:pwm/pwm/pwmchip1/pwm3/duty_cycle"
leds = tree + "/sys/class/leds/"


def read(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return ""


def write_count(c):
    temp = count_file + ".new"
    with open(temp, "w") as f:
        f.write("%d\n" % (c % 65536))
    os.replace(temp, count_file)


raw = int(read(count_file) or 0)
count = raw - 65536 if raw >= 32768 else raw
coast = 0
way = 1
while True:
    awake = read(leds + "AGSA_DRV_nSLEEP/brightness") == "1"
    duty = read(duty_file)
    high = (duty == "0") if runs_at_zero else (duty not in ("", "0"))
    phase = read(leds + "AGSA_DRV_PHASE/brightness") == "1"
    if awake and high:
        way = 1 if phase != reversed_phase else -1
        if floor is None or count + way >= floor:
            count += way
            write_count(count)
        coast = 3
    elif coast > 0:
        coast -= 1
        if floor is None or count + way >= floor:
            count += way
            write_count(count)
    time.sleep(0.001)
