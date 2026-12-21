#!/usr/bin/env python3
"""Fieldnote Roastery: a made-up shop for testing passkeys in Firefox, with no
real site, person or brand behind it.

    fieldnote.py serve DIR [PORT]   HTTPS on 127.0.0.1:PORT (8443) with DIR/server.pem
                                    and DIR/server.key (make-cert.sh DIR makes them);
                                    passkeys are kept in DIR/passkeys.json, and every
                                    check is logged to DIR/log.jsonl
    fieldnote.py self-test          the checks below against a stand-in authenticator

Two sites from one server, told apart by the Host header:
  fieldnote.example   /                   sign in: a user name field that offers
                                          passkeys as you type (conditional
                                          mediation), "Sign in with a passkey", and
                                          a password (alex@example.com /
                                          roast-Beans-42, for "Use the password")
                      /account/security   "Add a passkey"
  otherfield.example  /                   tries to use fieldnote.example's passkey
                                          (must fail: SecurityError), and asks for
                                          its own (Zirah has none)

Everything a site should check, it checks itself (WebAuthn §7.1 and §7.2): the
client data's type, challenge and origin; the RP ID hash; the user-present
flag; the "none" attestation and the credential's COSE key; and for sign-ins
the ES256 signature (P-256 arithmetic below, Python only), the counter and the
user handle. Python's standard library only.
"""
import base64
import hashlib
import http.server
import json
import os
import secrets
import ssl
import sys
import threading
import time
import urllib.parse

RP_ID = "fieldnote.example"
RP_NAME = "Fieldnote Roastery"
PASSWORD_USER, PASSWORD = "alex@example.com", "roast-Beans-42"


# ---- P-256 (secp256r1) ------------------------------------------------------------------------------
P = 0xFFFFFFFF00000001000000000000000000000000FFFFFFFFFFFFFFFFFFFFFFFF
A = P - 3
B = 0x5AC635D8AA3A93E7B3EBBD55769886BC651D06B0CC53B0F63BCE3C3E27D2604B
N = 0xFFFFFFFF00000000FFFFFFFFFFFFFFFFBCE6FAADA7179E84F3B9CAC2FC632551
G = (0x6B17D1F2E12C4247F8BCE6E563A440F277037D812DEB33A0F4A13945D898C296,
     0x4FE342E2FE1A7F9B8EE7EB4A7C0F9E162BCE33576B315ECECBB6406837BF51F5)


def on_curve(pt):
    x, y = pt
    return 0 <= x < P and 0 <= y < P and (y * y - (x * x * x + A * x + B)) % P == 0


def add(p, q):
    if p is None:
        return q
    if q is None:
        return p
    if p[0] == q[0] and (p[1] + q[1]) % P == 0:
        return None
    if p == q:
        lam = (3 * p[0] * p[0] + A) * pow(2 * p[1], -1, P) % P
    else:
        lam = (q[1] - p[1]) * pow(q[0] - p[0], -1, P) % P
    x = (lam * lam - p[0] - q[0]) % P
    return x, (lam * (p[0] - x) - p[1]) % P


def mul(k, pt):
    out = None
    while k:
        if k & 1:
            out = add(out, pt)
        pt = add(pt, pt)
        k >>= 1
    return out


def ecdsa_verify(pub, digest, r, s):
    if not (1 <= r < N and 1 <= s < N) or not on_curve(pub):
        return False
    z = int.from_bytes(digest, "big")
    w = pow(s, -1, N)
    pt = add(mul(z * w % N, G), mul(r * w % N, pub))
    return pt is not None and pt[0] % N == r


def der_signature(sig):
    """(r, s) from an ASN.1 DER ECDSA signature, strictly."""
    if len(sig) < 8 or sig[0] != 0x30 or sig[1] != len(sig) - 2:
        raise ValueError("not a DER signature")
    out, i = [], 2
    for _ in range(2):
        if sig[i] != 0x02:
            raise ValueError("not a DER integer")
        n = sig[i + 1]
        out.append(int.from_bytes(sig[i + 2:i + 2 + n], "big"))
        i += 2 + n
    if i != len(sig):
        raise ValueError("trailing bytes")
    return out


# ---- CBOR, as much as WebAuthn uses ---------------------------------------------------------------------
def cbor(data, i=0):
    """(value, next index)."""
    head = data[i]
    major, info = head >> 5, head & 31
    i += 1
    if info < 24:
        n = info
    elif info in (24, 25, 26, 27):
        size = 1 << (info - 24)
        n = int.from_bytes(data[i:i + size], "big")
        i += size
    else:
        raise ValueError("indefinite lengths aren't used here")
    if major == 0:
        return n, i
    if major == 1:
        return -1 - n, i
    if major == 2:
        return bytes(data[i:i + n]), i + n
    if major == 3:
        return data[i:i + n].decode(), i + n
    if major == 4:
        out = []
        for _ in range(n):
            v, i = cbor(data, i)
            out.append(v)
        return out, i
    if major == 5:
        out = {}
        for _ in range(n):
            k, i = cbor(data, i)
            v, i = cbor(data, i)
            out[k] = v
        return out, i
    if major == 7 and info in (20, 21, 22):
        return {20: False, 21: True, 22: None}[info], i
    raise ValueError(f"CBOR type {major}/{info}")


def b64u(b):
    return base64.urlsafe_b64encode(b).rstrip(b"=").decode()


def unb64u(s):
    if not isinstance(s, str) or not all(c.isalnum() or c in "-_" for c in s):
        raise ValueError("not base64url")
    return base64.urlsafe_b64decode(s + "=" * (-len(s) % 4))


# ---- the relying party's checks -------------------------------------------------------------------------
class Refused(Exception):
    pass


def need(cond, why):
    if not cond:
        raise Refused(why)


class Site:
    def __init__(self, path=None):
        self.path = path
        self.lock = threading.Lock()
        self.challenges = {}   # challenge (b64u) → {kind, user, at}
        self.creds = {}        # credential id (b64u) → {user, userId, x, y, counter, at}
        self.users = {}        # user name → user id (b64u)
        if path and os.path.exists(path):
            with open(path) as f:
                saved = json.load(f)
            self.creds, self.users = saved.get("creds", {}), saved.get("users", {})

    def save(self):
        if self.path:
            with open(self.path + ".part", "w") as f:
                json.dump({"creds": self.creds, "users": self.users}, f, indent=1)
            os.replace(self.path + ".part", self.path)

    def challenge(self, kind, user=None):
        c = b64u(secrets.token_bytes(32))
        self.challenges[c] = {"kind": kind, "user": user, "at": time.time()}
        return c

    def take_challenge(self, client, kind):
        c = self.challenges.pop(client.get("challenge", ""), None)
        need(c is not None and c["kind"] == kind and time.time() - c["at"] < 300, "unknown or old challenge")
        return c

    def client_data(self, raw, kind, origin):
        client = json.loads(raw)
        need(client.get("type") == kind, f"type is {client.get('type')!r}, not {kind}")
        need(client.get("origin") == origin, f"origin is {client.get('origin')!r}, not {origin}")
        need(client.get("crossOrigin") in (False, None), "made in a frame of another origin")
        return client

    def register_begin(self, user):
        with self.lock:
            uid = self.users.setdefault(user, b64u(secrets.token_bytes(16)))
            exclude = [{"type": "public-key", "id": cid} for cid, c in self.creds.items() if c["user"] == user]
            return {"rp": {"id": RP_ID, "name": RP_NAME}, "user": {"id": uid, "name": user, "displayName": user.split("@")[0].title()},
                    "challenge": self.challenge("webauthn.create", user), "pubKeyCredParams": [{"type": "public-key", "alg": -7},
                                                                                              {"type": "public-key", "alg": -257}],
                    "authenticatorSelection": {"residentKey": "required", "userVerification": "preferred"},
                    "attestation": "none", "excludeCredentials": exclude, "timeout": 120000, "extensions": {"credProps": True}}

    def register_finish(self, body, origin):
        with self.lock:
            raw = unb64u(body["response"]["clientDataJSON"])
            client = self.client_data(raw, "webauthn.create", origin)
            ch = self.take_challenge(client, "webauthn.create")
            att, end = cbor(unb64u(body["response"]["attestationObject"]))
            need(end == len(unb64u(body["response"]["attestationObject"])), "trailing bytes after the attestation")
            need(att.get("fmt") == "none" and att.get("attStmt") == {}, "attestation isn't \"none\"")
            auth = att["authData"]
            need(auth[:32] == hashlib.sha256(RP_ID.encode()).digest(), "RP ID hash")
            flags = auth[32]
            need(flags & 0x01, "user not present")
            need(flags & 0x40, "no attested credential")
            need(not flags & 0x10, "a backed-up passkey from a device that says it isn't backed up")
            length = int.from_bytes(auth[53:55], "big")
            cid = auth[55:55 + length]
            key, end = cbor(auth, 55 + length)
            need(end == len(auth), "extensions weren't asked for")
            need(cid == unb64u(body["rawId"]) and b64u(cid) == body["id"], "credential id")
            need(key.get(1) == 2 and key.get(3) == -7 and key.get(-1) == 1, "not an ES256 P-256 key")
            pub = (int.from_bytes(key[-2], "big"), int.from_bytes(key[-3], "big"))
            need(on_curve(pub), "the key isn't on P-256")
            counter = int.from_bytes(auth[33:37], "big")
            self.creds[b64u(cid)] = {"user": ch["user"], "userId": self.users[ch["user"]], "x": pub[0], "y": pub[1],
                                     "counter": counter, "at": time.time(), "uv": bool(flags & 0x04)}
            self.save()
            return {"ok": True, "user": ch["user"], "credential": b64u(cid), "userVerified": bool(flags & 0x04),
                    "backupEligible": bool(flags & 0x08), "aaguid": auth[37:53].hex(), "counter": counter}

    def login_begin(self):
        with self.lock:
            return {"challenge": self.challenge("webauthn.get"), "rpId": RP_ID, "allowCredentials": [], "userVerification": "preferred",
                    "timeout": 120000}

    def login_finish(self, body, origin):
        with self.lock:
            cred = self.creds.get(body.get("id", ""))
            need(cred is not None, "a passkey this site doesn't know")
            raw = unb64u(body["response"]["clientDataJSON"])
            client = self.client_data(raw, "webauthn.get", origin)
            self.take_challenge(client, "webauthn.get")
            auth = unb64u(body["response"]["authenticatorData"])
            need(len(auth) >= 37 and auth[:32] == hashlib.sha256(RP_ID.encode()).digest(), "RP ID hash")
            need(auth[32] & 0x01, "user not present")
            r, s = der_signature(unb64u(body["response"]["signature"]))
            digest = hashlib.sha256(auth + hashlib.sha256(raw).digest()).digest()
            need(ecdsa_verify((cred["x"], cred["y"]), digest, r, s), "the signature doesn't verify")
            counter = int.from_bytes(auth[33:37], "big")
            need(counter == 0 and cred["counter"] == 0 or counter > cred["counter"], f"counter {counter} after {cred['counter']}: a cloned key?")
            handle = body["response"].get("userHandle")
            need(handle is None or handle == cred["userId"], "user handle")
            cred["counter"] = counter
            self.save()
            return {"ok": True, "user": cred["user"], "counter": counter, "userVerified": bool(auth[32] & 0x04)}


# ---- the pages ---------------------------------------------------------------------------------------------
STYLE = """
body{margin:0;background:#F7F3EE;color:#2B2118;font:15px/1.45 system-ui,sans-serif}
header{display:flex;align-items:center;justify-content:space-between;padding:18px 40px;border-bottom:1px solid #E7DED3}
header b{font:700 24px Georgia,'Times New Roman',serif;color:#9A3412}
nav a{margin-left:28px;color:#6B5B4D;text-decoration:none}
main{max-width:440px;margin:60px auto;background:#fff;border:1px solid #E7DED3;border-radius:10px;padding:28px 32px}
h1{font:700 26px Georgia,serif;margin:0 0 6px}
p{color:#6B5B4D;margin:0 0 18px}
label{display:block;font-size:13px;margin:12px 0 4px}
input{width:100%;box-sizing:border-box;padding:9px 10px;border:1px solid #D6CABD;border-radius:6px;font:inherit}
button{margin-top:16px;width:100%;padding:10px;border-radius:6px;border:1px solid #9A3412;font:600 15px system-ui;cursor:pointer}
.primary{background:#9A3412;color:#fff}.secondary{background:#fff;color:#9A3412}
#status{margin-top:18px;padding:10px;border-radius:6px;background:#F7F3EE;font-size:14px;min-height:20px}
#status.ok{background:#DCFCE7;color:#14532D}#status.bad{background:#FEE2E2;color:#7F1D1D}
"""


def page(title, brand, body, script):
    return f"""<!doctype html><html lang="en"><head><meta charset="utf-8"><title>{title}</title>
<style>{STYLE}</style></head><body><header><b>{brand}</b><nav><a href="/">Coffee</a><a href="/">Subscriptions</a>
<a href="/account/security">Account</a></nav></header><main>{body}<div id="status" data-state="idle"></div></main>
<script>{HELPERS}{script}</script></body></html>"""


HELPERS = r"""
const $ = (id) => document.getElementById(id);
function buf(s) { const t = atob(s.replace(/-/g, "+").replace(/_/g, "/") + "===".slice((s.length + 3) % 4)); return Uint8Array.from(t, (c) => c.charCodeAt(0)).buffer; }
function b64u(b) { return btoa(String.fromCharCode(...new Uint8Array(b))).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, ""); }
function say(state, text) { const s = $("status"); s.dataset.state = state; s.className = state === "ok" ? "ok" : state === "bad" ? "bad" : ""; s.textContent = text; document.title = state + ": " + text; }
async function post(path, body) { const r = await fetch(path, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body || {}) }); return r.json(); }
function jsonOf(c) {
  // As a site would send it, from the credential's own fields (not toJSON, to check those too).
  const r = c.response, out = { id: c.id, rawId: b64u(c.rawId), type: c.type, authenticatorAttachment: c.authenticatorAttachment, response: { clientDataJSON: b64u(r.clientDataJSON) } };
  if (r.attestationObject) { out.response.attestationObject = b64u(r.attestationObject); out.publicKeyAlgorithm = r.getPublicKeyAlgorithm(); out.transports = r.getTransports(); out.extensions = c.getClientExtensionResults(); }
  else { out.response.authenticatorData = b64u(r.authenticatorData); out.response.signature = b64u(r.signature); out.response.userHandle = r.userHandle ? b64u(r.userHandle) : null; }
  out.isPublicKeyCredential = c instanceof PublicKeyCredential;
  return out;
}
"""

SIGN_IN = """<h1>Sign in</h1><p>To order beans and manage your subscription.</p>
<form id="form" onsubmit="return false"><label for="email">Email</label>
<input id="email" name="email" type="email" autocomplete="username webauthn">
<label for="password">Password</label><input id="password" name="password" type="password" autocomplete="current-password">
<button class="primary" id="signin" type="submit">Sign in</button></form>
<button class="secondary" id="passkey">Sign in with a passkey</button>"""

SIGN_IN_JS = """
let asYouType = null;
async function finish(c, how) {
  const r = await post("/api/login/finish", jsonOf(c));
  say(r.ok ? "ok" : "bad", r.ok ? `Signed in as ${r.user} with a passkey (${how}, counter ${r.counter})` : "Refused: " + r.error);
}
async function conditional() {
  if (!window.PublicKeyCredential || !(await PublicKeyCredential.isConditionalMediationAvailable())) { say("idle", "No passkeys as you type here"); return; }
  const o = await post("/api/login/begin");
  asYouType = new AbortController();
  try {
    const c = await navigator.credentials.get({ mediation: "conditional", signal: asYouType.signal,
      publicKey: { challenge: buf(o.challenge), rpId: o.rpId, allowCredentials: [], userVerification: o.userVerification } });
    await finish(c, "picked in the list");
  } catch (e) { if (e.name !== "AbortError") say("bad", e.name + ": " + e.message); }
}
$("passkey").onclick = async () => {
  if (asYouType) asYouType.abort();
  const o = await post("/api/login/begin");
  try {
    const c = await navigator.credentials.get({ publicKey: { challenge: buf(o.challenge), rpId: o.rpId, allowCredentials: [], userVerification: o.userVerification } });
    await finish(c, "the button");
  } catch (e) { say("bad", e.name + ": " + e.message); }
  conditional();
};
$("signin").onclick = async () => {
  const r = await post("/api/password", { user: $("email").value, password: $("password").value });
  say(r.ok ? "ok" : "bad", r.ok ? "Signed in as " + r.user + " with the password" : "Wrong email or password");
};
conditional();
"""

SECURITY = """<h1>Passkeys</h1><p>Sign in with your fingerprint, face or screen lock instead of a password.</p>
<label for="user">Account</label><input id="user" value="alex@example.com">
<button class="primary" id="add">Add a passkey</button>"""

SECURITY_JS = """
$("add").onclick = async () => {
  const o = await post("/api/register/begin", { user: $("user").value });
  try {
    const c = await navigator.credentials.create({ publicKey: { ...o, challenge: buf(o.challenge), user: { ...o.user, id: buf(o.user.id) },
      excludeCredentials: o.excludeCredentials.map((x) => ({ ...x, id: buf(x.id) })) } });
    const r = await post("/api/register/finish", jsonOf(c));
    say(r.ok ? "ok" : "bad", r.ok ? `Passkey added for ${r.user} (user verified: ${r.userVerified}, backed up: ${r.backupEligible})` : "Refused: " + r.error);
  } catch (e) { say("bad", e.name + ": " + e.message); }
};
"""

OTHER = """<h1>Otherfield</h1><p>A different site, trying its luck with Fieldnote's passkey.</p>
<button class="primary" id="steal">Use fieldnote.example's passkey</button>
<button class="secondary" id="own">Sign in to otherfield.example with a passkey</button>"""

OTHER_JS = """
const challenge = () => crypto.getRandomValues(new Uint8Array(32));
$("steal").onclick = async () => {
  try { await navigator.credentials.get({ publicKey: { challenge: challenge(), rpId: "fieldnote.example" } }); say("bad", "It worked: that must not happen"); }
  catch (e) { say(e.name === "SecurityError" || e.name === "NotAllowedError" ? "ok" : "bad", "Refused: " + e.name); }
};
$("own").onclick = async () => {
  try { await navigator.credentials.get({ publicKey: { challenge: challenge() } }); say("bad", "Signed in with a passkey nobody made here?"); }
  catch (e) { say("ok", "No passkey here: " + e.name); }
};
"""


class Handler(http.server.BaseHTTPRequestHandler):
    site = None
    log_path = None

    def log_message(self, fmt, *args):
        pass

    def note(self, what, **fields):
        entry = {"t": round(time.time(), 3), "host": self.host(), "what": what, **fields}
        if Handler.log_path:
            with open(Handler.log_path, "a") as f:
                f.write(json.dumps(entry) + "\n")

    def host(self):
        return (self.headers.get("Host") or "").lower()

    def origin(self):
        return "https://" + self.host()

    def send(self, code, body, kind="text/html; charset=utf-8"):
        data = body.encode() if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path = urllib.parse.urlparse(self.path).path
        name = self.host().split(":")[0]
        if name == "otherfield.example":
            self.send(200, page("Otherfield", "Otherfield", OTHER, OTHER_JS))
        elif name != RP_ID:
            self.send(404, "not this host")
        elif path == "/account/security":
            self.send(200, page("Passkeys — Fieldnote Roastery", RP_NAME, SECURITY, SECURITY_JS))
        elif path == "/":
            self.send(200, page("Sign in — Fieldnote Roastery", RP_NAME, SIGN_IN, SIGN_IN_JS))
        elif path == "/api/log":
            self.send(200, json.dumps(list(self.site.creds.keys())), "application/json")
        else:
            self.send(404, "not found")

    def do_POST(self):
        path = urllib.parse.urlparse(self.path).path
        if self.host().split(":")[0] != RP_ID:
            self.send(404, "not this host")
            return
        try:
            n = int(self.headers.get("Content-Length") or 0)
            body = json.loads(self.rfile.read(min(n, 200000)) or b"{}")
            if path == "/api/register/begin":
                out = self.site.register_begin(str(body.get("user") or PASSWORD_USER)[:100])
            elif path == "/api/register/finish":
                out = self.site.register_finish(body, self.origin())
            elif path == "/api/login/begin":
                out = self.site.login_begin()
            elif path == "/api/login/finish":
                out = self.site.login_finish(body, self.origin())
            elif path == "/api/password":
                out = {"ok": body.get("user") == PASSWORD_USER and body.get("password") == PASSWORD, "user": body.get("user")}
            else:
                self.send(404, "not found")
                return
        except Refused as e:
            out = {"ok": False, "error": str(e)}
        except (KeyError, ValueError, TypeError, IndexError) as e:
            out = {"ok": False, "error": f"malformed: {e!r}"}
        if path != "/api/register/begin" and path != "/api/login/begin":
            self.note(path, **{k: v for k, v in out.items() if k != "credential"}, extra=body.get("isPublicKeyCredential"))
        self.send(200, json.dumps(out), "application/json")


def serve(folder, port):
    Handler.site = Site(os.path.join(folder, "passkeys.json"))
    Handler.log_path = os.path.join(folder, "log.jsonl")
    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(os.path.join(folder, "server.pem"), os.path.join(folder, "server.key"))
    server.socket = ctx.wrap_socket(server.socket, server_side=True)
    print(f"fieldnote.example and otherfield.example on https://127.0.0.1:{port}", flush=True)
    server.serve_forever()


# ---- a stand-in authenticator, for checking the checks -----------------------------------------------------
def self_test():
    failures = 0

    def check(cond, what):
        nonlocal failures
        if not cond:
            failures += 1
            print("FAIL", what)

    def sign(d, digest):
        z = int.from_bytes(digest, "big")
        while True:
            k = secrets.randbelow(N - 1) + 1
            r = mul(k, G)[0] % N
            s = pow(k, -1, N) * (z + r * d) % N
            if r and s:
                break
        def enc(v):
            b = v.to_bytes(32, "big").lstrip(b"\x00") or b"\x00"
            if b[0] & 0x80:
                b = b"\x00" + b
            return b"\x02" + bytes([len(b)]) + b
        body = enc(r) + enc(s)
        return b"\x30" + bytes([len(body)]) + body

    def cbor_head(major, n):
        return bytes([major << 5 | n]) if n < 24 else bytes([major << 5 | 24, n]) if n < 256 else bytes([major << 5 | 25]) + n.to_bytes(2, "big")

    origin = "https://fieldnote.example:8443"
    site = Site()
    d = secrets.randbelow(N - 1) + 1
    pub = mul(d, G)
    o = site.register_begin("alex@example.com")
    cid = secrets.token_bytes(16)
    cose = (b"\xa5\x01\x02\x03\x26\x20\x01\x21\x58\x20" + pub[0].to_bytes(32, "big") + b"\x22\x58\x20" + pub[1].to_bytes(32, "big"))
    auth = hashlib.sha256(RP_ID.encode()).digest() + b"\x45" + b"\x00\x00\x00\x00" + b"\x00" * 16 + len(cid).to_bytes(2, "big") + cid + cose
    att = b"\xa3" + cbor_head(3, 3) + b"fmt" + cbor_head(3, 4) + b"none" + cbor_head(3, 7) + b"attStmt" + b"\xa0" + cbor_head(3, 8) + b"authData" + cbor_head(2, len(auth)) + auth
    client = json.dumps({"type": "webauthn.create", "challenge": o["challenge"], "origin": origin, "crossOrigin": False}).encode()
    reg = {"id": b64u(cid), "rawId": b64u(cid), "response": {"clientDataJSON": b64u(client), "attestationObject": b64u(att)}}
    check(site.register_finish(reg, origin)["ok"], "a good registration")
    try:
        o = site.register_begin("alex@example.com")
        client = json.dumps({"type": "webauthn.create", "challenge": o["challenge"], "origin": "https://otherfield.example:8443"}).encode()
        site.register_finish({**reg, "response": {**reg["response"], "clientDataJSON": b64u(client)}}, origin)
        check(False, "another origin's registration is refused")
    except Refused:
        pass

    def login(counter, tamper=None, origin_in=origin, handle=None):
        o = site.login_begin()
        client = json.dumps({"type": "webauthn.get", "challenge": o["challenge"], "origin": origin_in, "crossOrigin": False}).encode()
        a = hashlib.sha256(RP_ID.encode()).digest() + b"\x05" + counter.to_bytes(4, "big")
        sig = sign(d, hashlib.sha256(a + hashlib.sha256(client).digest()).digest())
        if tamper == "sig":
            sig = sign(d + 1, hashlib.sha256(a + hashlib.sha256(client).digest()).digest())
        if tamper == "data":
            a = a[:-1] + bytes([a[-1] ^ 1])
        body = {"id": b64u(cid), "response": {"clientDataJSON": b64u(client), "authenticatorData": b64u(a), "signature": b64u(sig),
                                                "userHandle": handle or site.users["alex@example.com"]}}
        try:
            return site.login_finish(body, origin)["ok"]
        except Refused:
            return False

    check(login(1), "a good sign-in")
    check(login(2), "the next sign-in")
    check(not login(2), "a repeated counter is refused")
    check(not login(3, "sig"), "another key's signature is refused")
    check(not login(4, "data"), "changed authenticator data is refused")
    check(not login(5, origin_in="https://otherfield.example:8443"), "another origin's sign-in is refused")
    check(not login(6, handle=b64u(b"someone else")), "another user handle is refused")
    print(f"self-test: {failures} failed")
    return failures


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "self-test":
        sys.exit(1 if self_test() else 0)
    if len(sys.argv) >= 3 and sys.argv[1] == "serve":
        serve(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 8443)
    else:
        print(__doc__)
        sys.exit(2)
