#!/usr/bin/env python3
"""Nearby Share's engine against a LocalSend peer (peer.py), over the real
network stack of the machine it runs on. Run by run-tests.sh inside
dbus-run-session; the engine is the test build (ZIRAH_NEARBY_TESTING), so
these calls stand in for the window and the shell's card.

    python3 test_nearby.py BUILD_DIR
"""
import hashlib, json, os, shutil, subprocess, sys, tempfile, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from peer import Peer

build = sys.argv[1]
home = tempfile.mkdtemp(prefix="nearby-test-")
env = dict(os.environ, HOME=home, ZIRAH_NEARBY_ANY_NETWORK="1", ZIRAH_NEARBY_DEBUG="1", XDG_CACHE_HOME=home + "/.cache", XDG_DOWNLOAD_DIR=home + "/Downloads")
os.makedirs(home + "/Downloads")
service = subprocess.Popen([os.path.join(build, "nearby", "zirah-nearby-service")], env=env,
                           stdout=open(home + "/service.log", "w"), stderr=subprocess.STDOUT)
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else "  -- " + str(detail)), flush=True)


def arg(a):
    # GVariant text: booleans and lists as they are, strings quoted
    s = str(a)
    if s in ("true", "false") or s.startswith("[") or s.startswith("@") or s.startswith("'") or s.lstrip("-").isdigit():
        return s
    return "'" + s.replace("\\", "\\\\").replace("'", "\\'") + "'"


def call(method, *args):
    out = subprocess.run(["gdbus", "call", "--session", "--dest", "org.zirah.Nearby", "--object-path", "/org/zirah/Nearby",
                          "--method", "org.zirah.Nearby1." + method] + [arg(a) for a in args], capture_output=True, text=True, env=env)
    if out.returncode != 0:
        raise RuntimeError(method + ": " + out.stderr.strip())
    s = out.stdout.strip()
    if s.startswith("('") and s.endswith("',)"):
        return s[2:-3].encode().decode("unicode_escape").encode("latin-1").decode("utf-8")
    return s


def status():
    return json.loads(call("Status"))


def wait(cond, secs=10):
    end = time.time() + secs
    while time.time() < end:
        try:
            v = cond()
            if v:
                return v
        except Exception:
            pass
        time.sleep(0.2)
    return None


try:
    cert = home + "/.local/share/zirah/nearby/cert.pem"
    check("service starts and makes its key", wait(lambda: os.path.exists(cert) and status()))
    os.environ["NEARBY_CERT"] = cert
    st = status()
    check("listens on a trusted network, mode known", st["listening"] and st["mode"] == "known", st)
    check("its key shows in short form", len(st["key"].split()) == 4, st["key"])

    peer = Peer(home + "/peer")
    peer.serve()
    engine_fp = None

    # ---- finding each other: the Send page is open, the peer announces
    call("SetLooking", "true")
    peer.announce()
    p = wait(lambda: [x for x in status()["peers"] if x["alias"] == peer.alias])
    check("an announcing device shows up", bool(p), status()["peers"])
    p = wait(lambda: [x for x in status()["peers"] if x["alias"] == peer.alias and x["proven"]]) or p
    check("its key was checked when we asked it (/register, pinned)", bool(p) and p[0]["proven"], p)
    check("it heard about us (register with our key as client cert)", wait(lambda: peer.registered), peer.registered)
    if peer.registered:
        engine_fp = peer.registered[0]["fingerprint"]
        check("our register showed the same key as client certificate", peer.client_fps and peer.client_fps[0] == engine_fp, peer.client_fps)
        check("fingerprint is upper-case hex", engine_fp == engine_fp.upper() and len(engine_fp) == 64, engine_fp)
    peer_id = p[0]["id"] if p else ""

    # ---- sending a file to the peer
    src = home + "/Trip plan.pdf"
    data = os.urandom(300 * 1024 + 17)
    open(src, "wb").write(data)
    job = call("Send", peer_id, "['" + src + "']", "''")
    done = wait(lambda: [j for j in status()["jobs"] if j["id"] == job and j["state"] in ("done", "failed", "declined")], 20)
    check("a file goes to the peer", done and done[0]["state"] == "done", done)
    got = [d for n, d in peer.received if n == "Trip plan.pdf"]
    check("it arrives whole", got and hashlib.sha256(got[0]).hexdigest() == hashlib.sha256(data).hexdigest())

    # ---- a text
    job = call("Send", peer_id, "@as []", "'Here is the cottage: https://example.com/cottages/12'")
    done = wait(lambda: [j for j in status()["jobs"] if j["id"] == job and j["state"] in ("done", "failed")], 10)
    check("a text goes as a message (204)", done and done[0]["state"] == "done", done)
    check("the peer got the words", any(n == "message" and b"example.com" in d for n, d in peer.received))

    # ---- the peer says no
    peer.prepare_answer = "decline"
    job = call("Send", peer_id, "['" + src + "']", "''")
    done = wait(lambda: [j for j in status()["jobs"] if j["id"] == job and j["state"] not in ("asking", "sending")], 10)
    check("a no is reported as declined", done and done[0]["state"] == "declined", done)
    peer.prepare_answer = "accept"

    # ---- receiving: a stranger while only known devices may send
    fid, f = peer.offer("Beach.jpg", b"x" * 1000)
    code, body, c = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f}})
    check("a stranger is refused with 'devices you know' (403)", code == 403, (code, body))
    check("our server showed the key we announce", peer.server_fp == engine_fp, (peer.server_fp, engine_fp))

    # ---- everyone, with the code
    call("SetMode", "everyone")
    wait(lambda: status()["mode"] == "everyone")
    code, body, c = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f}})
    check("everyone: no code → 401 PIN required", code == 401 and body.get("message") == "PIN required", (code, body))
    code, body, c = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f}}, query={"pin": "000000"})
    check("a wrong code → 401 Invalid PIN", code == 401 and body.get("message") == "Invalid PIN", (code, body))
    pin = call("Code")
    check("the code is six digits", len(pin) == 6 and pin.isdigit(), pin)

    # someone pretending: its own certificate, another device's fingerprint
    fake = dict(peer.info(), fingerprint="AB" * 32)
    code, body, c = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": fake, "files": {fid: f}}, query={"pin": pin})
    check("a claimed key that isn't the one shown → 403", code == 403, (code, body))

    import threading
    reply = {}
    photo = os.urandom(200 * 1024)
    fid, f = peer.offer("Trip/Beach.jpg", photo, ftype="image/jpeg")
    fid2, f2 = peer.offer("../../evil.sh", b"#!/bin/sh\necho hi\n", ftype="application/x-sh")

    def ask():
        reply["r"] = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f, fid2: f2}}, query={"pin": pin})
    t = threading.Thread(target=ask)
    t.start()
    asks = wait(lambda: status()["asks"])
    check("the desktop's card is asked for", bool(asks), status())
    if asks:
        a = asks[0]
        check("the card knows who and what", a["from"]["alias"] == peer.alias and a["count"] == 2 and a["programs"] == 1, a)
        check("the sender's key was shown (mTLS)", a["from"]["proven"] and not a["from"]["known"], a["from"])
        check("the card says it typed the code", a.get("typedCode") is True, a)
        # A second sender meanwhile: busy
        other = Peer(home + "/peer2", alias="Galaxy", port=53419)
        code, body, c = other.request("POST", "/api/localsend/v2/prepare-upload", {"info": other.info(), "files": {fid: f}}, query={"pin": pin})
        check("a second sender while one is asking → 409", code == 409, (code, body))
        call("Answer", a["id"], "true", "false", "true")
    t.join(30)
    code, body, conn = reply.get("r", (None, None, None))
    check("accepted → 200 with a session and a token per file", code == 200 and len(body.get("files", {})) == 2, (code, body))
    if code == 200:
        sid, tokens = body["sessionId"], body["files"]
        code, body, conn = peer.request("POST", "/api/localsend/v2/upload", photo, query={"sessionId": sid, "fileId": fid, "token": tokens[fid]}, chunked=True, conn=conn)
        check("a chunked upload is taken (200)", code == 200, (code, body))
        code, body, conn = peer.request("POST", "/api/localsend/v2/upload", b"#!/bin/sh\necho hi\n", query={"sessionId": sid, "fileId": fid2, "token": "wrong"}, conn=conn)
        check("a wrong token → 403", code == 403, (code, body))
        code, body, conn = peer.request("POST", "/api/localsend/v2/upload", b"#!/bin/sh\necho hi\n", query={"sessionId": sid, "fileId": fid2, "token": tokens[fid2]})
        check("the second file is taken", code == 200, (code, body))
        saved = home + "/Downloads/Nearby/Trip/Beach.jpg"
        check("saved in Downloads › Nearby, its folder kept", os.path.exists(saved) and open(saved, "rb").read() == photo)
        bad = [p for p in [home + "/evil.sh", home + "/Downloads/evil.sh"] if os.path.exists(p)]
        check("a name with ../ can't leave the folder", not bad and os.path.exists(home + "/Downloads/Nearby/evil.sh") is False, bad)
        attrs = {a: os.getxattr(saved, a).decode() for a in os.listxattr(saved)}
        check("marked with where it came from", attrs.get("user.zirah.via") == "nearby" and attrs.get("user.zirah.saved-by") == "Nearby Share" and "Sam" in attrs.get("user.zirah.from", ""), attrs)
        hist = wait(lambda: [h for h in status()["history"] if h["dir"] == "in" and h.get("status") == "done"])
        check("the history has it", bool(hist), status()["history"][-1:])
        check("kept as a device you know", any(k["fingerprint"] == peer.fingerprint for k in status()["known"]), status()["known"])

    # ---- a damaged file: the checksum doesn't match (protocol 2.2: 422)
    call("SetMode", "known")
    call("SetAutoAccept", peer.fingerprint, "true")
    data = os.urandom(5000)
    fid, f = peer.offer("broken.bin", data)
    code, body, conn = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f}})
    check("a known device set to accept goes through without a card", code == 200 and not status()["asks"], (code, body))
    if code == 200:
        code, body, conn = peer.request("POST", "/api/localsend/v2/upload", data[:-1] + b"!", query={"sessionId": body["sessionId"], "fileId": fid, "token": body["files"][fid]}, conn=conn)
        check("a damaged file → 422 and it isn't kept", code == 422 and not os.path.exists(home + "/Downloads/Nearby/broken.bin"), (code, body))
        call("StopReceiving", "x")
    time.sleep(0.3)
    for s in status()["incoming"]:
        call("StopReceiving", s["id"])

    # ---- a photo under a random name (as iOS sends them) gets a dated one
    photo2 = os.urandom(3000)
    fid, f = peer.offer("3CCCE05C-5683-4438-A614-87E6718FA2BD.JPG", photo2, ftype="image/jpeg")
    f["metadata"] = {"modified": "2026-12-01T12:00:00Z"}
    code, body, conn = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f}})
    if code == 200:
        code, _, conn = peer.request("POST", "/api/localsend/v2/upload", photo2, query={"sessionId": body["sessionId"], "fileId": fid, "token": body["files"][fid]}, conn=conn)
    import glob
    named = wait(lambda: glob.glob(home + "/Downloads/Nearby/Photo 2026-12-01 *.jpg"))
    check("a random photo name becomes “Photo 2026-12-01 ….jpg”", bool(named) and open(named[0], "rb").read() == photo2, (code, os.listdir(home + "/Downloads/Nearby")))

    # ---- a text from the peer
    fid, f = peer.offer("x.txt", b"hello there", sha=False, ftype="text/plain")
    f["preview"] = "The spare keys are under the blue pot."
    code, body, conn = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f}})
    check("a message → 204 and it's kept in history", code == 204 and any(h.get("text", "").startswith("The spare keys") for h in status()["history"]), (code, body))

    # ---- no client certificate: never counted as a device you know
    fid, f = peer.offer("y.bin", b"y" * 10)
    code, body, conn = peer.request("POST", "/api/localsend/v2/prepare-upload", {"info": peer.info(), "files": {fid: f}}, client_cert=False)
    check("without its key shown, a known name isn't enough (403)", code == 403, (code, body))

    # ---- three wrong codes → 429
    call("SetMode", "everyone")
    stranger = Peer(home + "/peer3", alias="Hallway tablet", port=53420)
    codes = []
    for i in range(4):
        code, body, conn = stranger.request("POST", "/api/localsend/v2/prepare-upload", {"info": stranger.info(), "files": {fid: f}}, query={"pin": "11111%d" % i})
        codes.append(code)
    # One wrong code from this address earlier (the first peer, same machine): two more, then 429
    check("three wrong codes from an address, then 429", codes == [401, 401, 429, 429], codes)

    # ---- share by link: a page and files locked with the key in the link's # part
    import ctypes, urllib.request, base64
    sodium = ctypes.CDLL("libsodium.so.23")
    sodium.sodium_init()
    shared = home + "/Holiday.jpg"
    blob = os.urandom(2 * 1024 * 1024 + 123)
    open(shared, "wb").write(blob)
    why = call("ShareLink", "['" + shared + "']")
    check("a link opens on a trusted network", why == "", why)
    link = json.loads(call("Link"))
    check("the link carries a key in its # part", link.get("open") and "#k=" in link["url"] and len(link["qr"]) > 20, link.get("url"))
    if link.get("open"):
        url = link["url"]
        page, kpart = url.split("#k=")
        key = base64.urlsafe_b64decode(kpart + "=" * (-len(kpart) % 4))
        def opened(path):
            data = urllib.request.urlopen(page + path, timeout=10).read()
            nonce, box = data[:24], data[24:]
            out = ctypes.create_string_buffer(len(box) - 16)
            ok = sodium.crypto_secretbox_open_easy(out, box, ctypes.c_ulonglong(len(box)), nonce, key)
            return out.raw if ok == 0 else None
        html = urllib.request.urlopen(page, timeout=10).read().decode()
        check("the page is served, with the computer's name filled in", "Nearby Share" in html and "__NAME__" not in html)
        lst = opened("list")
        check("the list opens with the key", lst is not None and json.loads(lst)["files"][0]["name"] == "Holiday.jpg", lst)
        if lst:
            f = json.loads(lst)["files"][0]
            got = b"".join(opened("f/0/%d" % c) for c in range(f["chunks"]))
            check("the file comes in pieces and opens whole", got == blob and f["chunks"] == 3, (len(got), f["chunks"]))
        try:
            urllib.request.urlopen(page.replace("/l/", "/l/0") + "list", timeout=5)
            check("a wrong token is not found", False)
        except Exception as e:
            check("a wrong token is not found", "404" in str(e), e)
        call("StopLink")
        time.sleep(0.3)
        try:
            urllib.request.urlopen(page, timeout=5)
            check("Stop closes it", False)
        except Exception:
            check("Stop closes it", True)

    # ---- "By address…": found, nothing answering, LocalSend with Encryption off
    call("AddAddress", "127.0.0.1:%d" % peer.port)
    st = wait(lambda: status()["address"]["state"] in ("found", "failed") and status()["address"])
    check("a typed address that runs LocalSend is found", bool(st) and st["state"] == "found" and st["alias"] == peer.alias, st)
    call("AddAddress", "127.0.0.1:53999")
    st = wait(lambda: status()["address"]["state"] == "failed" and status()["address"])
    check("nothing on a typed address: 'isn't answering'", bool(st) and "isn’t answering" in st["why"], st)
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
    plain_seen = []
    class Plain(BaseHTTPRequestHandler):
        def log_message(self, *a): pass
        def do_GET(self):
            plain_seen.append((self.command, self.path))
            body = json.dumps({"alias": "Hot Strawberry", "version": "2.2", "deviceModel": "iPhone", "deviceType": "mobile",
                               "fingerprint": "AB" * 32, "download": False}).encode()
            self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
        do_POST = do_GET
    plain = ThreadingHTTPServer(("127.0.0.1", 53420), Plain)
    threading.Thread(target=plain.serve_forever, daemon=True).start()
    call("AddAddress", "127.0.0.1:53420")
    st = wait(lambda: status()["address"]["state"] == "failed" and status()["address"]["host"].endswith(":53420") and status()["address"])
    check("LocalSend without encryption is named and told what to change", bool(st) and "Encryption turned off" in st["why"] and "Hot Strawberry" in st["why"], st)
    check("…and in the clear it was only asked its name (GET /info)", plain_seen and all(m == "GET" and p.endswith("/info") for m, p in plain_seen), plain_seen)
    plain.shutdown()

    # ---- off: the door closes
    call("SetMode", "off")
    st = wait(lambda: not status()["listening"] and status())
    check("off closes the door", bool(st), status())
    try:
        peer.request("POST", "/api/localsend/v2/register", peer.info())
        check("nothing answers on 53317 when off", False)
    except Exception:
        check("nothing answers on 53317 when off", True)

    # ---- a network that isn't trusted: shut, until "Everyone here" opens it
    service.terminate()
    service.wait(5)
    service = subprocess.Popen([os.path.join(build, "nearby", "zirah-nearby-service")], env=dict(env, ZIRAH_NEARBY_ANY_NETWORK="untrusted"),
                               stdout=open(home + "/service.log", "a"), stderr=subprocess.STDOUT)
    wait(lambda: status()["network"]["id"])
    call("SetMode", "known")
    st = status()
    check("not trusted: 'devices you know' stays shut", st and not st["network"]["trusted"] and not st["listening"] and not st["hereUntil"], st)
    call("SetMode", "everyone")
    st = wait(lambda: status()["listening"] and status())
    check("not trusted: 'Everyone here' opens the door for its 10 minutes", st and abs(st["hereUntil"] - st["everyoneUntil"]) <= 2 and st["needsCode"], st or status())
    visitor = Peer(home + "/peer4", alias="Café tablet", port=53421)
    code, body, c = visitor.request("POST", "/api/localsend/v2/prepare-upload", {"info": visitor.info(), "files": {fid: f}})
    check("…and a device it doesn't know is asked for the code", code == 401 and body.get("message") == "PIN required", (code, body))
    code, body, c = visitor.request("POST", "/api/localsend/v2/register", visitor.info())
    check("…and this computer can be seen", code == 200, (code, body))
    call("SetMode", "known")
    st = wait(lambda: not status()["listening"] and status())
    check("'devices you know' shuts what 'Everyone here' opened", st and not st["hereUntil"], st or status())
    call("UseHere", 600)
    st = wait(lambda: status()["listening"] and status())
    call("SetMode", "known")
    check("'Use here' stays open with 'devices you know'", st and status()["listening"] and status()["hereUntil"], status())
finally:
    service.terminate()
    service.wait(5)
    print(open(home + "/service.log").read()[-2000:])
    shutil.rmtree(home, ignore_errors=True)

print("%d/%d passed" % (sum(1 for r in results if r), len(results)))
sys.exit(0 if all(results) else 1)
