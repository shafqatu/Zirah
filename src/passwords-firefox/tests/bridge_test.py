#!/usr/bin/env python3
"""The bridge against the real keyring daemon, speaking Firefox's framing.

    dbus-run-session -- python3 bridge_test.py BUILD_DIR

BUILD_DIR is a build with ferrix-passwords-bridge, ferrix-keyring and
ferrix-keyring-tests (which plays the keyring's prompt: it answers from a file
and logs every card it was shown). Only made-up data. Exits non-zero on any
failure.

The harness stands in for Firefox: the bridge is its child, and a .desktop
file in the test HOME names the harness's interpreter "Firefox", so the
keyring's prompt should say "Firefox wants to fill your password for …".
"""
import base64
import hashlib
import json
import os
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time

BUILD = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
BRIDGE = os.path.join(BUILD, "passwords-firefox", "ferrix-passwords-bridge")
DAEMON = os.path.join(BUILD, "keyring", "ferrix-keyring")
PROMPT = os.path.join(BUILD, "keyring", "ferrix-keyring-tests")
ADDON = "passwords@ferrix"
LOGIN_PW = "login-pw-Alex"
GRACE = 3

checks = failures = 0


def check(cond, what, detail=""):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print(f"FAIL {what}" + (f"\n     {detail}" if detail else ""), flush=True)
    return cond


# ---- the test home, the daemon and its stand-in prompt -------------------------------------------------
tmp = tempfile.mkdtemp(prefix="pwfx-")
home, run = os.path.join(tmp, "home"), os.path.join(tmp, "run")
os.makedirs(os.path.join(home, ".config", "ferrix"))
os.makedirs(os.path.join(home, ".local", "share", "applications"))
os.makedirs(run, mode=0o700)
answers, prompt_log = os.path.join(tmp, "answers"), os.path.join(tmp, "prompts.log")
open(answers, "w").close()
open(prompt_log, "w").close()
# "Firefox" is whatever started the bridge: this interpreter.
with open(os.path.join(home, ".local", "share", "applications", "firefox-test.desktop"), "w") as f:
    f.write(f"[Desktop Entry]\nType=Application\nName=Firefox\nExec={os.path.realpath(sys.executable)} %u\n")

env = dict(os.environ, HOME=home, XDG_RUNTIME_DIR=run, XDG_CONFIG_HOME=os.path.join(home, ".config"),
           XDG_DATA_HOME=os.path.join(home, ".local", "share"),
           FERRIX_KEYRING_TEST="1", FERRIX_KEYRING_KDF="fast", FERRIX_KEYRING_GRACE_SECONDS=str(GRACE),
           FERRIX_KEYRING_PROMPTER=PROMPT, FERRIX_TEST_ANSWERS=answers, FERRIX_TEST_PROMPT_LOG=prompt_log)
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


daemon = subprocess.Popen([DAEMON, "--daemon"], env=env, stderr=open(os.path.join(tmp, "daemon.log"), "w"))
for _ in range(100):
    if bus_has("org.ferrix.Keyring") and os.path.exists(os.path.join(run, "ferrix-keyring", "control")):
        break
    time.sleep(0.05)
# First login: the keyring is created with the login password (as PAM's hand-off would).
r = subprocess.run([DAEMON, "--unlock"], input=LOGIN_PW + "\n", env=dict(env, FERRIX_KEYRING_TEST_AS_ROOT="1"), capture_output=True, text=True)
check(r.returncode == 0, "the test keyring is set up", r.stderr)


def cli(*args):
    return subprocess.run([DAEMON, *args], env=env, capture_output=True, text=True)


# ---- a bridge, as Firefox starts it ----------------------------------------------------------------------
class Bridge:
    def __init__(self, addon=ADDON):
        self.err = tempfile.TemporaryFile()
        self.p = subprocess.Popen([BRIDGE, "/usr/lib/mozilla/native-messaging-hosts/org.ferrix.passwords.json", addon],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err, env=env)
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
                if m is not None and m.get("id") != rid:
                    raise AssertionError(f"reply for {m.get('id')} while waiting for {rid}: {m}")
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
        except BrokenPipeError:
            pass
        try:
            return self.p.wait(5)
        except subprocess.TimeoutExpired:
            self.p.kill()
            return None


SITE = "https://fieldnote.example"
b = Bridge()

# ---- the process: dumpable, no core files, a child of "Firefox" --------------------------------------------
pid = b.p.pid
time.sleep(0.2)
check(os.readlink(f"/proc/{pid}/exe").endswith("ferrix-passwords-bridge"), "the keyring can read the bridge's /proc/PID/exe (dumpable)")
with open(f"/proc/{pid}/limits") as f:
    core = [l for l in f if l.startswith("Max core file size")]
check(core and core[0].split()[4] == "0", "no core files", core)

# ---- hello and the theme ---------------------------------------------------------------------------------
m = b.call("hello")
check(m and m["ok"] and m["protocol"] == 1 and m["keyring"]["available"] and m["keyring"]["unlocked"], "hello", m)
check(m and m["look"]["theme"] == "Frosted", "no shell.json: Frosted", m)
with open(os.path.join(home, ".config", "ferrix", "shell.json"), "w") as f:
    json.dump({"theme": "Glass", "accent": "#123abc", "uiFont": "Inter'; color:red", "textSize": "Large", "reduceMotion": True}, f)
ev = None
for _ in range(30):
    ev = b.read(0.2)
    if ev:
        break
check(ev and ev.get("event") == "theme" and ev["look"]["theme"] == "Glass", "a theme change is pushed", ev)
check(ev and ev["look"]["accent"] == "#123ABC" and ev["look"]["uiFont"] == "" and ev["look"]["textSize"] == "Large"
      and ev["look"]["reduceMotion"] is True, "theme values are checked (a font name with a quote is dropped)", ev)
m = b.call("theme")
check(m and m["look"]["theme"] == "Glass", "theme", m)
with open(os.path.join(home, ".config", "ferrix", "shell.json"), "w") as f:
    json.dump({"theme": "Comic Sans"}, f)
time.sleep(0.6)
m = b.call("theme")
check(m and m["look"]["theme"] == "Frosted", "an unknown theme falls back to Frosted", m)
b.events.clear()

# ---- saving, then logins ---------------------------------------------------------------------------------
m = b.call("logins", origin=SITE)
check(m and m["ok"] and m["logins"] == [], "no logins yet", m)
m = b.call("checkSave", origin=SITE, username="alex@example.com", password="kXu4vb-qafpe7-nymcoS")
check(m and m["state"] == "new" and "login" not in m, "checkSave: new", m)
m = b.call("update", origin=SITE, username="alex@example.com", password="kXu4vb-qafpe7-nymcoS")
check(m and not m["ok"] and m["error"] == "stale", "update refuses to make a new login", m)
m = b.call("save", origin=SITE, username="alex@example.com", password="kXu4vb-qafpe7-nymcoS", title="Fieldnote Roastery")
check(m and m["ok"] and m["result"] == "created" and m["login"], "save: created", m)
alex = m["login"] if m else ""
check(prompts() == [], "saving a new login shows no prompt", prompts())
m = b.call("save", origin=SITE, username="orders@example.com", password="shop-Password-9")
check(m and m["result"] == "created", "second login", m)
orders = m["login"] if m else ""
m = b.call("save", origin=SITE, username="alex@example.com", password="kXu4vb-qafpe7-nymcoS")
check(m and m["result"] == "unchanged" and m["login"] == alex, "saving the same again: unchanged", m)
m = b.call("checkSave", origin=SITE, username="alex@example.com", password="kXu4vb-qafpe7-nymcoS")
check(m and m["state"] == "same" and m["login"] == alex, "checkSave: same", m)

m = b.call("logins", origin=SITE)
names = sorted(l["username"] for l in m["logins"]) if m else []
check(names == ["alex@example.com", "orders@example.com"], "logins for the site (no passwords)", m)
check(m and all("password" not in l for l in m["logins"]), "logins carry no passwords", m)
check(m and all(set(l) == {"id", "username", "title", "site", "match", "lastUsed"} for l in m["logins"]), "login fields", m)
m = b.call("logins", origin="https://shop.fieldnote.example:8443")
check(m and len(m["logins"]) == 2 and all(l["match"] == "subdomain" for l in m["logins"]), "a subdomain sees the site's logins", m)
for other in ["https://fieldnote.example.evil.example", "https://evil.example", "https://fieldnote.examples"]:
    m = b.call("logins", origin=other)
    check(m and m["logins"] == [], f"no logins for {other}", m)

# ---- fill: the re-ask, the grace, one prompt for two fills --------------------------------------------------
answer("password wrong-pw", f"password {LOGIN_PW}")
m = b.call("fill", timeout=30, origin=SITE, login=alex)
check(m and m["ok"] and m["username"] == "alex@example.com" and m["password"] == "kXu4vb-qafpe7-nymcoS", "fill after the re-ask", m)
p = prompts()
check(len(p) >= 1 and p[0].get("kind") == "reask", "the keyring asked again", p)
title = p[0].get("title", "") if p else ""
check(title == "Firefox wants to fill your password for fieldnote.example", "the prompt names Firefox (the bridge's parent) and the site", title)
check(any("isn’t the password" in (x.get("error") or "") for x in p), "a wrong login password is refused", p)
detail = json.dumps(p[0]) if p else ""
check("ferrix-passwords-bridge" in detail, "the prompt says the bridge asked", detail)
asked = len(prompts())
m = b.call("fill", origin=SITE, login=orders)
check(m and m["password"] == "shop-Password-9" and len(prompts()) == asked, "within the grace: no prompt", m)
m = b.call("logins", origin=SITE)
check(m and all(l["lastUsed"] > 0 for l in m["logins"]), "filling marks the logins used", m)

time.sleep(GRACE + 0.5)
answer(f"password {LOGIN_PW}")
asked = len(prompts())
b.send({"v": 1, "id": 900, "type": "fill", "origin": SITE, "login": alex})
b.send({"v": 1, "id": 901, "type": "fill", "origin": SITE, "login": orders})
got = {}
for _ in range(2):
    r1 = b.read(30)
    if r1:
        got[r1["id"]] = r1
check(got.get(900, {}).get("ok") and got.get(901, {}).get("ok"), "two fills at once both work", got)
check(len(prompts()) == asked + 1, "two fills at once: one prompt", prompts()[asked:])

time.sleep(GRACE + 0.5)
answer("cancel")
m = b.call("fill", timeout=30, origin=SITE, login=alex)
check(m and not m["ok"] and m["error"] == "cancelled" and "password" not in m, "a cancelled prompt fills nothing", m)

# ---- fill only for the login's own site -------------------------------------------------------------------
for other in ["https://evil.example", "https://fieldnote.example.evil.example"]:
    m = b.call("fill", origin=other, login=alex)
    check(m and not m["ok"] and m["error"] == "notForSite" and "password" not in m, f"no fill of fieldnote's login on {other}", m)
m = b.call("fill", origin=SITE, login="doesNotExist")
check(m and m["error"] == "notForSite", "an unknown login", m)
m = b.call("markUsed", origin="https://evil.example", login=alex)
check(m and m["error"] == "notForSite", "markUsed only for the site", m)
m = b.call("markUsed", origin=SITE, login=alex)
check(m and m["ok"], "markUsed", m)

# ---- update (re-ask), never ---------------------------------------------------------------------------------
time.sleep(GRACE + 0.5)
m = b.call("checkSave", origin=SITE, username="alex@example.com", password="new-Password-2")
check(m and m["state"] == "update" and m["login"] == alex, "checkSave: update", m)
m = b.call("save", origin=SITE, username="alex@example.com", password="new-Password-2")
check(m and m["error"] == "stale", "save refuses to replace a password", m)
answer(f"password {LOGIN_PW}")
asked = len(prompts())
m = b.call("update", timeout=30, origin=SITE, username="alex@example.com", password="new-Password-2")
check(m and m["ok"] and m["result"] == "updated" and m["login"] == alex, "update after the re-ask", m)
p = prompts()[asked:]
check(p and "wants to update your password for fieldnote.example" in p[0].get("title", ""), "the update prompt", p)
m = b.call("fill", origin=SITE, login=alex)
check(m and m["password"] == "new-Password-2", "the new password fills", m)

m = b.call("neverSave", origin="https://forum.example")
check(m and m["ok"], "neverSave", m)
m = b.call("checkSave", origin="https://www.forum.example", username="alex", password="whatever-1")
check(m and m["state"] == "never", "never for this site (and www.)", m)

# ---- generate ----------------------------------------------------------------------------------------------
m = b.call("generate")
check(m and re.fullmatch(r"[a-zA-Z0-9]{6}-[a-zA-Z0-9]{6}-[a-zA-Z0-9]{6}", m.get("password", "")), "a strong password", m)
m2 = b.call("generate")
check(m2 and m2["password"] != m["password"], "a new one each time")
m = b.call("generate", maxLength=12)
check(m and len(m.get("password", "")) == 12 and m["password"].isalnum(), "a field's maxlength is kept", m)

# ---- the Passwords app isn't in this test system ----------------------------------------------------------
m = b.call("openPasswords")
check(m and (m["ok"] or m["error"] == "unavailable"), "openPasswords", m)

# ---- a locked keyring: logins say so, unlock goes through the keyring's prompt ---------------------------
cli("--lock")
time.sleep(0.3)
m = b.call("logins", origin=SITE)
check(m and not m["ok"] and m["error"] == "locked", "locked keyring: logins say locked", m)
answer(f"password {LOGIN_PW}")
asked = len(prompts())
m = b.call("unlock", timeout=30)
check(m and m["ok"] and m["allowed"] is True, "unlock through the prompt", m)
check(len(prompts()) > asked and prompts()[asked].get("kind") == "unlock", "the Unlock prompt", prompts()[asked:])
m = b.call("logins", origin=SITE)
check(m and m["ok"] and len(m["logins"]) == 2, "logins after unlocking", m)

# ---- passkeys: the Save sheet (always asks), the list, the Sign in sheet, the five minutes, other sites ----
def b64u(data):
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode()


def unb64u(text):
    return base64.urlsafe_b64decode(text + "=" * (-len(text) % 4))


def site_verifies(cred, spki, challenge, kind):
    """What a site checks: the client data, the RP ID hash, the flags and (for sign-ins) the signature."""
    client = unb64u(cred["clientDataJSON"])
    auth = unb64u(cred["authenticatorData"])
    cd = json.loads(client)
    if cd != {"type": kind, "challenge": challenge, "origin": SITE, "crossOrigin": False}:
        return False
    if auth[:32] != hashlib.sha256(b"fieldnote.example").digest() or auth[32] & 0x05 != 0x05:
        return False
    if kind == "webauthn.create":
        return True
    with tempfile.TemporaryDirectory() as d:
        for name, data in (("pub.der", spki), ("sig.der", unb64u(cred["signature"])), ("data", auth + hashlib.sha256(client).digest())):
            with open(os.path.join(d, name), "wb") as f:
                f.write(data)
        r = subprocess.run(["openssl", "dgst", "-sha256", "-keyform", "DER", "-verify", os.path.join(d, "pub.der"),
                            "-signature", os.path.join(d, "sig.der"), os.path.join(d, "data")], capture_output=True, text=True)
        return r.returncode == 0


CHAL = b64u(os.urandom(32))
NEW = dict(origin=SITE, rpName="Fieldnote Roastery", userId=b64u(b"alex-0001"), userName="alex@example.com",
           userDisplayName="Alex Morgan", challenge=CHAL, algs=[-7, -257])
answer("cancel")
asked = len(prompts())
m = b.call("passkeyCreate", timeout=30, token="tok00000001", **NEW)
check(m and not m["ok"] and m["error"] == "cancelled", "passkey: Cancel in the Save sheet", m)
sheet = prompts()[asked] if len(prompts()) > asked else {}
check(sheet.get("kind") == "passkeySave" and sheet.get("title") == "Save a passkey for fieldnote.example?"
      and sheet.get("fields") == ["password"], "passkey: the Save sheet asks the login password", sheet)
check(sheet.get("detail") == "Asked by Firefox, through the Ferrix Passwords add-on", "passkey: the sheet names Firefox and the add-on", sheet)
answer(f"password {LOGIN_PW}")
m = b.call("passkeyCreate", timeout=30, **NEW)
check(m and m["ok"] and set(m["credential"]) >= {"credentialId", "clientDataJSON", "attestationObject", "authenticatorData", "publicKey"},
      "passkey: saved", m)
cred = m["credential"] if m and m.get("ok") else {}
CRED, SPKI = cred.get("credentialId", ""), unb64u(cred.get("publicKey", ""))
check(cred and site_verifies(cred, SPKI, CHAL, "webauthn.create"), "passkey: the registration is what the site expects", cred)
check("BEGIN" not in json.dumps(m) and len(json.dumps(m)) < 2000, "passkey: no private key in the answer")
m = b.call("passkeys", origin=SITE)
check(m and m["ok"] and [p["id"] for p in m["passkeys"]] == [CRED] and m["passkeys"][0]["username"] == "alex@example.com",
      "passkey: listed for its site, without a prompt", m)
m = b.call("passkeys", origin="https://otherfield.example", rpId="fieldnote.example")
check(m and not m["ok"] and m["error"] == "badSite", "passkey: another site can't list it", m)
# Within the five minutes: the Sign in sheet without the password, then a signature the site accepts
answer(f"pick {CRED}")
asked = len(prompts())
m = b.call("passkeyGet", timeout=30, origin=SITE, challenge=CHAL, mediation="modal", token="tok00000002")
check(m and m["ok"] and site_verifies(m["credential"], SPKI, CHAL, "webauthn.get"), "passkey: signed in", m)
check(m and m["ok"] and unb64u(m["credential"].get("userHandle", "")) == b"alex-0001", "passkey: the user handle comes back", m)
sheet = prompts()[asked] if len(prompts()) > asked else {}
check(sheet.get("kind") == "passkeySignin" and sheet.get("fields") == [], "passkey: within the five minutes, no password", sheet)
asked = len(prompts())
m = b.call("passkeyGet", timeout=30, origin=SITE, challenge=CHAL, mediation="conditional", picked=CRED)
check(m and m["ok"] and len(prompts()) == asked, "passkey: a pick in the fill list signs at once within the five minutes", m)
m = b.call("passkeyGet", timeout=30, origin="https://otherfield.example", rpId="fieldnote.example", challenge=CHAL)
check(m and not m["ok"] and m["error"] == "badSite" and len(prompts()) == asked, "passkey: another site can't sign in with it", m)
m = b.call("passkeyGet", timeout=30, origin=SITE, challenge=CHAL, allow=[b64u(b"a security key's id")])
check(m and not m["ok"] and m["error"] == "notFound" and len(prompts()) == asked, "passkey: a security key's request goes back to Firefox", m)
answer("other", "usekey")
m = b.call("passkeyGet", timeout=30, origin=SITE, challenge=CHAL)
check(m and not m["ok"] and m["error"] == "useBrowser", "passkey: Other ways… › Use a security key", m)
m = b.call("passkeyCancel", token="tok00000003")
check(m and m["ok"], "passkey: cancel", m)
# After the five minutes: the password again
time.sleep(GRACE + 0.5)
answer(f"pick {CRED} {LOGIN_PW}")
asked = len(prompts())
m = b.call("passkeyGet", timeout=30, origin=SITE, challenge=CHAL, mediation="conditional", picked=CRED)
sheet = prompts()[asked] if len(prompts()) > asked else {}
check(m and m["ok"] and sheet.get("fields") == ["password"], "passkey: after the five minutes, the password", sheet)

# ---- malformed, wrong types, too large ---------------------------------------------------------------------
def bad(payload, want, what, rid=None):
    b.frame(payload if isinstance(payload, bytes) else json.dumps(payload).encode())
    m = b.read(5)
    ok = m is not None and m.get("ok") is False and m.get("error") == want and (rid is None or m.get("id") == rid)
    check(ok, what, m)


bad(b"{not json", "badRequest", "not JSON", 0)
bad(b"", "badRequest", "an empty message", 0)
bad(b"\xff\xfe\x00", "badRequest", "not UTF-8 JSON", 0)
bad([1, 2, 3], "badRequest", "an array", 0)
bad("hello", "badRequest", "a string", 0)
bad({"v": 1, "type": "hello"}, "badRequest", "no id", 0)
bad({"v": 1, "id": "7", "type": "hello"}, "badRequest", "id as a string", 0)
bad({"v": 1, "id": 1.5, "type": "hello"}, "badRequest", "a fractional id", 0)
bad({"v": 1, "id": -3, "type": "hello"}, "badRequest", "a negative id", 0)
bad({"v": 1, "id": 2 ** 60, "type": "hello"}, "badRequest", "an id beyond 2^53", 0)
bad({"id": 7, "type": "hello"}, "badVersion", "no version", 7)
bad({"v": 2, "id": 7, "type": "hello"}, "badVersion", "version 2", 7)
bad({"v": "1", "id": 7, "type": "hello"}, "badVersion", "version as a string", 7)
bad({"v": 1, "id": 7}, "badRequest", "no type", 7)
bad({"v": 1, "id": 7, "type": 5}, "badRequest", "type as a number", 7)
bad({"v": 1, "id": 7, "type": "dumpAll"}, "unknownType", "unknown type", 7)
bad({"v": 1, "id": 7, "type": "logins"}, "badRequest", "missing origin", 7)
bad({"v": 1, "id": 7, "type": "logins", "origin": SITE, "extra": 1}, "badRequest", "an unexpected key", 7)
bad({"v": 1, "id": 7, "type": "hello", "origin": SITE}, "badRequest", "a key the type doesn't take", 7)
bad({"v": 1, "id": 7, "type": "logins", "origin": 42}, "badRequest", "origin as a number", 7)
bad({"v": 1, "id": 7, "type": "logins", "origin": [SITE]}, "badRequest", "origin as a list", 7)
for origin in ["file:///etc/passwd", "javascript:alert(1)", "moz-extension://abc", "about:blank", "data:text/html,x",
               "ftp://fieldnote.example", "fieldnote.example", "https://", "https://alex:pw@fieldnote.example",
               "https://fieldnote.example/login", "https://fieldnote.example?x=1", "https://fieldnote.example#x",
               "HTTPS://fieldnote.example", "https://fieldnote example", "https://" + "a" * 2050 + ".example",
               "https://fieldnote.example\u0000.evil.example"]:
    bad({"v": 1, "id": 8, "type": "logins", "origin": origin}, "badRequest", f"origin {origin[:40]!r}", 8)
WEB = {"url": "https://vpn.example.com/done", "cookies": {"T": "x"}, "headers": {}, "page": "", "loaded": True, "old": ["T"]}
for key, wrong in (("loaded", "yes"), ("old", "T"), ("old", [1]), ("cookies", {"T": 1}), ("more", 1)):
    bad({"v": 1, "id": 8, "type": "vpnResult", "token": "a" * 32, "result": {**WEB, key: wrong}}, "badRequest", f"a VPN sign-in with a wrong {key}", 8)
bad({"v": 1, "id": 9, "type": "fill", "origin": SITE, "login": "../../etc"}, "badRequest", "a login id with slashes", 9)
bad({"v": 1, "id": 9, "type": "fill", "origin": SITE, "login": ""}, "badRequest", "an empty login id", 9)
bad({"v": 1, "id": 9, "type": "fill", "origin": SITE, "login": 12}, "badRequest", "a login id as a number", 9)
bad({"v": 1, "id": 9, "type": "checkSave", "origin": SITE, "username": "a" * 513, "password": "x"}, "badRequest", "a long user name", 9)
bad({"v": 1, "id": 9, "type": "checkSave", "origin": SITE, "username": "al\nex", "password": "x"}, "badRequest", "a control character", 9)
bad({"v": 1, "id": 9, "type": "checkSave", "origin": SITE, "username": "alex", "password": ""}, "badRequest", "an empty password", 9)
bad({"v": 1, "id": 9, "type": "checkSave", "origin": SITE, "username": "alex", "password": "p" * 1025}, "badRequest", "a long password", 9)
bad({"v": 1, "id": 9, "type": "checkSave", "origin": SITE, "username": "alex", "password": "a\u0000b"}, "badRequest", "NUL in a password", 9)
bad({"v": 1, "id": 9, "type": "checkSave", "origin": SITE, "username": None, "password": "x"}, "badRequest", "user name null", 9)
bad({"v": 1, "id": 9, "type": "save", "origin": SITE, "username": "alex", "password": "x", "title": 3}, "badRequest", "title as a number", 9)
bad({"v": 1, "id": 9, "type": "generate", "maxLength": 3}, "badRequest", "maxLength too small", 9)
bad({"v": 1, "id": 9, "type": "generate", "maxLength": 12.5}, "badRequest", "a fractional maxLength", 9)
bad({"v": 1, "id": 9, "type": "generate", "maxLength": "12"}, "badRequest", "maxLength as a string", 9)
PK = {"v": 1, "id": 10, "type": "passkeyGet", "origin": SITE, "challenge": CHAL}
for what, change in [("a challenge that isn't base64url", {"challenge": "ab+/="}), ("no challenge", {"challenge": None}),
                     ("mediation silent", {"mediation": "silent"}), ("a short token", {"token": "abc"}),
                     ("crossOrigin as text", {"crossOrigin": "yes"}), ("an allow list of numbers", {"allow": [1, 2]}),
                     ("65 credential ids", {"allow": [CHAL] * 65}), ("a picked id with dots", {"picked": "a.b"}),
                     ("an origin with a path", {"origin": SITE + "/x"}), ("an rpId with a newline", {"rpId": "a\nb"})]:
    req = {**PK, **change}
    bad({k: v for k, v in req.items() if v is not None}, "badRequest", f"passkeyGet: {what}", 10)
bad({"v": 1, "id": 11, "type": "passkeyCreate", "origin": SITE, "challenge": CHAL}, "badRequest", "passkeyCreate: no user id", 11)
bad({"v": 1, "id": 11, "type": "passkeyCreate", "origin": SITE, "challenge": CHAL, "userId": CHAL, "algs": ["ES256"]}, "badRequest",
    "passkeyCreate: algorithms as names", 11)
bad({"v": 1, "id": 11, "type": "passkeyCreate", "origin": SITE, "challenge": CHAL, "userId": CHAL, "privateKey": "x"}, "badRequest",
    "passkeyCreate: an unexpected key", 11)

# Too large: the declared length is skipped without being kept, and the bridge goes on.
big = b"x" * 70000
b.raw(struct.pack("=I", len(big)) + big)
m = b.read(5)
check(m and m["error"] == "tooLarge", "an oversized message", m)
m = b.call("hello")
check(m and m["ok"], "still answering after an oversized message", m)
# A huge declared length, sent in pieces
b.raw(struct.pack("=I", 3 * 1024 * 1024))
m = b.read(5)
check(m and m["error"] == "tooLarge", "a 3 MiB message is refused at its length", m)
for _ in range(3):
    b.raw(b"y" * (1024 * 1024))
m = b.call("hello")
check(m and m["ok"], "the 3 MiB were skipped", m)
# Split frames and two messages in one write
msg = json.dumps({"v": 1, "id": 31, "type": "theme"}).encode()
frame = struct.pack("=I", len(msg)) + msg
b.raw(frame[:2]); time.sleep(0.05); b.raw(frame[2:9]); time.sleep(0.05); b.raw(frame[9:])
m = b.read(5)
check(m and m.get("id") == 31 and m["ok"], "a message split across writes", m)
two = b""
for rid in (32, 33):
    msg = json.dumps({"v": 1, "id": rid, "type": "theme"}).encode()
    two += struct.pack("=I", len(msg)) + msg
b.raw(two)
ids = sorted(x["id"] for x in [b.read(5), b.read(5)] if x)
check(ids == [32, 33], "two messages in one write", ids)

# ---- end of input: the bridge exits; it said nothing on stderr ---------------------------------------------
err = b.stderr()
code = b.close()
check(code == 0, "the bridge exits when Firefox closes its stdin", code)
check(err == b"", "nothing on stderr", err[:500])

# ---- only for our add-on, never by hand ----------------------------------------------------------------------
other = Bridge("evil@example")
check(other.close() == 2 and other.read(1) is None, "another add-on's id: the bridge exits at once")
r = subprocess.run(["script", "-eqc", f"{BRIDGE} x {ADDON}", "/dev/null"], capture_output=True, text=True, env=env) if shutil.which("script") else None
if r is not None:
    check(r.returncode != 0 and "isn't run by hand" in r.stdout + r.stderr, "on a terminal: a note, no protocol", r.stdout)

# ---- no secrets in the daemon's or the bridge's logs -------------------------------------------------------------
with open(os.path.join(tmp, "daemon.log"), "rb") as f:
    log = f.read()
for secret in [b"kXu4vb-qafpe7-nymcoS", b"shop-Password-9", b"new-Password-2", LOGIN_PW.encode()]:
    check(secret not in log, f"{secret[:6]!r}… is not in the daemon's log")

daemon.send_signal(signal.SIGTERM)
daemon.wait(5)
shutil.rmtree(tmp, ignore_errors=True)
print(f"{checks} checks, {failures} failed")
sys.exit(1 if failures else 0)
