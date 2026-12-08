"""The module firmware's JSON line, tried on a bench ESP32 that holds build.sh --bench-line's image, from a Mac: the
host's side of what the stock module answers (components/coffee/line.c), each step bounded. A bench board has no
SDIO host, so its SDIO stays Init and it says sdioStatus 4 six seconds after its start, as the stock module does.

    python3 -I radio/line-test.py PORT

Exit 0 when every step held, 1 otherwise.
"""

import fcntl
import json
import os
import struct
import sys
import termios
import time

port = sys.argv[1]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd)
a[0] = a[1] = a[3] = 0
a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
a[4] = a[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, a)
fcntl.ioctl(fd, 0x80085402, struct.pack("Q", 576000))  # IOSSIOSPEED: macOS's way to a rate termios does not name
TIOCMBIS, TIOCMBIC = 0x8004746C, 0x8004746B
DTR, RTS = struct.pack("I", 2), struct.pack("I", 4)

failed = 0
buffer = ""
decoder = json.JSONDecoder()


def check(ok, what):
    global failed
    print(("ok    " if ok else "FAIL  ") + what)
    failed |= not ok


def send(obj):
    os.write(fd, json.dumps(obj, separators=(",", ":")).encode())


def receive(seconds):
    """Every object the module sends within `seconds`, in order; what is not JSON (the boot ROM's text) is skipped."""
    global buffer
    got = []
    end = time.time() + seconds
    while time.time() < end:
        try:
            buffer += os.read(fd, 4096).decode(errors="replace")
        except BlockingIOError:
            time.sleep(0.005)
        while True:
            start = buffer.find("{")
            if start < 0:
                buffer = ""
                break
            try:
                obj, n = decoder.raw_decode(buffer[start:])
            except ValueError:
                buffer = buffer[start + 1:] if len(buffer) - start > 4096 else buffer[start:]
                break
            got.append(obj)
            buffer = buffer[start + n:]
    return got


def ping_for(seconds):
    got = []
    end = time.time() + seconds
    while time.time() < end:
        send({"ping": True})
        got += receive(0.5)
    return got


def has(got, key):
    return [o for o in got if key in o]


# A reset by RTS, with DTR released so that the board starts its firmware.
fcntl.ioctl(fd, TIOCMBIC, DTR)
fcntl.ioctl(fd, TIOCMBIS, RTS)
time.sleep(0.1)
fcntl.ioctl(fd, TIOCMBIC, RTS)
started = time.time()

got = receive(8)
s = has(got, "sdioStatus")
check(len(s) == 1 and s[0]["sdioStatus"] == 4 and 5 <= time.time() - started,
      f"no host: sdioStatus 4 by itself, once, about 6 s after the start: {s}")
check(not has(got, "pong") and not has(got, "wifiRssi"), "not alive: no pong, no wifiRssi before a ping")
check(isinstance(s[0].get("fuseFailed") if s else None, bool) and "sdioError" in (s[0] if s else {}),
      f"with fuseFailed and sdioError: {s[0] if s else None}")

send({"ping": True})
got = receive(1.2)
check(bool(got) and got[0] == {"pong": True}, f"a ping: pong first: {got[:1]}")
check(len(has(got, "sdioStatus")) == 1 and len(has(got, "wifiRssi")) == 1 and not has(got, "requestConfig"),
      f"alive: sdioStatus and wifiRssi, no requestConfig while SDIO does not run: {got[1:]}")
r = has(got, "wifiRssi")
check(bool(r) and r[0] == {"wifiRssi": -100, "wifiApConnected": 0}, f"no network joined: -100, 0: {r}")

got = ping_for(6)
check(len(has(got, "pong")) >= 10, f"every ping answered: {len(has(got, 'pong'))} pongs for 12 pings")
check(len(has(got, "wifiRssi")) == 1, f"wifiRssi once in 6 s while alive: {len(has(got, 'wifiRssi'))}")

send({"type": "RequestVersion"})
got = receive(0.5)
check(got == [{"versionNo": "C1.00", "versionDate": "04.12.2026"}], f"RequestVersion: ours, C1.00: {got}")
send({"type": "RequestSdioStatus"})
got = receive(0.5)
check(len(got) == 1 and got[0].get("sdioStatus") == 4, f"RequestSdioStatus: {got}")
send({"type": "StartFunction", "function": 1, "color": 0x00FF00, "brightnessPhase": 0, "minBrightness": 0,
      "maxBrightness": 50, "brightnessIncrement": 0, "updatePeriodMs": 0})
got = receive(0.5)
check(got == [], f"StartFunction, the light: no answer: {got}")
os.write(fd, b"not json at all")
got = receive(0.3)
send({"ping": True})
got += receive(0.3)
check(got == [{"pong": True}], f"what is not JSON is dropped, and the next ping answered: {got}")

got = receive(11.5)
check(not has(got, "wifiRssi") or has(got, "wifiRssi") and len(has(got, "wifiRssi")) <= 2,
      f"no pings: the line goes quiet once not alive: {got}")
quiet = receive(5.5)
check(quiet == [], f"not alive after 10.5 s without a ping: nothing more sent: {quiet}")
send({"ping": True})
got = receive(1.2)
check(bool(got) and got[0] == {"pong": True} and len(has(got, "sdioStatus")) == 1,
      f"a ping again: alive anew, the status sent again: {got}")

print("all held" if not failed else "some failed")
sys.exit(1 if failed else 0)
