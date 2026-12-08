# coffee-app's checks, run by test.sh: coffee-app with --root on a made-up board, beside a made-up control program on
# its socket that answers {"get":"state"} and {"get":"info"} as ours does (../control/control.hpp), on a port of its
# own. The API, the app's files, the WebSocket and its pushes, and the cases that must fail: an unknown request, a
# wrong method, a path out of the app's folder, a control program that is gone, a foreign Host, a forged Origin, wrong
# passwords spread over more than 256 addresses, a password in the database's download, HTTP not sent on to HTTPS.
import http.client
import base64
import json
import os
import socket
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request

build, root = sys.argv[1:3]
PORT = 18090
failed = 0


def check(what, ok, detail=""):
    global failed
    print(("ok    " if ok else "FAIL  ") + what + ("" if ok else ": " + str(detail)[:400]))
    if not ok:
        failed = 1


def made(path, text):
    full = root + path
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w") as f:
        f.write(text)


made("/usr/share/coffee-app/ui/index.html", "<!doctype html><title>app</title>")
made("/usr/share/coffee-app/ui/assets/app-1234.js", "console.log('app')")
made("/secret.txt", "not for the web")

# ---- the made-up control program ----
weight = {"g": 0.0}
grinding = {"on": False}
moving = {"on": False}
asked = []  # every request of the control bridge's, as the control program got it
serial = {"sn": "4400123456"}
sock_path = root + "/run/coffee-control.sock"
os.makedirs(os.path.dirname(sock_path), exist_ok=True)


def answer(request):
    if request.get("get") == "state":
        return {"ok": True, "weight_g": weight["g"], "distance_um": 68.8, "grinding": grinding["on"], "moving": moving["on"],
                "ares": {"peer": "34:CD:B0:E3:7C:F2", "link": "connected"}, "bookoo": {"scale": "D1:05:1A:A1:15:2D 2 BOOKOO_SC"}}
    if request.get("get") == "info":
        return {"ok": True, "grinder_sn": serial["sn"], "hmi_sn": "35659A", "software_version": "V00.01-test"}
    if request.get("get") == "settings":
        return {"ok": True, "settings": {"System.Name": "Bench <grinder>"}}
    if request.get("get") in ("recipes", "grinds", "network") or "do" in request:
        asked.append(request)
        if request.get("do") == "setting" and request.get("value") == -1:
            return {"ok": False, "error": "out of range"}
        # As control.cpp's recipe_name: at most 16 code points, the spaces at either end taken off.
        if request.get("do") == "recipe" and request.get("field") == "name" and len(str(request.get("value")).strip(" ")) > 16:
            return {"ok": False, "error": "a name of at most 16 characters, none a control character"}
        return {"ok": True, "echo": request}
    return {"ok": False, "error": "unknown request"}


class Control:
    def __init__(self):
        self.server = socket.socket(socket.AF_UNIX)
        if os.path.exists(sock_path):
            os.unlink(sock_path)
        self.server.bind(sock_path)
        self.server.listen(8)
        self.conns = []
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            try:
                c, _ = self.server.accept()
            except OSError:
                return
            self.conns.append(c)
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, c):
        pending = b""
        try:
            while True:
                data = c.recv(65536)
                if not data:
                    return
                pending += data
                while b"\n" in pending:
                    line, pending = pending.split(b"\n", 1)
                    c.sendall((json.dumps(answer(json.loads(line))) + "\n").encode())
        except OSError:
            return

    def close(self):
        self.server.close()
        for c in self.conns:
            try:
                c.shutdown(socket.SHUT_RDWR)
                c.close()
            except OSError:
                pass
        os.unlink(sock_path)


control = Control()


session = {"cookie": ""}


# A request as the app makes it: its session's cookie, and a POST's body said to be JSON.
def get(path, method="GET", body=None, cookie=None, json_type=True):
    headers = {}
    if method == "POST" and json_type:
        headers["Content-Type"] = "application/json"
    c = session["cookie"] if cookie is None else cookie
    if c:
        headers["Cookie"] = "coffee-session=" + c
    req = urllib.request.Request("http://127.0.0.1:%d%s" % (PORT, path), method=method, data=body, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=5) as r:
            return r.status, dict(r.headers), r.read()
    except urllib.error.HTTPError as e:
        return e.code, dict(e.headers), e.read()


def raw(path, host="127.0.0.1", extra="", method="GET", port=None):
    s = socket.create_connection(("127.0.0.1", port or PORT), timeout=5)
    s.sendall(("%s %s HTTP/1.1\r\nHost: %s\r\n%sConnection: close\r\n\r\n" % (method, path, host, extra)).encode())
    data = b""
    while True:
        part = s.recv(65536)
        if not part:
            break
        data += part
    s.close()
    return data


class Ws:
    def __init__(self, extra=""):
        self.s = socket.create_connection(("127.0.0.1", PORT), timeout=5)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(("GET /api/events HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n%s\r\n" % (PORT, key, extra)).encode())
        head = b""
        while b"\r\n\r\n" not in head:
            head += self.s.recv(1)
        self.status = head.split(b" ")[1]
        self.buffer = b""

    def message(self, timeout=3.0):
        self.s.settimeout(timeout)
        try:
            while True:
                if len(self.buffer) >= 2:
                    n = self.buffer[1] & 0x7F
                    at = 2
                    if n == 126:
                        n, at = struct.unpack(">H", self.buffer[2:4])[0], 4
                    elif n == 127:
                        n, at = struct.unpack(">Q", self.buffer[2:10])[0], 10
                    if len(self.buffer) >= at + n:
                        payload, self.buffer = self.buffer[at:at + n], self.buffer[at + n:]
                        return json.loads(payload)
                data = self.s.recv(65536)
                if not data:
                    return None
                self.buffer += data
        except socket.timeout:
            return None

    def close(self):
        self.s.close()


# ---- the program's flags ----
out = subprocess.run([build + "/coffee-app", "--root", root, "--check"], capture_output=True, text=True, timeout=10)
check("--check says what it would serve and touches nothing",
      out.returncode == 0 and "check = nothing touched" in out.stdout and "ui = " + root + "/usr/share/coffee-app/ui" in out.stdout, out)
bad = subprocess.run([build + "/coffee-app", "--sideways"], capture_output=True, text=True, timeout=10)
check("an unknown flag is refused", bad.returncode == 1 and "usage" in bad.stderr, bad)
bad = subprocess.run([build + "/coffee-app", "--http-port", "70000", "--check"], capture_output=True, text=True, timeout=10)
check("a port past 65535 is refused", bad.returncode == 1, bad)
out = subprocess.run([build + "/coffee-app", "--root", root, "--ui", "/nowhere", "--check"], capture_output=True, text=True, timeout=10)
check("a UI folder with no index.html: none", "ui = none" in out.stdout, out)

# The update is coffee-update's own script, its paths moved under the made-up board; the package it is given is not
# signed, which it must refuse.
update_tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../os/board/rootfs-overlay/usr/bin/coffee-update")
made("/proc/cmdline", "console=ttySTM0,115200 root=/dev/mmcblk1p5 rootwait ro booted_system=B\n")
made("/usr/share/coffee/version", "V00.01-20261204\n")
os.environ.update(COFFEE_UPDATE_CMDLINE=root + "/proc/cmdline", COFFEE_UPDATE_VERSION=root + "/usr/share/coffee/version",
                  COFFEE_UPDATE_RUN=root + "/run/coffee-update", COFFEE_UPDATE_STAGE=root + "/data/update",
                  COFFEE_UPDATE_KEY=root + "/etc/swupdate/public.pem", COFFEE_UPDATE_REBOOT="false")
out = subprocess.run([build + "/coffee-app-root", "--root", root, "--user", "0", "--update-tool", update_tool, "--check"], capture_output=True, text=True, timeout=10)
check("coffee-app-root --check: --update-tool is the update's command, given as it is, and nothing touched",
      out.returncode == 0 and "update = " + update_tool in out.stdout and "check = nothing touched" in out.stdout and
      not os.path.exists(root + "/run/coffee-app-root.sock"), out)
bad = subprocess.run([build + "/coffee-app-root", "--user", "no-such-user-here", "--check"], capture_output=True, text=True, timeout=10)
check("  a user that is none is refused", bad.returncode == 1 and "no user" in bad.stderr, bad)

import sqlite3
os.makedirs(root + "/var/lib/coffee", exist_ok=True)
db = sqlite3.connect(root + "/var/lib/coffee/coffee.db")
db.execute("CREATE TABLE IF NOT EXISTS recipes (name TEXT)")
db.execute("INSERT INTO recipes VALUES ('Espresso')")
db.execute("CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT)")
db.execute("INSERT OR REPLACE INTO settings VALUES ('Wifi.StaPassword', 'home-wifi-secret'), ('Wifi.ApPassword', 'ap-wifi-secret'), ('System.Name', 'Bench')")
db.execute("CREATE TABLE IF NOT EXISTS machine_config (key TEXT PRIMARY KEY, value TEXT)")
db.execute("INSERT OR REPLACE INTO machine_config VALUES ('productionWifiPassword', 'factory-secret')")
db.commit()
db.close()
os.makedirs(root + "/boot/firmware", exist_ok=True)
made("/reboot.sh", "#!/bin/sh\necho rebooted > %s/rebooted\n" % root)
os.chmod(root + "/reboot.sh", 0o755)
log = open(root + "/app.log", "w")
# A certificate there already, of the grinder's own key but naming another: made again at the start, the key kept.
os.makedirs(root + "/data/coffee-app", exist_ok=True)
cert_file = root + "/data/coffee-app/web.pem"
made_cert = subprocess.run(["sh", "-c", "openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days 30 -subj /CN=old "
                            "-keyout %s.key -out %s.crt 2>/dev/null && cat %s.key %s.crt > %s && openssl pkey -in %s.key -pubout" %
                            ((cert_file,) * 6)], capture_output=True, text=True, timeout=20)
old_key = made_cert.stdout
# The stock's mDNS service, as an earlier stock firmware left it on the grinder [live]: its name is replaced, the rest kept.
os.makedirs(root + "/run/stock-db", exist_ok=True)
with open(root + "/run/stock-db/avahi-https.service", "w") as f:
    f.write('<?xml version="1.0" standalone="no"?>\n<!DOCTYPE service-group SYSTEM "avahi-service.dtd">\n<service-group>\n'
            '    <name replace-wildcards="yes">Mahlkoenig grinder HSG (%h)</name>\n    <service>\n        <type>_https._tcp</type>\n'
            '        <port>443</port>\n        <txt-record>serialno=bench</txt-record>\n    </service>\n</service-group>\n')
# coffee-app-root, the little that needs root, for this user alone: root in the bench's container.
helper_socket = root + "/run/coffee-app-root.sock"
helper = subprocess.Popen([build + "/coffee-app-root", "--root", root, "--user", str(os.getuid()), "--seconds", "100",
                           "--update-tool", update_tool, "--reboot", root + "/reboot.sh"], stdout=log, stderr=subprocess.STDOUT)
for _ in range(100):
    if os.path.exists(helper_socket):
        break
    time.sleep(0.05)
app = subprocess.Popen([build + "/coffee-app", "--root", root, "--http-port", str(PORT), "--https-port", str(PORT + 1), "--seconds", "90",
                        "--plain-http"], stdout=log, stderr=subprocess.STDOUT)
for _ in range(100):
    try:
        socket.create_connection(("127.0.0.1", PORT), timeout=0.2).close()
        break
    except OSError:
        time.sleep(0.1)

# ---- the API ----
s, h, d = get("/api/state")
check("GET /api/state: the control program's state", s == 200 and json.loads(d)["distance_um"] == 68.8 and h.get("Content-Type") == "application/json", (s, d))
check("  never cached", h.get("Cache-Control") == "no-store", h)
s, h, d = get("/api/info")
check("GET /api/info: its information", s == 200 and json.loads(d)["software_version"] == "V00.01-test", (s, d))
check("  its surface alone, not signed in: no Data S, no scale", "ares" not in json.loads(d) and "bookoo" not in json.loads(d), d)
s, h, d = get("/api/state", "POST")
check("POST /api/state is refused, 405", s == 405, (s, d))

# ---- the grinder's own names alone ----
d = raw("/api/state", host="evil.example")
check("a foreign Host is refused, 421: no name of another's reaches it", d.startswith(b"HTTP/1.1 421") and b"distance_um" not in d, d[:120])
d = raw("/", host="evil.example:%d" % PORT)
check("  with a port too, and for the app's page", d.startswith(b"HTTP/1.1 421") and b"<title>app" not in d, d[:120])
for host in ("127.0.0.1:%d" % PORT, "localhost", "LOCALHOST:%d" % PORT, "[::1]:%d" % PORT, "192.168.4.1"):
    d = raw("/api/state", host=host)
    check("  its own %s is served" % host, d.startswith(b"HTTP/1.1 200"), d[:120])
hostname = socket.gethostname().lower()
d = raw("/api/state", host=hostname + ".local")
check("  its host name in .local is served", d.startswith(b"HTTP/1.1 200"), d[:120])
body = '{"do":"setting","key":"System.Name","value":"x"}'
d = raw("/api/control", method="POST", extra="Origin: https://evil.example\r\nContent-Type: application/json\r\nContent-Length: %d\r\n\r\n%s" % (len(body), body))
check("a change from another site's page is refused, 403", d.startswith(b"HTTP/1.1 403"), d[:120])
d = raw("/api/auth/sign-in", method="POST", extra="Origin: null\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}")
check("  and from an Origin of null", d.startswith(b"HTTP/1.1 403"), d[:120])
d = raw("/api/auth/sign-in", method="POST", extra="Origin: http://127.0.0.1:5173\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}")
check("  its own Origin passes (here a wrong password, 401)", d.startswith(b"HTTP/1.1 401"), d[:120])
d = raw("/api/state", extra="Origin: https://evil.example\r\n")
check("  a read with another's Origin is answered: the browser keeps it from that page", d.startswith(b"HTTP/1.1 200"), d[:120])
s, h, d = get("/api/grind")
check("an unknown request is refused, 404, never the app's page", s == 404 and json.loads(d)["error"], (s, d))
s, h, d = get("/api")
check("/api alone is refused, 404", s == 404, (s, d))

# ---- the app's files ----
s, h, d = get("/")
check("/ is the app", s == 200 and b"<title>app</title>" in d and h.get("Cache-Control") == "no-cache", (s, h, d))
s, h, d = get("/recipes/3")
check("an app's route is the app", s == 200 and b"<title>app</title>" in d, (s, d))
s, h, d = get("/assets/app-1234.js")
check("an asset, cached for good", s == 200 and d == b"console.log('app')" and "immutable" in h.get("Cache-Control", ""), (s, h))
s, h, d = get("/assets/none-1.js")
check("an asset not there: 404", s == 404, s)
d = raw("/../secret.txt")
check("a path out of the app's folder gives nothing of it", b"not for the web" not in d, d[:200])
d = raw("/assets/%2e%2e/%2e%2e/%2e%2e/secret.txt")
check("  nor an escaped one", b"not for the web" not in d, d[:200])

# ---- the admin's password ----
def post(path, j, cookie=None):
    return get(path, "POST", json.dumps(j, ensure_ascii=False).encode(), cookie)  # UTF-8 as a browser sends it


def cookie_of(h):
    v = h.get("Set-Cookie", "")
    return v.split(";")[0].split("=", 1)[1] if v.startswith("coffee-session=") else None


password_file = root + "/data/coffee-app/password"
s, h, d = get("/api/auth")
check("GET /api/auth: the serial number, not signed in", s == 200 and json.loads(d) == {"password": "serial", "signed_in": False, "serial_known": True}, d)
s, h, d = get("/api/info")
check("  /api/info leaves the serial numbers out", s == 200 and "grinder_sn" not in json.loads(d) and "hmi_sn" not in json.loads(d) and json.loads(d)["software_version"], d)
s, h, d = get("/api/update/prepare", "POST", b"{}")
check("  a change is refused, 401", s == 401 and json.loads(d)["sign_in"], (s, d))
s, h, d = get("/api/update/upload?pos=0&total=10", "PUT", b"x" * 10)
check("  an upload too", s == 401, (s, d))
s, h, d = get("/api/update")
check("  the slots are read all the same", s == 200, (s, d))
s, h, d = post("/api/auth/sign-in", {"password": "4400123457"})
check("a wrong password is refused, 401, and no cookie", s == 401 and not cookie_of(h), (s, h, d))
s, h, d = get("/api/auth/sign-in", "POST", json.dumps({"password": "4400123456"}).encode(), json_type=False)
check("a POST not said to be JSON is refused, 415: no other site's form signs in", s == 415 and not cookie_of(h), (s, d))
s, h, d = post("/api/auth/sign-in", {"password": "4400123456"})
token = cookie_of(h)
check("the serial number signs in: a cookie of 64 hex digits, HttpOnly, SameSite=Strict", s == 200 and token and len(token) == 64 and "HttpOnly" in h["Set-Cookie"] and "SameSite=Strict" in h["Set-Cookie"], (s, h))
session["cookie"] = token
s, h, d = get("/api/auth")
check("  signed in", json.loads(d)["signed_in"] is True, d)
s, h, d = get("/api/info")
check("  /api/info gives the serial numbers", json.loads(d).get("grinder_sn") == "4400123456", d)
s, h, d = get("/api/auth", cookie="0" * 64)
check("a made-up session is not signed in", json.loads(d)["signed_in"] is False, d)

# ---- the update ----
def update_state():
    with open(root + "/run/coffee-update/state.json") as f:
        return json.load(f)


s, h, d = get("/api/update")
check("GET /api/update: coffee-update's status", s == 200 and json.loads(d)["version"] == "V00.01-20261204" and json.loads(d)["other"] == "/dev/mmcblk1p4", (s, d))
check("  the other slot's version: none it can read here", json.loads(d)["other_version"] == "", d)
s, h, d = get("/api/update/prepare", "POST")
check("prepare", s == 200 and json.loads(d)["ok"] and update_state()["state"] == "UPLOAD_STARTED", (s, d))
s, h, d = get("/api/update/upload?pos=0&total=1500", "PUT", b"A" * 1000)
check("a first chunk", s == 200 and json.loads(d)["requestPos"] == 1000, (s, d))
s, h, d = get("/api/update/upload?pos=0&total=1500", "PUT", b"A" * 1000)
check("  the same chunk again is seen as repeated", s == 200 and json.loads(d)["requestPos"] == 1000, (s, d))
s, h, d = get("/api/update/upload?pos=1200&total=1500", "PUT", b"B" * 100)
check("  a chunk out of place is refused, 409, with where to go on", s == 409 and json.loads(d)["requestPos"] == 1000, (s, d))
s, h, d = get("/api/update/upload?pos=1000&total=1500", "PUT", b"B" * 500)
check("  the last chunk", s == 200 and json.loads(d)["requestPos"] == 1500 and os.path.getsize(root + "/data/update/update.swu") == 1500, (s, d))
s, h, d = get("/api/update/upload?pos=x&total=1500", "PUT", b"C")
check("  a position that is not a number is refused, 400", s == 400, (s, d))
s, h, d = get("/api/update/upload?pos=0&total=1500", "PUT", b"")
check("  an empty chunk is refused, 413", s == 413, (s, d))
s, h, d = get("/api/update/upload?pos=0&total=9999999", "PUT", b"D" * ((1 << 20) + 1))
check("  a chunk over 1 MiB is refused, 413", s == 413, (s, d))
s, h, d = get("/api/update/upload?pos=0&total=1500", "POST", b"A")
check("  POST is refused, 405", s == 405, (s, d))
grinding["on"] = True
s, h, d = get("/api/update/install", "POST")
check("no install while the grinder grinds, 409", s == 409 and "grinding" in json.loads(d)["message"] and os.path.exists(root + "/data/update/update.swu"), (s, d))
s, h, d = get("/api/update/prepare", "POST")
check("  nor a new upload", s == 409 and os.path.getsize(root + "/data/update/update.swu") == 1500, (s, d))
grinding["on"] = False
s, h, d = get("/api/update/install", "POST")
check("install takes the upload and answers at once", s == 200 and json.loads(d)["message"] == "Upload successful!", (s, d))
state = {}
for _ in range(50):  # at most 10 s
    state = update_state()
    if state["state"] in ("PACKAGE_FAILED", "UPDATE_FAILED", "UNPACK_ROOTFS", "UPDATE_COMPLETED"):
        break
    time.sleep(0.2)
check("  a package that is not signed is refused, and nothing written", state["state"] == "PACKAGE_FAILED" and not os.path.exists(root + "/data/update/installing.swu"), state)
s, h, d = get("/api/update/install", "POST")
check("  install with no upload is refused, 409", s == 409, (s, d))
s, h, d = get("/api/update/cancel", "POST", json.dumps({"message": "Connection lost"}).encode())
check("cancel: said in the update's state", s == 200 and update_state()["state"] == "UPDATE_FAILED" and update_state()["errorReason"] == "Connection lost", (s, d, update_state()))
s, h, d = get("/api/update/cancel", "POST", b"not json")
check("  with no message, its own", s == 200 and update_state()["errorReason"] == "Upload cancelled", update_state())
s, h, d = get("/api/update/flash", "POST")
check("an unknown update request is refused, 404", s == 404, (s, d))

# ---- the password changed ----
s, h, d = post("/api/auth/password", {"current": "4400123456", "set": "own", "password": "short"})
check("a password under 8 characters is refused, 400", s == 400 and "8" in json.loads(d)["message"], (s, d))
s, h, d = post("/api/auth/password", {"current": "wrong", "set": "own", "password": "grind-fine-18g"})
check("  so is a change with the current password wrong, 403", s == 403 and not os.path.exists(password_file), (s, d))
s, h, d = post("/api/auth/password", {"current": "4400123456", "set": "own", "password": "grind-fine-18g"}, cookie="")
check("  and one not signed in, 401", s == 401 and not os.path.exists(password_file), (s, d))
s, h, d = post("/api/auth/sign-in", {"password": "4400123456"}, cookie="")
other = cookie_of(h)
s, h, d = post("/api/auth/password", {"current": "4400123456", "set": "own", "password": "grind-fine-18g"})
text = open(password_file).read()
check("an own password: kept hashed, readable by root alone", s == 200 and json.loads(d)["password"] == "own" and text.startswith("pbkdf2-sha256$") and "grind-fine" not in text and (os.stat(password_file).st_mode & 0o077) == 0, (s, d, text))
s, h, d = get("/api/auth", cookie=other)
check("  every other session ended", json.loads(d)["signed_in"] is False, d)
s, h, d = get("/api/auth")
check("  the changer's own kept", json.loads(d)["signed_in"] is True and json.loads(d)["password"] == "own", d)
s, h, d = post("/api/auth/sign-in", {"password": "4400123456"}, cookie="")
check("  the serial number signs in no more", s == 401, (s, d))
s, h, d = post("/api/auth/sign-in", {"password": "grind-fine-18g"}, cookie="")
check("  the new one does", s == 200 and cookie_of(h), (s, d))
s, h, d = post("/api/auth/password", {"current": "grind-fine-18g", "set": "none"})
check("the password taken away", s == 200 and open(password_file).read().strip() == "none", (s, d))
s, h, d = get("/api/auth", cookie="")
check("  every request is the admin's", json.loads(d) == {"password": "none", "signed_in": True, "serial_known": True}, d)
s, h, d = get("/api/update/prepare", "POST", b"{}", cookie="")
check("  a change goes with no session", s == 200, (s, d))
s, h, d = post("/api/auth/password", {"set": "sideways"}, cookie="")
check("  an unknown kind is refused, 400", s == 400, (s, d))
s, h, d = post("/api/auth/password", {"set": "serial"}, cookie="")
check("the serial number again, with no password in force to give", s == 200 and not os.path.exists(password_file), (s, d))
s, h, d = get("/api/auth")
check("  which ends every session, there being no one's own to keep", json.loads(d)["signed_in"] is False, d)
serial["sn"] = "Invalid"
s, h, d = get("/api/auth", cookie="")
check("no serial number known and no password set: open, and said", json.loads(d) == {"password": "serial", "signed_in": True, "serial_known": False}, d)
s, h, d = post("/api/auth/sign-in", {"password": "Invalid"}, cookie="")
check("  \"Invalid\" is no password", s == 401, (s, d))
serial["sn"] = "4400123456"
s, h, d = post("/api/auth/sign-out", {})
s2, h2, d2 = get("/api/auth")
check("signing out ends the session and its cookie", s == 200 and "Max-Age=0" in h.get("Set-Cookie", "") and json.loads(d2)["signed_in"] is False, (s, h, d2))
for _ in range(4):
    post("/api/auth/sign-in", {"password": "nope"}, cookie="")
s, h, d = post("/api/auth/sign-in", {"password": "nope"}, cookie="")
s, h, d = post("/api/auth/sign-in", {"password": "4400123456"}, cookie="")
check("five wrong passwords hold the address back, the right one too, 429", s == 429 and 25 <= json.loads(d)["wait_s"] <= 31, (s, d))
session["cookie"] = ""

# ---- the WebSocket ----
evil = Ws("Origin: https://evil.example\r\n")
check("/api/events from another site's page is refused, 403", evil.status == b"403", evil.status)
evil.close()
ws = Ws("Origin: http://127.0.0.1:5173\r\n")
check("/api/events upgrades", ws.status == b"101", ws.status)
m = ws.message()
check("  the state at once", m and m["type"] == "state" and m["state"]["weight_g"] == 0.0, m)
check("  its surface alone, not signed in", m and "ares" not in m["state"] and "bookoo" not in m["state"], m)
m = ws.message(0.6)
check("  nothing again while the state is the same", m is None, m)
weight["g"] = 18.0
m = ws.message()
check("  a change sent within a tick", m and m["type"] == "state" and m["state"]["weight_g"] == 18.0, m)
ws2 = Ws()
m = ws2.message()
check("a second client is sent the state at once too", m and m["state"]["weight_g"] == 18.0, m)
ws2.close()
s, h, d = get("/api/events", "POST")
check("POST /api/events is refused, 405", s == 405, s)

# ---- the control program's readings and changes, the system ----
s, h, d = get("/api/control?get=recipes")
check("GET /api/control needs the admin, 401", s == 401 and json.loads(d)["sign_in"] and not asked, (s, d))
s, h, d = post("/api/control", {"do": "setting", "key": "System.Name", "value": "x"})
check("  POST too, and the control program is not asked", s == 401 and not asked, (s, d))
s, h, d = get("/api/system/database")
check("  the database's download too", s == 401, s)
s, h, d = post("/api/system/reboot", {})
check("  the reboot too", s == 401 and not os.path.exists(root + "/rebooted"), s)
with open(root + "/data/coffee-app/password", "w") as f:
    f.write("none\n")  # no password: every request the admin's
s, h, d = get("/api/control?get=recipes")
check("a reading, as the control program gives it", s == 200 and json.loads(d)["echo"] == {"get": "recipes"}, (s, d))
s, h, d = get("/api/state")
check("the state whole to the admin", s == 200 and json.loads(d)["ares"]["peer"] and json.loads(d)["bookoo"]["scale"], d)
whole = Ws()
m = whole.message()
check("  and on a WebSocket opened by the admin", m and m["state"].get("ares", {}).get("peer") == "34:CD:B0:E3:7C:F2", m)
whole.close()
s, h, d = get("/api/control?get=grinds&n=20")
check("  with its count", json.loads(d)["echo"] == {"get": "grinds", "n": 20}, d)
asked.clear()
s, h, d = get("/api/control?get=network&timeframe=2")
check("  a timeframe passed on as the number it is", json.loads(d)["echo"] == {"get": "network", "timeframe": 2}, d)
s, h, d = get("/api/control?get=state_of_mind")
check("  an unknown reading is refused, 404", s == 404, (s, d))
s, h, d = post("/api/control", {"do": "setting", "key": "System.Name", "value": "x"})
check("a change, passed on as it is", s == 200 and asked[-1] == {"do": "setting", "key": "System.Name", "value": "x"}, (s, d))
s, h, d = post("/api/control", {"do": "setting", "key": "System.Name", "value": -1})
check("  a refusal said with its message", s == 200 and json.loads(d)["ok"] is False and json.loads(d)["message"] == "out of range", (s, d))
n = len(asked)
for refused in ({"do": "grind", "recipe": 0}, {"do": "manual"}, {"do": "purge"}, {"do": "button", "name": "top", "event": "click"},
                {"do": "screen", "grind_start": True}, {"do": "update"}, {"do": "special_recipe", "mode": 0}, {"do": "ares", "link": "on"},
                {"do": "ares", "adjustment": {"direction": 1}}, {"get": "recipes"}, {"do": "setting", "get": "state"}, [1, 2]):
    s, h, d = post("/api/control", refused)
    check("  never a grind, a button or another program's word: %s refused, 400" % json.dumps(refused), s == 400, (s, d))
for refused in ({"do": "reboot"}, {"do": "mdns", "name": "x"}, {"do": "database"}):
    s, h, d = post("/api/control", refused)
    check("  never coffee-app-root's: %s refused, 400" % json.dumps(refused), s == 400, (s, d))
s, h, d = get("/api/control?get=database")
check("  nor its database's copy by a reading", s in (400, 404) and not d.startswith(b"SQLite"), (s, d[:60]))
check("  and the control program never asked", len(asked) == n, asked[n:])
# A recipe's name and icon, ours [my decision, 2026-12-06]: passed on as they are, the name's letters whole.
s, h, d = post("/api/control", {"do": "recipe", "recipe": 2, "field": "name", "value": "Café crème ☕"})
check("a recipe's name passed on, its UTF-8 whole", s == 200 and asked[-1] == {"do": "recipe", "recipe": 2, "field": "name", "value": "Café crème ☕"}, (s, d, asked[-1:]))
s, h, d = post("/api/control", {"do": "recipe", "recipe": 2, "field": "name", "value": ""})
check("  an empty one, to take it away", s == 200 and asked[-1]["value"] == "", (s, d))
s, h, d = post("/api/control", {"do": "recipe", "recipe": 2, "field": "name", "value": "Seventeen letters"})
check("  one too long refused with the grinder's words", s == 200 and json.loads(d)["ok"] is False and "16 characters" in json.loads(d)["message"], (s, d))
s, h, d = post("/api/control", {"do": "recipe", "recipe": 2, "field": "icon", "value": "BottomlessCup"})
check("a recipe's icon passed on", s == 200 and asked[-1] == {"do": "recipe", "recipe": 2, "field": "icon", "value": "BottomlessCup"}, (s, d))
n = len(asked)
for refused in ({"do": "recipe", "recipe": 2, "field": "name", "value": "x", "get": "recipes"}, {"do": "recipes", "recipe": 2, "field": "name", "value": "x"},
                {"do": ["recipe"], "recipe": 2, "field": "icon", "value": "SingleCup"}):
    s, h, d = post("/api/control", refused)
    check("  never with another request in it, nor by another word: %s refused, 400" % json.dumps(refused, ensure_ascii=False), s == 400, (s, d))
check("  and the control program never asked", len(asked) == n, asked[n:])
# The Bookoo scale: the screen's search, pairing and forgetting, never coffee-bookoo's words.
for allowed in ({"do": "bookoo", "search": True}, {"do": "bookoo", "pair": {"address": "D1:05:1A:A1:15:2D", "type": 2, "name": "BOOKOO_SC 202004"}},
                {"do": "bookoo", "forget": True}):
    s, h, d = post("/api/control", allowed)
    check("the scale's %s passed on" % next(k for k in allowed if k != "do"), s == 200 and asked[-1] == allowed, (s, d))
n = len(asked)
for refused in ({"do": "bookoo", "link": "connected", "weight_g": 18}, {"do": "bookoo", "found": []},
                {"do": "bookoo", "shot": {"brew_ms": 28000, "weight_mg": 36000, "end": "timer"}}, {"do": "bookoo", "search": False},
                {"do": "bookoo", "forget": True, "shot": {"brew_ms": 28000, "weight_mg": 36000}}, {"do": "bookoo"}):
    s, h, d = post("/api/control", refused)
    check("  never coffee-bookoo's word: %s refused, 400" % json.dumps(refused), s == 400, (s, d))
check("  and the control program never asked", len(asked) == n, asked[n:])
s, h, d = post("/api/control", {"do": "ares", "answer": 3, "apply": True})
check("the Data S's adjustment answered", s == 200 and asked[-1] == {"do": "ares", "answer": 3, "apply": True}, (s, d))
# The Data S: paired and forgotten here as on the panel, never coffee-ares's words.
for allowed in ({"do": "ares", "pair": True}, {"do": "ares", "forget": True}):
    s, h, d = post("/api/control", allowed)
    check("the Data S's %s passed on" % next(k for k in allowed if k != "do"), s == 200 and asked[-1] == allowed, (s, d))
n = len(asked)
for refused in ({"do": "ares", "pair": False}, {"do": "ares", "pair": True, "forget": True}, {"do": "ares", "link": "linked", "peer": "x"},
                {"do": "ares", "adjustment": {"direction": 0, "size": 5, "counter": 9}}, {"do": "ares"}):
    s, h, d = post("/api/control", refused)
    check("  never coffee-ares's word: %s refused, 400" % json.dumps(refused), s == 400, (s, d))
check("  and the control program never asked", len(asked) == n, asked[n:])
s, h, d = get("/api/system/database")
check("the database's download: a whole copy", s == 200 and d.startswith(b"SQLite format 3") and b"Espresso" in d and "attachment" in h.get("Content-Disposition", ""), (s, h))
check("  with no password in it: the Wi-Fi's, the access point's, the factory's", not any(x in d for x in (b"home-wifi-secret", b"ap-wifi-secret", b"factory-secret")) and b"Wifi.StaPassword" in d, d.count(b"secret"))
check("  while the database itself keeps them (the check can fail)", b"home-wifi-secret" in open(root + "/var/lib/coffee/coffee.db", "rb").read(), "")
grinding["on"] = True
s, h, d = post("/api/system/reboot", {})
check("no reboot while grinding, 409", s == 409 and not os.path.exists(root + "/rebooted"), (s, d))
grinding["on"] = False
moving["on"] = True
s, h, d = post("/api/system/reboot", {})
check("  nor while the discs move", s == 409, (s, d))
moving["on"] = False
s, h, d = post("/api/system/reboot", {})
for _ in range(30):
    if os.path.exists(root + "/rebooted"):
        break
    time.sleep(0.1)
check("a reboot: answered, then the reboot run", s == 200 and os.path.exists(root + "/rebooted"), (s, d))
service = open(root + "/run/coffee-avahi-https.service").read() if os.path.exists(root + "/run/coffee-avahi-https.service") else ""
check("the mDNS service written with the grinder's name, escaped", "<txt-record>grindername=Bench &lt;grinder&gt;</txt-record>" in service and "<port>443</port>" in service, service)
check("  named E64 WS, not the maker's name, the stock's other lines kept",
      '<name replace-wildcards="yes">E64 WS (%h)</name>' in service and "Mahlkoenig" not in service and "serialno=bench" in service, service)
pem = open(cert_file).read()
check("a key and a certificate made at the start", "PRIVATE KEY" in pem and "CERTIFICATE" in pem and oct(os.stat(cert_file).st_mode & 0o777) == "0o600", pem[:40])
text = subprocess.run(["openssl", "x509", "-noout", "-text"], input=pem, capture_output=True, text=True, timeout=10).stdout
key_now = subprocess.run(["openssl", "pkey", "-pubout"], input=pem, capture_output=True, text=True, timeout=10).stdout
check("  one naming another made again for the grinder's names, its key kept", old_key and key_now == old_key and "CN=old" not in text and
      "IP Address:192.168.4.1" in text and "DNS:%s.local" % hostname in text and "127.0.0.1" not in text, (old_key[:30], text[:300]))
import datetime
start = subprocess.run(["openssl", "x509", "-noout", "-startdate", "-enddate"], input=pem, capture_output=True, text=True, timeout=10).stdout
years = [int(line.split()[-2]) for line in start.splitlines()]
fingerprint_file = root + "/data/coffee-app/web.sha256"
fingerprint = open(fingerprint_file).read() if os.path.exists(fingerprint_file) else ""
wanted = subprocess.run(["openssl", "x509", "-noout", "-fingerprint", "-sha256"], input=pem, capture_output=True, text=True, timeout=10).stdout
wanted = wanted.strip().split("=", 1)[-1].upper()
old_print = subprocess.run(["sh", "-c", "openssl x509 -noout -fingerprint -sha256 -in %s.crt" % cert_file], capture_output=True, text=True, timeout=10).stdout
check("  its SHA-256 fingerprint beside it, for the panel: the certificate's, 32 pairs, readable by all",
      fingerprint == wanted + "\n" and len(wanted.split(":")) == 32 and oct(os.stat(fingerprint_file).st_mode & 0o777) == "0o644", (fingerprint, wanted))
check("  and not the old certificate's (the check can fail)", old_print and old_print.strip().split("=", 1)[-1].upper() != fingerprint.strip(), old_print)
check("  dated by the clock, not from 1970, for 825 days", len(years) == 2 and years[0] >= datetime.date.today().year - 1 and years[1] - years[0] in (2, 3), start)
import ssl
tls = ssl.create_default_context()
tls.check_hostname = False
tls.verify_mode = ssl.CERT_NONE
try:
    with urllib.request.urlopen("https://127.0.0.1:%d/api/state" % (PORT + 1), context=tls, timeout=5) as r:
        secure = (r.status, json.loads(r.read())["distance_um"])
except Exception as e:
    secure = e
check("HTTPS serves the same API", secure == (200, 68.8), secure)
os.unlink(root + "/data/coffee-app/password")

# ---- HTTP sent on to HTTPS, and the cookie Secure there ----
REDIRECTED = PORT + 2
second = subprocess.Popen([build + "/coffee-app", "--root", root, "--http-port", str(REDIRECTED), "--https-port", str(REDIRECTED + 1), "--seconds", "30",
                           "--root-socket", "", "--password-file", root + "/data/coffee-app/second-password"], stdout=log, stderr=subprocess.STDOUT)
for _ in range(100):
    try:
        socket.create_connection(("127.0.0.1", REDIRECTED + 1), timeout=0.2).close()
        break
    except OSError:
        time.sleep(0.1)
d = raw("/api/state?x=1", host="127.0.0.1:%d" % REDIRECTED, port=REDIRECTED)
check("HTTP answers with HTTPS, 308, the request's own path", d.startswith(b"HTTP/1.1 308") and ("Location: https://127.0.0.1:%d/api/state?x=1" % (REDIRECTED + 1)).encode() in d and b"distance_um" not in d, d[:200])
body = '{"password":"4400123456"}'
d = raw("/api/auth/sign-in", host="127.0.0.1", port=REDIRECTED, method="POST", extra="Content-Type: application/json\r\nContent-Length: %d\r\n\r\n%s" % (len(body), body))
check("  a sign-in over HTTP too: no cookie, never the password checked", d.startswith(b"HTTP/1.1 308") and b"coffee-session" not in d, d[:200])
d = raw("/", host="evil.example", port=REDIRECTED)
check("  a foreign Host is refused before it is sent on", d.startswith(b"HTTP/1.1 421"), d[:120])
c = http.client.HTTPSConnection("127.0.0.1", REDIRECTED + 1, context=tls, timeout=5)
c.request("POST", "/api/auth/sign-in", body, {"Content-Type": "application/json"})
r = c.getresponse()
r.read()
check("over HTTPS the cookie is Secure, HttpOnly, SameSite=Strict", r.status == 200 and all(x in (r.getheader("Set-Cookie") or "") for x in ("Secure", "HttpOnly", "SameSite=Strict")), (r.status, r.getheader("Set-Cookie")))
c.close()
second.terminate()
second.wait(5)


# A sign-in from another address of the loopback's (Linux answers on all of 127/8): its status and its cookie.
def sign_in_from(address, password):
    c = http.client.HTTPConnection("127.0.0.1", PORT, source_address=(address, 0), timeout=5)
    c.request("POST", "/api/auth/sign-in", json.dumps({"password": password}), {"Content-Type": "application/json"})
    r = c.getresponse()
    r.read()
    c.close()
    return r.status, r.getheader("Set-Cookie") or ""


# 127.0.0.1 is held back by the five wrong passwords above: from another address.
s, c = sign_in_from("127.0.8.1", "4400123456")
check("  over the bench's plain HTTP it is not Secure, or it would never come back", s == 200 and "coffee-session=" in c and "Secure" not in c, (s, c))

# ---- wrong passwords spread over more than 256 addresses ----
# The right one just now began the count for all again: ten wrong in a row from any addresses, then every one held.
statuses = [sign_in_from("127.0.%d.%d" % (1 + i // 250, 1 + i % 250), "guess-%d" % i)[0] for i in range(300)]
check("300 addresses, one wrong password each: past ten in a row, every address is held back, 429",
      statuses[:10] == [401] * 10 and statuses[10:] == [429] * 290, statuses[:14])
check("  a new address too, even with the right password", sign_in_from("127.0.9.9", "4400123456")[0] == 429, "")

# ---- the control program gone, and back ----
while ws.message(0.5):  # the states the checks above made, taken first
    pass
control.close()
m = ws.message()
check("the control program gone: said on the WebSocket", m == {"type": "control", "connected": False}, m)
s, h, d = get("/api/state")
check("  and /api/state is 503", s == 503 and "does not answer" in json.loads(d)["error"], (s, d))
control = Control()
m = ws.message(5)
check("  back: said, then the state whole again", m == {"type": "control", "connected": True} and (ws.message() or {}).get("type") == "state", m)
ws.close()

# ---- coffee-app-root: root's little, for coffee-app's user alone ----
def ask_root(request, bytes_=b"", path=helper_socket, line=None):
    c = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    c.settimeout(15)
    c.connect(path)
    c.sendall(line if line is not None else json.dumps(request).encode() + b"\n" + bytes_)
    said = b""
    while not said.endswith(b"\n"):
        got = c.recv(1)
        if not got:
            break
        said += got
    answer = json.loads(said) if said else {}
    data = b""
    while len(data) < answer.get("bytes", 0):
        got = c.recv(65536)
        if not got:
            break
        data += got
    c.close()
    return answer, data

mode = os.stat(helper_socket)
check("its socket is its user's alone, 0600", oct(mode.st_mode & 0o777) == "0o600" and mode.st_uid == os.getuid(), oct(mode.st_mode))
a, data = ask_root({"do": "database"})
check("  the database's copy, every password emptied", a.get("ok") and data.startswith(b"SQLite format 3") and b"home-wifi-secret" not in data, a)
a, _ = ask_root({"do": "update", "args": ["status"]})
check("  coffee-update's status", a.get("ok") and a.get("version") == "V00.01-20261204", a)
for wrong in ({"do": "shell", "args": ["sh"]}, {"do": "update", "args": ["/bin/sh"]}, {"do": "update", "args": ["status", "--force"]},
              {"do": "update", "args": ["install", "/tmp/x.swu"]}, {"do": "update", "args": ["failed", "x" * 201]},
              {"do": "update", "args": ["chunk", 0, 10]}, {"do": "update", "args": ["chunk", "0", "10"], "bytes": 10},
              {"do": "update", "args": ["chunk", 0, 10], "bytes": (1 << 20) + 1}, {"do": "update", "args": ["chunk", -1, 10], "bytes": 1},
              {"do": "update", "args": ["chunk", 0, 0], "bytes": 1}, {"do": "update", "args": "status"},
              {"do": "mdns", "name": 7}, {"do": "mdns", "name": "x" * 201}, {"do": "database ", "x": 1}, {"do": 1}, ["update"]):
    a, _ = ask_root(wrong)
    check("  refused: %s" % json.dumps(wrong)[:70], a.get("ok") is False, a)
a, _ = ask_root(None, line=b"{" + b" " * 5000)
check("  refused: a line over 4 KiB", a.get("ok") is False and "4 KiB" in a.get("message", ""), a)
a, _ = ask_root({"do": "update", "args": ["chunk", 0, 10], "bytes": 10}, b"x" * 4)
check("  a chunk that does not all come is refused, not half-given", a.get("ok") is False, a)
if os.getuid() == 0:
    # A user of another uid: the socket's mode keeps it out, and the kernel's word for the peer besides.
    other = subprocess.run([sys.executable, "-I", "-c", "import socket,sys\ns=socket.socket(socket.AF_UNIX)\n"
                            "try:\n  s.connect(sys.argv[1]); print('connected')\nexcept PermissionError: print('refused')", helper_socket],
                           user=65534, capture_output=True, text=True, timeout=10)
    check("another user cannot open its socket", other.stdout.strip() == "refused", other)
    nobody_socket = "/tmp/coffee-app-root-nobody-%d.sock" % os.getpid()
    nobody = subprocess.Popen([build + "/coffee-app-root", "--user", "65534", "--socket", nobody_socket, "--seconds", "20",
                               "--avahi-service", "", "--update-tool", "/bin/false", "--reboot", "/bin/false"], stdout=log, stderr=subprocess.STDOUT)
    for _ in range(100):
        if os.path.exists(nobody_socket):
            break
        time.sleep(0.05)
    a, _ = ask_root({"do": "database"}, path=nobody_socket)
    check("  and a peer of another uid is refused by its uid, even root, whom the mode lets in", a == {"ok": False, "message": "not yours to ask"}, a)
    theirs = subprocess.run([sys.executable, "-I", "-c", "import socket,sys\ns=socket.socket(socket.AF_UNIX)\ns.settimeout(5)\n"
                             "s.connect(sys.argv[1]); s.sendall(b'{\"do\":\"nothing\"}\\n'); print(s.recv(200).decode())", nobody_socket],
                            user=65534, capture_output=True, text=True, timeout=10)
    check("  while its own user is answered (the check can pass)", "no such request" in theirs.stdout, theirs)
    nobody.terminate()
    nobody.wait(5)
else:
    print("skip  another user's checks: they need root")

helper.terminate()
helper.wait(5)
app.terminate()
try:
    app.wait(5)
    check("a signal ends it", app.returncode == 0, app.returncode)
except subprocess.TimeoutExpired:
    app.kill()
    check("a signal ends it", False, "still running")
sys.exit(failed)
