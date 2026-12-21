#!/usr/bin/env python3
"""Zirah's browser socket end to end, with bwrap sandboxes playing the browsers.

    dbus-run-session -- python3 host_test.py BUILD_DIR    (run-host-tests.sh builds what it needs first)

BUILD_DIR is configured with ZIRAH_KEYRING_TEST_HOOKS=ON (the keyring's
prompt is played by zirah-keyring-tests) and has the browser helpers, both
bridges, the keyring and the stand-in Downloads built. Only made-up data.

The harness plays three parts:
  - systemd: it listens on $XDG_RUNTIME_DIR/zirah-bridges/browser.sock and
    starts the test build of zirah-browser-host for each connection, with
    the connection as stdin and stdout (as zirah-browser-helpers.socket,
    Accept=yes);
  - the browser: zirah-browser-shim runs in a bwrap sandbox with its own
    /.flatpak-info (as Flatpak gives Chrome one), the socket's folder bound in
    read-only (as `flatpak override --filesystem=xdg-run/zirah-bridges:ro`),
    and the harness speaks native messaging's framing on its stdin and stdout;
  - Flatpak's exports: .desktop files naming the browsers, which the keyring
    names prompts by.
Exits non-zero on any failure.
"""
import atexit
import hashlib
import json
import os
import select
import shutil
import socket
import stat
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

BUILD = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
HERE = os.path.join(BUILD, "browser-helpers")
HOST = os.path.join(HERE, "zirah-browser-host-test")
SHIM = os.path.join(HERE, "zirah-browser-shim")
SCRIPT = os.path.join(HERE, "generated", "zirah-browser-helpers")
PW_BRIDGE = os.path.join(BUILD, "passwords-firefox", "zirah-passwords-bridge")
DL_BRIDGE = os.path.join(BUILD, "downloads-firefox", "zirah-downloads-bridge-test")
FAKE_DL = os.path.join(BUILD, "downloads-firefox", "zirah-downloads-fake")
DAEMON = os.path.join(BUILD, "keyring", "zirah-keyring")
PROMPT = os.path.join(BUILD, "keyring", "zirah-keyring-tests")
PW_ID = open(os.path.join(HERE, "passwords.id")).read().strip()
DL_ID = open(os.path.join(HERE, "downloads.id")).read().strip()
LOGIN_PW = "login-pw-Alex"
GRACE = 3
SITE = "https://fieldnote.example"

checks = failures = 0


def check(cond, what, detail=""):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print(f"FAIL {what}" + (f"\n     {detail}" if detail else ""), flush=True)
    return cond


# ---- the test home ------------------------------------------------------------------------------------------
tmp = tempfile.mkdtemp(prefix="bhfx-")
os.chmod(tmp, 0o755)
home, run = os.path.join(tmp, "home"), os.path.join(tmp, "run")
exports = os.path.join(home, ".local", "share", "flatpak", "exports", "share", "applications")
os.makedirs(os.path.join(home, ".config", "zirah"))
os.makedirs(exports)
os.makedirs(run, mode=0o700)
for app, name in [("com.google.Chrome", "Google Chrome"), ("com.brave.Browser", "Brave"), ("org.example.Notes", "Notes")]:
    with open(os.path.join(exports, app + ".desktop"), "w") as f:
        f.write(f"[Desktop Entry]\nType=Application\nName={name}\nExec=/usr/bin/flatpak run {app}\nX-Flatpak={app}\n")
answers, prompt_log = os.path.join(tmp, "answers"), os.path.join(tmp, "prompts.log")
open(answers, "w").close()
open(prompt_log, "w").close()

env = dict(os.environ, HOME=home, XDG_RUNTIME_DIR=run, XDG_CONFIG_HOME=os.path.join(home, ".config"),
           XDG_DATA_HOME=os.path.join(home, ".local", "share"),
           ZIRAH_KEYRING_TEST="1", ZIRAH_KEYRING_KDF="fast", ZIRAH_KEYRING_GRACE_SECONDS=str(GRACE),
           ZIRAH_KEYRING_PROMPTER=PROMPT, ZIRAH_TEST_ANSWERS=answers, ZIRAH_TEST_PROMPT_LOG=prompt_log,
           # the build folder's Passwords bridge may speak for a browser (the installed one's path otherwise)
           ZIRAH_KEYRING_TEST_SPEAKER=os.path.realpath(PW_BRIDGE),
           ZIRAH_BROWSER_TEST_PASSWORDS_BRIDGE=os.path.realpath(PW_BRIDGE),
           ZIRAH_BROWSER_TEST_DOWNLOADS_BRIDGE=os.path.realpath(DL_BRIDGE))
env.pop("XDG_CONFIG_DIRS", None)


def answer(*lines):
    with open(answers, "w") as f:
        f.write("".join(l + "\n" for l in lines))


def prompts():
    with open(prompt_log) as f:
        return [json.loads(l) for l in f if l.strip()]


def bus_has(name):
    r = subprocess.run(["dbus-send", "--session", "--print-reply", "--dest=org.freedesktop.DBus", "/org/freedesktop/DBus",
                        "org.freedesktop.DBus.NameHasOwner", f"string:{name}"], capture_output=True, text=True)
    return "boolean true" in r.stdout


# ---- 1. the signed extensions -------------------------------------------------------------------------------
def varint(b, i):
    v = shift = 0
    while True:
        c = b[i]
        i += 1
        v |= (c & 0x7F) << shift
        shift += 7
        if c < 0x80:
            return v, i


def fields(b):
    out, i = [], 0
    while i < len(b):
        key, i = varint(b, i)
        num, kind = key >> 3, key & 7
        if kind != 2:
            raise ValueError(f"field {num}: wire type {kind}")
        n, i = varint(b, i)
        out.append((num, b[i:i + n]))
        i += n
    return out


def crx_check(name, expected_id):
    data = open(os.path.join(HERE, f"zirah-{name}.crx"), "rb").read()
    check(data[:4] == b"Cr24" and struct.unpack("<I", data[4:8])[0] == 3, f"{name}.crx: a CRX3 file")
    hlen = struct.unpack("<I", data[8:12])[0]
    header, archive = data[12:12 + hlen], data[12 + hlen:]
    f = fields(header)
    proofs = [v for n, v in f if n == 2]
    signed = [v for n, v in f if n == 10000]
    check(len(proofs) == 1 and len(signed) == 1, f"{name}.crx: one RSA proof and the signed data", [n for n, _ in f])
    proof = dict(fields(proofs[0]))
    key, sig = proof.get(1, b""), proof.get(2, b"")
    crx_id = dict(fields(signed[0])).get(1, b"")
    want = hashlib.sha256(key).digest()[:16]
    check(crx_id == want, f"{name}.crx: the signed id is the key's")
    text = "".join("abcdefghijklmnop"[c >> 4] + "abcdefghijklmnop"[c & 15] for c in want)
    check(text == expected_id, f"{name}.crx: the id the policies name", (text, expected_id))
    # The signature, checked by openssl (independent of zirah-pack-crx)
    work = os.path.join(tmp, f"crx-{name}")
    os.makedirs(work)
    with open(os.path.join(work, "key.der"), "wb") as w:
        w.write(key)
    with open(os.path.join(work, "sig"), "wb") as w:
        w.write(sig)
    with open(os.path.join(work, "msg"), "wb") as w:
        w.write(b"CRX3 SignedData\x00" + struct.pack("<I", len(signed[0])) + signed[0] + archive)
    r = subprocess.run(["openssl", "dgst", "-sha256", "-keyform", "DER", "-verify", os.path.join(work, "key.der"),
                        "-signature", os.path.join(work, "sig"), os.path.join(work, "msg")], capture_output=True, text=True)
    check(r.returncode == 0 and "Verified OK" in r.stdout, f"{name}.crx: openssl verifies the signature", r.stdout + r.stderr)
    with open(os.path.join(work, "x.zip"), "wb") as w:
        w.write(archive)
    z = zipfile.ZipFile(os.path.join(work, "x.zip"))
    manifest = json.loads(z.read("manifest.json"))
    check(manifest.get("manifest_version") == 3 and manifest["background"]["service_worker"] == "chrome-background.js",
          f"{name}.crx: its manifest is the MV3 one", manifest.get("manifest_version"))
    names = z.namelist()
    check(all(n in names for n in ["chrome-background.js", "background.js", "look.js", f"icons/{name}-16.png", f"icons/{name}-128.png"]),
          f"{name}.crx: its files", names)
    check(z.read(f"icons/{name}-128.png")[:8] == b"\x89PNG\r\n\x1a\n", f"{name}.crx: PNG icons")
    return manifest


crx_check("passwords", PW_ID)
dl_manifest = crx_check("downloads", DL_ID)
gen = os.path.join(HERE, "generated")
policy = json.load(open(os.path.join(gen, "etc", "policy.json")))["ExtensionSettings"]
check(set(policy) == {PW_ID, DL_ID} and all(p["installation_mode"] == "force_installed" and p["override_update_url"] is True
                                            and p["update_url"] == "file:///run/host/etc/zirah/browser-helpers/updates.xml"
                                            for p in policy.values()), "Chrome/Edge/Brave policy: both force-installed from Zirah's files only", policy)
cpolicy = json.load(open(os.path.join(gen, "chromium", "policy.json")))["ExtensionSettings"]
check(all(p["update_url"] == "file:///app/chromium/extensions/zirah/updates.xml" for p in cpolicy.values()), "Chromium policy: its extension point", cpolicy)
updates = open(os.path.join(gen, "etc", "updates.xml")).read()
check(f"appid='{DL_ID}'" in updates and f"version='{dl_manifest['version']}'" in updates
      and "codebase='file:///run/host/etc/zirah/browser-helpers/zirah-downloads.crx'" in updates, "updates.xml names the files and versions", updates)
nm = json.load(open(os.path.join(gen, "chromium", "native-messaging-hosts", "org.zirah.passwords.json")))
check(nm["path"] == "/app/chromium/extensions/zirah/zirah-browser-shim" and nm["allowed_origins"] == [f"chrome-extension://{PW_ID}/"],
      "Chromium's host manifest: the shim, Passwords' extension only", nm)
ids_h = open(os.path.join(gen, "extension-ids.h")).read()
check(PW_ID in ids_h and DL_ID in ids_h, "zirah-browser-host knows both ids")

# ---- 2. the keyring, the stand-in Downloads, the socket ------------------------------------------------------
keyring = subprocess.Popen([DAEMON, "--daemon"], env=env, stdout=subprocess.DEVNULL, stderr=open(os.path.join(tmp, "daemon.log"), "w"))
for _ in range(100):
    if bus_has("org.zirah.Keyring") and os.path.exists(os.path.join(run, "zirah-keyring", "control")):
        break
    time.sleep(0.05)
r = subprocess.run([DAEMON, "--unlock"], input=LOGIN_PW + "\n", env=dict(env, ZIRAH_KEYRING_TEST_AS_ROOT="1"), capture_output=True, text=True)
check(r.returncode == 0, "the test keyring is set up", r.stderr)

fake_config, fake_log = os.path.join(tmp, "fake.json"), os.path.join(tmp, "fake.log")
with open(fake_config, "w") as f:
    json.dump({"enabled": True, "minBytes": 20000000}, f)
open(fake_log, "w").close()
fake = subprocess.Popen([FAKE_DL, fake_config, fake_log], env=env, stdout=subprocess.DEVNULL, stderr=open(os.path.join(tmp, "fake.err"), "w"))
for _ in range(100):
    if bus_has("org.zirah.Downloads"):
        break
    time.sleep(0.05)


def stop_all():
    # Also after a failure: nothing of the test keeps running
    for p in hosts + [keyring, fake]:
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(5)
            except subprocess.TimeoutExpired:
                p.kill()


hosts = []
atexit.register(stop_all)


def fake_calls():
    with open(fake_log) as f:
        return [json.loads(l) for l in f if l.strip()]


bridges = os.path.join(run, "zirah-bridges")
os.makedirs(bridges, mode=0o700)
sock_path = os.path.join(bridges, "browser.sock")
server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
server.bind(sock_path)
os.chmod(sock_path, 0o600)
server.listen(16)
host_log = os.path.join(tmp, "host.log")


def serve():
    # systemd's Accept=yes: one zirah-browser-host per connection
    while True:
        try:
            conn, _ = server.accept()
        except OSError:
            return
        with open(host_log, "a") as err:
            hosts.append(subprocess.Popen([HOST], stdin=conn.fileno(), stdout=conn.fileno(), stderr=err, env=env, close_fds=True))
        conn.close()


threading.Thread(target=serve, daemon=True).start()


def host_lines():
    with open(host_log) as f:
        return f.read()


# ---- 3. a browser in its sandbox --------------------------------------------------------------------------------
WALLS = ["--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/bin", "/bin", "--symlink", "usr/sbin", "/sbin",
         "--proc", "/proc", "--dev", "/dev", "--ro-bind", bridges, bridges, "--ro-bind", SHIM, "/app/zirah-browser-shim",
         "--setenv", "XDG_RUNTIME_DIR", run]
if os.path.exists("/lib64"):
    WALLS += ["--symlink", "usr/lib64", "/lib64"]
sandboxes_work = subprocess.run(["bwrap", *WALLS, "--", "/usr/bin/true"], capture_output=True).returncode == 0
if not sandboxes_work:
    print("bwrap can't make a sandbox here: the browser parts are skipped", flush=True)


def info_file(app):
    path = os.path.join(tmp, f"{app}.info")
    with open(path, "w") as f:
        f.write(f"[Application]\nname={app}\nruntime=runtime/org.freedesktop.Platform/aarch64/24.08\n\n[Instance]\ninstance-id=12345\n")
    return path


class Browser:
    """One extension's native-messaging connection: the shim, started as the browser starts it."""

    def __init__(self, app, ext_id, sandboxed=True, origin=None):
        origin = origin or f"chrome-extension://{ext_id}/"
        if sandboxed:
            argv = ["bwrap", *WALLS, "--ro-bind", info_file(app), "/.flatpak-info", "--", "/app/zirah-browser-shim", origin]
        else:
            argv = [SHIM, origin]
        self.p = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  env={"PATH": "/usr/bin:/bin", "XDG_RUNTIME_DIR": run})
        self.buf = b""
        self.next = 1
        self.events = []

    def send(self, obj):
        data = json.dumps(obj).encode()
        self.p.stdin.write(struct.pack("=I", len(data)) + data)
        self.p.stdin.flush()

    def read(self, timeout=10.0):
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
                return "EOF" if not self.buf else None
            self.buf += chunk

    def call(self, type_, timeout=10.0, **params):
        rid = self.next
        self.next += 1
        try:
            self.send({"v": 1, "id": rid, "type": type_, **params})
        except BrokenPipeError:
            return None
        while True:
            m = self.read(timeout)
            if not isinstance(m, dict) or "event" not in m:
                return m
            self.events.append(m)

    def close(self):
        try:
            self.p.stdin.close()
        except BrokenPipeError:
            pass
        try:
            return self.p.wait(5)
        except subprocess.TimeoutExpired:
            self.p.kill()
            return None


def helpers(*args, extra_env=None):
    return subprocess.run(["sh", SCRIPT, *args], capture_output=True, text=True, env=dict(env, **(extra_env or {})))


if sandboxes_work:
    # ---- Passwords in Chrome -------------------------------------------------------------------------------
    chrome = Browser("com.google.Chrome", PW_ID)
    m = chrome.call("hello")
    check(m and m.get("ok") and m.get("protocol") == 1 and m["keyring"]["available"], "Chrome: Passwords' hello through the shim, the socket and the host", m)
    bridge_pid = hosts[-1].pid if hosts else 0
    try:
        exe = os.readlink(f"/proc/{bridge_pid}/exe")
        cmd = open(f"/proc/{bridge_pid}/cmdline", "rb").read().split(b"\0")
    except OSError:
        exe, cmd = "", []
    check(exe == os.path.realpath(PW_BRIDGE), "the host became Passwords' bridge (the same process)", exe)
    check(cmd[1:4] == [b"--browser", b"com.google.Chrome", f"chrome-extension://{PW_ID}/".encode()], "…told which browser and extension", cmd)
    m = chrome.call("save", origin=SITE, username="alex@example.com", password="kXu4vb-qafpe7-nymcoS", title="Fieldnote")
    check(m and m.get("ok") and m.get("result") == "created", "Chrome: save a login", m)
    alex = m.get("login") if isinstance(m, dict) else ""
    answer(f"password {LOGIN_PW}")
    m = chrome.call("fill", timeout=30, origin=SITE, login=alex)
    check(m and m.get("ok") and m.get("password") == "kXu4vb-qafpe7-nymcoS", "Chrome: fill after the re-ask", m)
    p = prompts()
    title = p[0].get("title", "") if p else ""
    check(title == "Google Chrome wants to fill your password for fieldnote.example", "the keyring names Chrome, not the bridge or the harness", title)
    detail = json.dumps(p[0], ensure_ascii=False) if p else ""
    check("through the Zirah Passwords extension" in detail and "com.google.Chrome" in detail, "…and says it came through the extension", detail)
    asked = len(prompts())
    m = chrome.call("fill", origin=SITE, login=alex)
    check(m and m.get("ok") and len(prompts()) == asked, "Chrome: within its five minutes, no prompt", m)

    # Another browser has five minutes of its own
    brave = Browser("com.brave.Browser", PW_ID)
    answer(f"password {LOGIN_PW}")
    m = brave.call("fill", timeout=30, origin=SITE, login=alex)
    p = prompts()[asked:]
    check(m and m.get("ok") and p and p[0].get("title") == "Brave wants to fill your password for fieldnote.example",
          "Brave: asked again, by its own name", [m, p[:1]])
    brave.close()

    # ---- Downloads in Chrome -------------------------------------------------------------------------------
    dl = Browser("com.google.Chrome", DL_ID)
    m = dl.call("hello")
    check(m and m.get("ok"), "Chrome: Downloads' hello", m)
    m = dl.call("handOver", url="https://cdn.example.org/files/nu.iso", filename="nu.iso", size=900000000, cookies=[])
    check(m and m.get("ok") and m.get("status") == "accepted", "Chrome: a hand-over", m)
    calls = fake_calls()
    i = next((k for k, c in enumerate(calls) if c["method"] == "HandOver"), -1)
    check(i > 0 and calls[i - 1]["method"] == "SpeakFor" and calls[i - 1]["args"].get("browser") == "com.google.Chrome",
          "Downloads is told which browser, just before the hand-over (and reads it from the sandbox itself)", calls)
    check(i >= 0 and calls[i]["exe"] == os.path.realpath(DL_BRIDGE), "the hand-over comes from the bridge's own program", calls[i] if i >= 0 else calls)
    # A download the browser kept says where it came from, and who saved it
    kept = os.path.join(home, "Downloads", "Setup.exe")
    os.makedirs(os.path.dirname(kept), exist_ok=True)
    with open(kept, "wb") as f:
        f.write(b"MZ")
    m = dl.call("mark", path=kept, url="https://tinytasks.example/Setup.exe")
    check(m and m.get("marked") is True and os.getxattr(kept, "user.zirah.saved-by") == b"Google Chrome"
          and os.getxattr(kept, "user.xdg.origin.url") == b"https://tinytasks.example/Setup.exe", "Chrome: a finished download is marked, by its name", m)
    dl.close()

    # ---- turned off for this browser ---------------------------------------------------------------------
    r = helpers("disable", "com.google.Chrome", "passwords")
    check(r.returncode == 0, "zirah-browser-helpers disable", r.stderr)
    time.sleep(0.3)
    check(chrome.read(5) == "EOF", "disable stops the running bridge for that browser")
    off = Browser("com.google.Chrome", PW_ID)
    m1 = off.read(5)
    m2 = off.read(2)
    check(m1 == {"v": 1, "event": "off"} and m2 == "EOF", "off: one message, then the connection ends", [m1, m2])
    off.close()
    dl2 = Browser("com.google.Chrome", DL_ID)
    m = dl2.call("hello")
    check(m and m.get("ok"), "off for Passwords only: Downloads still works in Chrome", m)
    dl2.close()
    other = Browser("com.brave.Browser", PW_ID)
    m = other.call("hello")
    check(m and m.get("ok"), "off in Chrome only: Passwords still works in Brave", m)
    other.close()
    r = helpers("enable", "com.google.Chrome", "passwords")
    again = Browser("com.google.Chrome", PW_ID)
    m = again.call("hello")
    check(r.returncode == 0 and m and m.get("ok"), "enable: Passwords works in Chrome again", m)
    again.close()
    chrome.close()

    # ---- what's refused ----------------------------------------------------------------------------------
    def refused(browser, why, what):
        before = host_lines()
        m = browser.read(5)
        browser.close()
        for _ in range(20):
            if why in host_lines()[len(before):]:
                break
            time.sleep(0.1)
        check(m == "EOF" and why in host_lines()[len(before):], what, [m, host_lines()[len(before):]])

    refused(Browser("org.example.Notes", PW_ID), "not one of the browsers", "another Store app is refused")
    refused(Browser("com.google.Chrome", PW_ID, sandboxed=False), "not a Flatpak app", "a program outside any sandbox is refused")
    refused(Browser("com.google.Chrome", "a" * 32), "not one of Zirah's extensions", "another extension is refused")
    # A greeting that isn't the shim's, from inside the sandbox
    py = subprocess.run(["bwrap", *WALLS, "--ro-bind", info_file("com.google.Chrome"), "/.flatpak-info", "--", "/usr/bin/python3", "-I", "-c",
                           "import socket,sys; s=socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall(b'hello there\\n');"
                           "print(repr(s.recv(100)))", sock_path], capture_output=True, text=True, timeout=20)
    time.sleep(0.3)
    check(py.stdout.strip() == "b''" and "no greeting from the shim" in host_lines(), "a greeting that isn't the shim's is refused", [py.stdout, py.stderr])
    # The shim itself: only an extension's origin, nothing to a terminal
    count = len(hosts)
    r = subprocess.run([SHIM, "https://evil.example/"], capture_output=True, timeout=5, env={"XDG_RUNTIME_DIR": run})
    check(r.returncode == 2 and len(hosts) == count, "the shim refuses anything but an extension's origin, without connecting", r.returncode)

    # ---- the bridge can't name a browser it isn't connected to ------------------------------------------------
    a, b = socket.socketpair()
    lone = subprocess.Popen([PW_BRIDGE, "--browser", "com.google.Chrome", f"chrome-extension://{PW_ID}/"], stdin=a.fileno(), stdout=a.fileno(),
                            stderr=subprocess.DEVNULL, env=env)
    a.close()

    def lone_call(obj):
        data = json.dumps(obj).encode()
        b.sendall(struct.pack("=I", len(data)) + data)
        buf = b""
        b.settimeout(30)
        while len(buf) < 4 or len(buf) < 4 + struct.unpack("=I", buf[:4])[0]:
            chunk = b.recv(65536)
            if not chunk:
                return None
            buf += chunk
        return json.loads(buf[4:4 + struct.unpack("=I", buf[:4])[0]])

    time.sleep(GRACE + 0.5)
    asked = len(prompts())
    answer("cancel")
    m = lone_call({"v": 1, "id": 1, "type": "fill", "origin": SITE, "login": alex})
    p = prompts()[asked:]
    check(m and m.get("ok") is False and "password" not in m, "a bridge whose far end isn't a browser fills nothing", m)
    check(all("Google Chrome" not in json.dumps(x, ensure_ascii=False) for x in p), "…and isn't named as Chrome", p)
    check(not p or p[0].get("title", "").startswith("An unknown program"), "…it's an unknown program", p[:1])
    b.close()
    lone.wait(5)

# ---- 4. zirah-browser-helpers -----------------------------------------------------------------------------
root = os.path.join(tmp, "root")
stubs = os.path.join(tmp, "stubs")
os.makedirs(stubs)
stub_log = os.path.join(tmp, "stubs.log")
for name in ["flatpak", "systemctl", "pkill"]:
    with open(os.path.join(stubs, name), "w") as f:
        f.write(f"#!/bin/sh\necho \"{name} $*\" >> {stub_log}\n")
        if name == "flatpak":
            # as Flatpak keeps a --user override
            f.write('id=$(eval echo \\${$#}); d="${XDG_DATA_HOME:-$HOME/.local/share}/flatpak/overrides"; mkdir -p "$d"; '
                    'printf "[Context]\\nfilesystems=xdg-run/zirah-bridges:ro;\\n" > "$d/$id"\n')
    os.chmod(os.path.join(stubs, name), 0o755)
senv = {"PATH": stubs + ":/usr/bin:/bin", "ZIRAH_BROWSER_HELPERS_TEST_ROOT": root,
        "HOME": os.path.join(tmp, "home2"), "XDG_CONFIG_HOME": "", "XDG_DATA_HOME": ""}
os.makedirs(senv["HOME"])
senv = {k: v for k, v in senv.items() if v != ""}


def sh(*args):
    return subprocess.run(["sh", SCRIPT, *args], capture_output=True, text=True, env=senv)


def stubbed():
    return open(stub_log).read().splitlines() if os.path.exists(stub_log) else []


r = sh("status", "com.google.Chrome")
check(r.returncode == 0 and json.loads(r.stdout) == {"passwords": True, "downloads": True, "available": False}, "status: not installed, not available", r.stdout + r.stderr)
r = sh("status", "org.mozilla.firefox")
check(r.returncode == 2, "status: a browser the helpers aren't for", r.returncode)
r = sh("setup", "com.google.Chrome")
check(r.returncode == 0 and "doesn't have the helpers' files" in r.stderr and not stubbed(), "setup without the image's files: nothing done", r.stderr)
etc = os.path.join(root, "etc", "zirah", "browser-helpers")
os.makedirs(etc)
shutil.copy(SHIM, etc)
shutil.copy(os.path.join(gen, "etc", "updates.xml"), etc)
os.makedirs(os.path.join(root, "var", "lib", "flatpak", "app", "com.google.Chrome", "current"))
os.makedirs(os.path.join(senv["HOME"], ".var", "app", "com.google.Chrome", "data", "zirah-sites", "gmail"))
r = sh("status", "com.google.Chrome")
check(json.loads(r.stdout or "{}") == {"passwords": True, "downloads": True, "available": True}, "status: installed and available", r.stdout + r.stderr)
r = sh("setup", "com.google.Chrome")
check(r.returncode == 0, "setup", r.stderr)
app = os.path.join(senv["HOME"], ".var", "app", "com.google.Chrome")
for where in ["config/google-chrome", "data/zirah-sites/gmail"]:
    for helper, ext in [("passwords", PW_ID), ("downloads", DL_ID)]:
        try:
            nm = json.load(open(os.path.join(app, where, "NativeMessagingHosts", f"org.zirah.{helper}.json")))
        except (OSError, ValueError) as e:
            nm = {"error": str(e)}
        check(nm.get("name") == f"org.zirah.{helper}" and nm.get("type") == "stdio"
              and nm.get("path") == "/run/host/etc/zirah/browser-helpers/zirah-browser-shim"
              and nm.get("allowed_origins") == [f"chrome-extension://{ext}/"], f"setup: {helper}'s host manifest in {where}", nm)
check("flatpak override --user --filesystem=xdg-run/zirah-bridges:ro com.google.Chrome" in stubbed(), "setup: the socket's folder, read-only, and nothing else", stubbed())
check(not any("talk-name" in l or "org.freedesktop.Flatpak" in l or "--socket" in l for l in stubbed()), "setup: no bus names, no host commands", stubbed())
settings = open(os.path.join(senv["HOME"], ".config", "zirah", "browser-helpers", "com.google.Chrome")).read()
check("passwords=on" in settings and "downloads=on" in settings, "setup: both on", settings)
before = stubbed()
r = sh("setup", "com.google.Chrome")
check(r.returncode == 0 and [l for l in stubbed()[len(before):] if l.startswith("flatpak")] == [], "setup again: the override isn't written twice", stubbed()[len(before):])
r = sh("disable", "com.google.Chrome", "downloads")
st = json.loads(sh("status", "com.google.Chrome").stdout or "{}")
check(r.returncode == 0 and st.get("downloads") is False and st.get("passwords") is True, "disable downloads", st)
check(any(l.startswith("pkill") and "zirah-downloads-bridge --browser com\\.google\\.Chrome " in l for l in stubbed()), "disable stops that browser's bridge", stubbed())
r = sh("setup", "com.google.Chrome")
st = json.loads(sh("status", "com.google.Chrome").stdout or "{}")
check(st.get("downloads") is False, "setup at the next login keeps the person's off", st)
r = sh("enable", "com.google.Chrome", "downloads")
st = json.loads(sh("status", "com.google.Chrome").stdout or "{}")
check(st.get("downloads") is True, "enable downloads", st)
r = sh("enable", "com.google.Chrome", "history")
check(r.returncode == 2, "enable: only the two helpers", r.returncode)
# Chromium: its own place for the shim, its extension point linked in /var/lib/flatpak/extension
chromium_dir = os.path.join(root, "usr", "share", "zirah", "browser-helpers", "chromium")
os.makedirs(os.path.join(chromium_dir, "policies", "managed"))
shutil.copy(SHIM, chromium_dir)
shutil.copy(os.path.join(gen, "chromium", "policy.json"), os.path.join(chromium_dir, "policies", "managed", "zirah-helpers.json"))
os.makedirs(os.path.join(root, "var", "lib", "flatpak", "app", "org.chromium.Chromium", "current"))
r = sh("status", "org.chromium.Chromium")
check(json.loads(r.stdout or "{}").get("available") is False, "Chromium: not available without its extension point's link", r.stdout)
link = os.path.join(root, "var", "lib", "flatpak", "extension", "org.chromium.Chromium.Extension.zirah", os.uname().machine)
os.makedirs(link)
os.symlink(chromium_dir, os.path.join(link, "1"))
r = sh("status", "org.chromium.Chromium")
check(json.loads(r.stdout or "{}").get("available") is True, "Chromium: available with it", r.stdout + r.stderr)
sh("setup", "org.chromium.Chromium")
try:
    nm = json.load(open(os.path.join(senv["HOME"], ".var", "app", "org.chromium.Chromium", "config", "chromium", "NativeMessagingHosts", "org.zirah.passwords.json")))
except (OSError, ValueError) as e:
    nm = {"error": str(e)}
check(nm.get("path") == "/app/chromium/extensions/zirah/zirah-browser-shim", "Chromium: the shim from its extension point", nm)

# ---- done ------------------------------------------------------------------------------------------------
server.close()
stop_all()
shutil.rmtree(tmp, ignore_errors=True)
print(f"{checks} checks, {failures} failed", flush=True)
sys.exit(1 if failures else 0)
