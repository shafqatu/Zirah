#!/usr/bin/env python3
"""The bridge against a stand-in Zirah Downloads, speaking Firefox's framing.

    python3 bridge_test.py BUILD_DIR     (run-bridge-tests.sh builds what it needs first)

BUILD_DIR has zirah-downloads-bridge, zirah-downloads-bridge-test and
zirah-downloads-fake. The test starts its own session bus (a dbus-daemon with
a private config) on which org.zirah.Downloads is D-Bus-activatable: the
stand-in starts on the first call, as the real Downloads would. The harness
plays Firefox: the bridge is its child, and the test build of the bridge is
told (ZIRAH_DOWNLOADS_TEST_PARENT) to take this interpreter for Firefox.
Only made-up data. Exits non-zero on any failure.
"""
import json
import os
import pty
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import select

BUILD = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
HERE = os.path.join(BUILD, "downloads-firefox")
BRIDGE = os.path.join(HERE, "zirah-downloads-bridge-test")
RELEASE = os.path.join(HERE, "zirah-downloads-bridge")
FAKE = os.path.join(HERE, "zirah-downloads-fake")
ADDON = "downloads@zirah"
MANIFEST = "/usr/lib/mozilla/native-messaging-hosts/org.zirah.downloads.json"
PYTHON = os.path.realpath(sys.executable)
SECRET = "s3cr3t-cookie-value"
MB = 1024 * 1024

checks = failures = 0


def check(cond, what, detail=""):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print(f"FAIL {what}" + (f"\n     {detail}" if detail else ""), flush=True)
    return cond


# ---- a private session bus, with Downloads activatable on it ------------------------------------------
tmp = tempfile.mkdtemp(prefix="dlfx-")
home = os.path.join(tmp, "home")
services = os.path.join(tmp, "services")
os.makedirs(os.path.join(home, ".config", "zirah"))
os.makedirs(services)
config, log = os.path.join(tmp, "fake.json"), os.path.join(tmp, "fake.log")
service_file = os.path.join(services, "org.zirah.Downloads.service")
with open(service_file, "w") as f:
    f.write(f"[D-BUS Service]\nName=org.zirah.Downloads\nExec={FAKE} {config} {log}\n")
with open(os.path.join(tmp, "bus.conf"), "w") as f:
    f.write(f"""<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:path={tmp}/bus</listen>
  <servicedir>{services}</servicedir>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
""")
daemon = subprocess.Popen(["dbus-daemon", f"--config-file={tmp}/bus.conf", "--nofork", "--print-address=1"],
                          stdout=subprocess.PIPE, stderr=open(os.path.join(tmp, "bus.log"), "w"), text=True)
address = daemon.stdout.readline().strip()
check(address.startswith("unix:"), "a private session bus", address)

env = dict(os.environ, HOME=home, XDG_CONFIG_HOME=os.path.join(home, ".config"), DBUS_SESSION_BUS_ADDRESS=address,
           ZIRAH_DOWNLOADS_TEST_PARENT=PYTHON)
env.pop("DBUS_STARTER_ADDRESS", None)


def fake(**settings):
    with open(config, "w") as f:
        json.dump(settings, f)


def calls():
    if not os.path.exists(log):
        return []
    with open(log) as f:
        return [json.loads(l) for l in f if l.strip()]


def bus(method, *args):
    r = subprocess.run(["dbus-send", f"--bus={address}", "--print-reply", "--dest=org.freedesktop.DBus", "/org/freedesktop/DBus",
                        f"org.freedesktop.DBus.{method}", *args], capture_output=True, text=True)
    return r.stdout


def downloads_running():
    return "boolean true" in bus("NameHasOwner", "string:org.zirah.Downloads")


# ---- a bridge, as Firefox starts it ----------------------------------------------------------------------
class Bridge:
    def __init__(self, program=BRIDGE, addon=ADDON, extra_env=None):
        self.err = tempfile.TemporaryFile()
        self.p = subprocess.Popen([program, MANIFEST, addon], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err,
                                  env=dict(env, **(extra_env or {})))
        self.buf = b""
        self.next = 1
        self.events = []

    def raw(self, data):
        self.p.stdin.write(data)
        self.p.stdin.flush()

    def frame(self, payload: bytes):
        self.raw(struct.pack("=I", len(payload)) + payload)

    def send(self, obj):
        self.frame(json.dumps(obj).encode())

    def read(self, timeout=10.0):
        """One message, or None on timeout or end of output."""
        end = time.time() + timeout
        while True:
            if len(self.buf) >= 4:
                (n,) = struct.unpack("=I", self.buf[:4])
                if len(self.buf) >= 4 + n:
                    msg, self.buf = self.buf[4:4 + n], self.buf[4 + n:]
                    return json.loads(msg)
            left = end - time.time()
            if left <= 0:
                return None
            r, _, _ = select.select([self.p.stdout], [], [], left)
            if not r:
                return None
            chunk = os.read(self.p.stdout.fileno(), 65536)
            if not chunk:
                return None
            self.buf += chunk

    def reply(self, rid, timeout=10.0):
        while True:
            m = self.read(timeout)
            if m is None or "event" not in m:
                if m is not None and m.get("id") not in (rid, 0):
                    print(f"     (reply to {m.get('id')} while waiting for {rid})")
                return m
            self.events.append(m)

    def call(self, type_, timeout=10.0, **params):
        rid = self.next
        self.next += 1
        self.send({"v": 1, "id": rid, "type": type_, **params})
        return self.reply(rid, timeout)

    def stderr(self):
        self.err.seek(0)
        return self.err.read()

    def close(self):
        try:
            self.p.stdin.close()
        except Exception:
            pass
        try:
            return self.p.wait(5)
        except subprocess.TimeoutExpired:
            self.p.kill()
            return None


def item(**over):
    base = {"url": "https://cdn.example.org/files/alpha-1.0.iso", "filename": "alpha-1.0.iso", "size": 3328599654}
    base.update(over)
    return base


COOKIE = {"name": "session", "value": SECRET, "domain": "cdn.example.org", "path": "/", "secure": True, "httpOnly": True,
          "hostOnly": True, "expires": 0}

# ---- the process: started by "Firefox", dumpable, no core files -------------------------------------------------
fake(startDelayMs=1500)
b = Bridge()
pid = b.p.pid
r = b.call("hello")
check(r and r.get("ok") and r.get("protocol") == 1 and isinstance(r.get("version"), str), "hello", r)
check(r and r.get("look", {}).get("theme") == "Frosted" and r["look"].get("textSize") == "Default", "the default look", r)
check(not downloads_running() and not calls(), "hello doesn't start Downloads")
check(os.readlink(f"/proc/{pid}/exe") == os.path.realpath(BRIDGE), "/proc/PID/exe is readable (dumpable)")
with open(f"/proc/{pid}/limits") as f:
    core = [l for l in f if l.startswith("Max core file size")]
check(core and core[0].split()[4] == "0", "no core files", core)

# ---- settings: the first call starts Downloads and waits for it ---------------------------------------------------
t0 = time.time()
r = b.call("settings", timeout=30)
took = time.time() - t0
check(r and r.get("ok") and r.get("enabled") is True and r.get("minBytes") == 20 * MB, "settings from Downloads", r)
check(took >= 1.4, "the first call waited while D-Bus started Downloads", took)
check(downloads_running(), "Downloads is running now")
c = calls()
check(len(c) == 1 and c[0]["method"] == "FirefoxSettings", "one FirefoxSettings call", c)
if c:
    check(c[0]["pid"] == pid, "the bridge made the D-Bus call itself (no helper in between)", c[0])
    check(c[0]["exe"] == os.path.realpath(BRIDGE) and c[0]["parentExe"] == PYTHON, "Downloads sees the bridge, and its parent", c[0])

fake(enabled=False, minBytes=100 * MB)
r = b.call("settings")
check(r and r.get("ok") and r.get("enabled") is False and r.get("minBytes") == 100 * MB, "settings follow Downloads", r)
fake(settingsShape="bad")
r = b.call("settings")
check(r and r.get("ok") is False and r.get("error") == "failed", "a malformed answer from Downloads", r)

# ---- handOver ------------------------------------------------------------------------------------------------------
fake(status="accepted", download="dl-7f3a")
n = len(calls())
full = item(finalUrl="https://cdn2.example.org/a/alpha-1.0.iso", mime="application/x-iso9660-image",
            referrer="https://www.example.org/downloads/", page="https://www.example.org/downloads/#alpha",
            userAgent="Mozilla/5.0 (X11; Linux aarch64; rv:128.0) Gecko/20100101 Firefox/128.0",
            cookies=[COOKIE, {"name": "pref", "value": "dark mode \"on\"", "domain": ".example.org", "path": "/files",
                              "secure": False, "httpOnly": False, "hostOnly": False, "expires": 1893456000}],
            checksum="sha256:" + "ab" * 32)
r = b.call("handOver", **full)
check(r and r.get("ok") and r.get("status") == "accepted" and r.get("download") == "dl-7f3a", "a hand-over is accepted", r)
c = calls()[n:]
check(len(c) == 1 and c[0]["method"] == "HandOver" and c[0]["signature"] == "a{sv}", "one HandOver(a{sv}) call", c)
if c:
    a = c[0]["args"]
    want = {"url": ("s", full["url"]), "finalUrl": ("s", full["finalUrl"]), "filename": ("s", "alpha-1.0.iso"),
            "size": ("x", 3328599654), "mime": ("s", full["mime"]), "referrer": ("s", full["referrer"]), "page": ("s", full["page"]),
            "userAgent": ("s", full["userAgent"]), "checksum": ("s", "sha256:" + "ab" * 32), "checksumSource": ("s", "page")}
    for k, (t, v) in want.items():
        check(a.get(k) == {"type": t, "value": v}, f"HandOver gets {k} as {t}", a.get(k))
    dl = a.get("deadline", {})
    check(dl.get("type") == "x" and time.time() * 1000 < dl.get("value", 0) < (time.time() + 30) * 1000,
          "and the time it must be answered by (ms since the epoch, within the call's wait)", dl)
    check(set(a) == set(want) | {"cookies", "deadline"}, "and no other keys", sorted(a))
    ck = a.get("cookies", {})
    check(ck.get("type") == "aa{sv}" and len(ck.get("value", [])) == 2, "cookies as aa{sv}", ck.get("type"))
    if ck.get("value"):
        first = ck["value"][0]
        types = {k: v["type"] for k, v in first.items()}
        check(types == {"name": "s", "value": "s", "domain": "s", "path": "s", "secure": "b", "httpOnly": "b", "hostOnly": "b", "expires": "x"},
              "each cookie's fields and types", types)
        check(first["value"]["value"] == SECRET and first["secure"]["value"] is True and first["expires"]["value"] == 0, "a cookie's values", first)
        check(ck["value"][1]["value"]["value"] == "dark mode \"on\"" and ck["value"][1]["expires"]["value"] == 1893456000, "the second cookie")

n = len(calls())
r = b.call("handOver", **item(size=-1, filename="Ubuntu 24.04 — ü.iso"))
check(r and r.get("ok") and r.get("status") == "accepted", "a hand-over with only the required fields", r)
c = calls()[n:]
if check(len(c) == 1, "one call"):
    a = c[0]["args"]
    check(all(a[k] == {"type": "s", "value": ""} for k in ("finalUrl", "mime", "referrer", "page", "userAgent", "checksum", "checksumSource")),
          "what was left out is sent as \"\"", a)
    check(a["size"] == {"type": "x", "value": -1} and a["cookies"] == {"type": "aa{sv}", "value": []}, "size -1, no cookies", a)
    check(a["filename"]["value"] == "Ubuntu 24.04 — ü.iso", "a name with spaces and accents")
r = b.call("handOver", **item(size=2 ** 53 - 1, checksum="sha512:" + "0f" * 64, cookies=[dict(COOKIE, name="")]))
check(r and r.get("ok"), "the largest size, a SHA-512, a cookie without a name", r)

fake(status="declined")
r = b.call("handOver", **item())
check(r and r.get("ok") and r.get("status") == "declined" and "download" not in r, "Downloads declines", r)
for answer in ({"status": "error"}, {"status": "maybe"}, {"status": "accepted", "download": ""}, {"status": "accepted", "download": "a b"}):
    fake(**answer)
    r = b.call("handOver", **item())
    check(r and r.get("ok") is False and r.get("error") == "failed", f"Downloads answers {answer}", r)
fake(error="org.freedesktop.DBus.Error.AccessDenied")
r = b.call("handOver", **item())
check(r and r.get("ok") is False and r.get("error") == "failed", "Downloads refuses the caller", r)

# ---- takeBack, show --------------------------------------------------------------------------------------------------
fake()
n = len(calls())
r = b.call("takeBack", download="dl-7f3a")
check(r and r.get("ok") and r.get("taken") is True, "takeBack", r)
c = calls()[n:]
check(len(c) == 1 and c[0]["method"] == "TakeBack" and c[0]["args"] == {"download": "dl-7f3a"}, "TakeBack(s) with the id", c)
fake(taken=False)
r = b.call("takeBack", download="dl-unknown")
check(r and r.get("ok") and r.get("taken") is False, "takeBack of something Downloads doesn't have", r)
fake()
n = len(calls())
r = b.call("show")
check(r and r.get("ok") and len(r) == 3, "show", r)
check([x["method"] for x in calls()[n:]] == ["Show"], "Show()")

# ---- mark: a download Firefox kept says where it came from --------------------------------------------------------
def file(name, text=b"MZ", where=None):
    path = os.path.join(where or os.path.join(home, "Downloads"), name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(text)
    return path


def marks(path):
    names = ("user.xdg.origin.url", "user.xdg.referrer.url", "user.zirah.saved-by", "user.zirah.downloaded")
    have = os.listxattr(path)
    return [os.getxattr(path, n).decode() if n in have else "" for n in names]


n = len(calls())
kept = file("Tiny Tasks — ü.exe")
r = b.call("mark", path=kept, url="https://tinytasks.example/get/Setup.exe?key=" + SECRET, page="https://tinytasks.example/download#x")
check(r and r.get("ok") and r.get("marked") is True, "a finished download is marked", r)
m = marks(kept)
check(m[:3] == ["https://tinytasks.example/get/Setup.exe", "https://tinytasks.example/download", "Firefox"],
      "its address and page, without what's after the ?, and who saved it", m)
check(re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ", m[3]), "and when", m)
kept = file("made by a page.zip")
r = b.call("mark", path=kept, page="https://www.example.org/")
check(r and r.get("marked") is True and marks(kept)[:3] == ["", "https://www.example.org/", "Firefox"], "only the page known", marks(kept))
kept = file("folder/inside.pdf")
r = b.call("mark", path=kept, url="", page="")
check(r and r.get("marked") is True and marks(kept)[:3] == ["", "", "Firefox"], "no address at all: from Firefox", marks(kept))

# ...and what it won't put a mark on
old = file("old.exe")
os.utime(old, (time.time() - 900, time.time() - 900))
hidden = file("x.desktop", where=os.path.join(home, ".local", "share"))
hidden2 = file(".hidden.exe")
outside = file("outside.exe", where=tmp)
real = file("real.exe")
linked = os.path.join(home, "Downloads", "link.exe")
os.symlink(real, linked)
os.symlink(os.path.join(home, ".local"), os.path.join(home, "Downloads", "sneaky"))
os.symlink(tmp, os.path.join(home, "Downloads", "away"))
twice = file("twice.exe")
os.link(twice, os.path.join(home, "Downloads", "twice-too.exe"))
pipe = os.path.join(home, "Downloads", "pipe")
os.mkfifo(pipe)
downloads = os.path.join(home, "Downloads")
for path, target, what in [(old, old, "a file written 15 minutes ago"), (hidden, hidden, "a file in a hidden folder"), (hidden2, hidden2, "a hidden file"),
                           (outside, outside, "a file outside the home folder"), (linked, real, "a link"),
                           (downloads + "/sneaky/share/x.desktop", hidden, "a way into a hidden folder through a link"),
                           (downloads + "/away/outside.exe", outside, "a way out of the home folder through a link"),
                           (downloads + "/../../outside.exe", outside, "and through .."),
                           (twice, twice, "a file with another name elsewhere"), (pipe, None, "a pipe"), (downloads, downloads, "a folder"),
                           (downloads + "/gone.exe", None, "a file that isn't there")]:
    t0 = time.time()
    r = b.call("mark", path=path, url="https://a.example/x.exe")
    check(r and r.get("ok") and r.get("marked") is False and time.time() - t0 < 2, f"not marked: {what}", r)
    check(target is None or marks(target)[2] == "", f"and nothing written: {what}", target and marks(target))
check(len(calls()) == n, "marking never asks Downloads", calls()[n:])

# ---- what the bridge refuses (and never passes on) ---------------------------------------------------------------
n = len(calls())


def bad(params, what, type_="handOver", want="badRequest"):
    r = b.call(type_, **params)
    check(r and r.get("ok") is False and r.get("error") == want, f"refused: {what}", r)


for u in ["ftp://cdn.example.org/a.iso", "javascript:alert(1)", "https://alex:pw@cdn.example.org/a.iso", "https://cdn.example.org/a b.iso",
          "https://cdn.example.org/ä.iso", "https://", "HTTPS://cdn.example.org/a.iso", "https://cdn.example.org/" + "a" * 17000, "", 42]:
    bad(item(url=u), f"url {str(u)[:40]!r}")
bad(item(finalUrl="file:///etc/passwd"), "a file: final address")
bad(item(referrer="data:,x"), "a data: referrer")
bad(item(page="blob:https://www.example.org/1"), "a blob: page")
for name in ["", ".", "..", "a/b.iso", "a\u0000b", "a\nb", "x" * 256, "é" * 128, "report‮gpj.exe", "a‏b", 7]:
    bad(item(filename=name), f"filename {str(name)[:20]!r}")
for size in [-2, 1.5, "1", 2 ** 53, None, True]:
    bad(item(size=size), f"size {size!r}")
bad(item(mime="a" * 256), "a long type")
bad(item(mime="text/html\n"), "a type with a line break")
bad(item(userAgent="x" * 1025), "a long user agent")
bad(item(userAgent="ua\u0001"), "a user agent with a control character")
for cs in ["sha256:" + "A" * 64, "sha256:" + "a" * 63, "md5:" + "a" * 32, "sha512:" + "a" * 64, "sha256:" + "g" * 64, 5]:
    bad(item(checksum=cs), f"checksum {str(cs)[:20]!r}")
bad(item(cookies={"name": "a"}), "cookies not a list")
bad(item(cookies=[COOKIE] * 201), "201 cookies")
for k, v in [("name", "a=b"), ("name", "a;b"), ("value", "a;b"), ("value", "a\r\nSet-Cookie: x"), ("value", "x" * 4097),
             ("domain", "exa mple.org"), ("domain", ""), ("path", "nopath"), ("path", "/a;b"), ("secure", "true"),
             ("expires", -1), ("expires", 1.5), ("hostOnly", None)]:
    bad(item(cookies=[dict(COOKIE, **{k: v})]), f"a cookie's {k} = {str(v)[:20]!r}")
bad(item(cookies=[{k: v for k, v in COOKIE.items() if k != "path"}]), "a cookie without a path")
bad(item(cookies=[dict(COOKIE, sameSite="lax")]), "a cookie with an unknown field")
bad(item(cookies=["session=x"]), "a cookie that isn't an object")
bad(item(extra=1), "an unknown field")
bad({"filename": "a.iso", "size": 1}, "no address")
bad({"url": "https://a.example/a.iso", "size": 1}, "no name")
bad({"url": "https://a.example/a.iso", "filename": "a.iso"}, "no size")
for d in ["", "a b", "x" * 257, 5]:
    bad({"download": d}, f"takeBack {str(d)[:20]!r}", "takeBack")
bad({}, "takeBack without an id", "takeBack")
bad({"x": 1}, "show with a field", "show")
bad({"x": 1}, "settings with a field", "settings")
bad({"url": "https://a.example/a.iso"}, "mark without a path", "mark")
for p in ["", "Downloads/a.exe", "/home/alex/", "/home/a\u0000b", "/home/a\nb", "/" + "x" * 4096, 5, None]:
    bad({"path": p}, f"mark {str(p)[:20]!r}", "mark")
bad({"path": real, "url": "file:///etc/passwd"}, "mark with a file: address", "mark")
bad({"path": real, "page": "https://alex:pw@a.example/"}, "mark with a password in the page's address", "mark")
bad({"path": real, "by": "Someone"}, "mark saying who saved it", "mark")
check(marks(real)[2] == "", "nothing refused was marked", marks(real))
bad({}, "an unknown type", "fetch", "unknownType")
check(len(calls()) == n, "nothing refused reached Downloads", calls()[n:])

b.send({"v": 2, "id": 900, "type": "hello"})
r = b.reply(900)
check(r and r.get("error") == "badVersion" and r.get("id") == 900, "another protocol version", r)
for payload, what in [(b"not json", "not JSON"), (b"[1,2]", "not an object"), (b'{"v":1,"type":"hello"}', "no id"),
                      (b'{"v":1,"id":0,"type":"hello"}', "id 0"), (b'{"v":1,"id":1.5,"type":"hello"}', "a fractional id"),
                      (b'{"v":1,"id":9007199254740992,"type":"hello"}', "an id past 2^53")]:
    b.frame(payload)
    r = b.reply(0)
    check(r and r.get("id") == 0 and r.get("error") == "badRequest", f"unreadable: {what}", r)
b.send({"v": 1, "id": 901, "type": 5})
r = b.reply(901)
check(r and r.get("error") == "badRequest", "a type that isn't a string", r)

# ---- framing: oversized, split and joined frames -----------------------------------------------------------------
big = json.dumps({"v": 1, "id": 950, "type": "handOver", **item(), "mime": "x" * (300 * 1024)}).encode()
b.frame(big)
r = b.reply(0)
check(r and r.get("id") == 0 and r.get("error") == "tooLarge", "a message over 256 KiB is skipped unread", r)
r = b.call("hello")
check(r and r.get("ok"), "and the next one is read", r)
msg = json.dumps({"v": 1, "id": 960, "type": "hello"}).encode()
whole = struct.pack("=I", len(msg)) + msg
b.raw(whole[:2])
time.sleep(0.1)
b.raw(whole[2:9])
time.sleep(0.1)
b.raw(whole[9:])
r = b.reply(960)
check(r and r.get("ok"), "a frame in pieces", r)
two = b"".join(struct.pack("=I", len(m)) + m for m in (json.dumps({"v": 1, "id": i, "type": "hello"}).encode() for i in (961, 962)))
b.raw(two)
r1, r2 = b.reply(961), b.reply(962)
check(r1 and r2 and r1.get("id") == 961 and r2.get("id") == 962, "two frames at once", (r1, r2))

# ---- busy, a repeated id, a slow Downloads --------------------------------------------------------------------------
fake(replyDelayMs=1500)
for i in range(1000, 1017):
    b.send({"v": 1, "id": i, "type": "settings"})
b.send({"v": 1, "id": 1000, "type": "settings"})
got = []
while len(got) < 18:
    m = b.read(5)
    if m is None:
        break
    if "event" not in m:
        got.append(m)
errors = {m["id"]: m.get("error") for m in got if m and not m.get("ok")}
check(errors.get(1016) == "busy", "more than 16 waiting: busy", errors)
check(sum(1 for m in got if m and m.get("ok")) == 16, "the 16 waiting are answered", [m and m.get("id") for m in got])
check(list(errors.values()).count("badRequest") == 1, "an id still being answered can't be used again", errors)
fake()

t = Bridge(extra_env={"ZIRAH_DOWNLOADS_TEST_TIMEOUT_MS": "1000"})
fake(replyDelayMs=4000)
t0 = time.time()
r = t.call("settings", timeout=10)
check(r and r.get("ok") is False and r.get("error") == "unavailable", "Downloads doesn't answer in time: unavailable", r)
check(time.time() - t0 < 3, "after the bridge's own timeout", time.time() - t0)
fake()
time.sleep(3.2)   # the late answer arrives and is dropped
r = t.call("hello")
check(r and r.get("ok") and t.stderr() == b"", "the late answer changes nothing", r)
t.close()

# ---- Downloads slower to start than one call: waited for, then asked again ------------------------------------------
def stop_downloads():
    m = re.search(r"uint32 (\d+)", bus("GetConnectionUnixProcessID", "string:org.zirah.Downloads"))
    if m:
        os.kill(int(m.group(1)), signal.SIGTERM)
    end = time.time() + 5
    while downloads_running() and time.time() < end:
        time.sleep(0.1)


stop_downloads()
check(not downloads_running(), "Downloads stopped, to start slowly")
fake(startDelayMs=2500, status="accepted", download="dl-slow")
s = Bridge(extra_env={"ZIRAH_DOWNLOADS_TEST_TIMEOUT_MS": "1000", "ZIRAH_DOWNLOADS_TEST_WAIT_MS": "8000"})
n = len(calls())
t0 = time.time()
r = s.call("handOver", timeout=15, **item())
took = time.time() - t0
check(r and r.get("ok") and r.get("status") == "accepted" and r.get("download") == "dl-slow",
      "a start slower than one call's wait: Downloads is waited for and asked again", r)
check(took >= 2.4, "it waited while Downloads started", took)
c = [x for x in calls()[n:] if x["method"] == "HandOver"]
late = [x["args"]["deadline"]["value"] for x in c]
check(len(c) >= 1 and late[-1] > (t0 + 2.4) * 1000, "the call made again has a new deadline", late)
check(len(c) < 2 or late[0] < (t0 + 2.4) * 1000, "one sent while it started is past its deadline (Downloads declines it)", late)
s.close()
stop_downloads()
fake(startDelayMs=6000)
s = Bridge(extra_env={"ZIRAH_DOWNLOADS_TEST_TIMEOUT_MS": "1000", "ZIRAH_DOWNLOADS_TEST_WAIT_MS": "3000"})
t0 = time.time()
r = s.call("settings", timeout=15)
check(r and r.get("ok") is False and r.get("error") == "unavailable" and time.time() - t0 < 5,
      "still not there when the wait is over: unavailable", (r, time.time() - t0))
s.close()
fake()

# ---- the theme --------------------------------------------------------------------------------------------------------
with open(os.path.join(home, ".config", "zirah", "shell.json"), "w") as f:
    json.dump({"theme": "Glass", "textSize": "Large", "uiFont": "x'; }"}, f)
m = None
end = time.time() + 5
while time.time() < end and not b.events:
    m = b.read(0.5)
    if m and "event" in m:
        b.events.append(m)
ev = b.events[-1] if b.events else None
check(ev and ev.get("event") == "theme" and ev["look"]["theme"] == "Glass" and ev["look"]["textSize"] == "Large", "a theme change is sent", ev)
check(ev and ev["look"]["uiFont"] == "", "a font name that could break CSS is dropped", ev)
r = b.call("hello")
check(r and r.get("look", {}).get("theme") == "Glass", "hello has the new theme", r)

# ---- Downloads not installed ----------------------------------------------------------------------------------------
out = bus("GetConnectionUnixProcessID", "string:org.zirah.Downloads")
fake_pid = int(out.split()[-1]) if "uint32" in out else 0
os.remove(service_file)
bus("ReloadConfig")
if fake_pid:
    os.kill(fake_pid, signal.SIGTERM)
for _ in range(50):
    if not downloads_running():
        break
    time.sleep(0.1)
t0 = time.time()
r = b.call("settings")
check(r and r.get("ok") is False and r.get("error") == "unavailable" and time.time() - t0 < 2, "no Downloads on the bus: unavailable, at once", r)
r = b.call("show")
check(r and r.get("error") == "unavailable", "show without Downloads", r)

# ---- end of input: the bridge exits, having said nothing --------------------------------------------------------------
code = b.close()
check(code == 0, "exits when Firefox closes its input", code)
err = b.stderr()
check(err == b"", "nothing on stderr", err[:300])
check(SECRET.encode() not in err, "cookie values never logged")

# ---- who may start it -------------------------------------------------------------------------------------------------
x = Bridge(program=RELEASE)
code = x.close()
err = x.stderr().decode()
check(code == 2 and "only Firefox" in err and x.read(0.2) is None, "the installed bridge refuses to run under anything but Firefox", (code, err))
with open(RELEASE, "rb") as f:
    check(b"ZIRAH_DOWNLOADS_TEST" not in f.read(), "the installed bridge has no test hooks")
x = Bridge(extra_env={"ZIRAH_DOWNLOADS_TEST_PARENT": "/usr/lib/firefox-esr/firefox-esr"})
code = x.close()
check(code == 2 and "only Firefox" in x.stderr().decode(), "the test bridge too, when its parent isn't the one it's told", code)
x = Bridge(addon="evil@example")
code = x.close()
check(code == 2 and x.read(0.2) is None, "another add-on's id", code)
master, slave = pty.openpty()
r = subprocess.run([BRIDGE, MANIFEST, ADDON], stdin=slave, stdout=slave, stderr=subprocess.PIPE, env=env, timeout=5)
os.close(slave)
os.close(master)
check(r.returncode == 2 and b"isn't run by hand" in r.stderr, "on a terminal: a note, no protocol", r.stderr)

daemon.terminate()
daemon.wait(5)
shutil.rmtree(tmp, ignore_errors=True)
print(f"{checks - failures}/{checks} checks passed")
sys.exit(1 if failures else 0)
