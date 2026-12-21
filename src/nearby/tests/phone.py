#!/usr/bin/env python3
"""A pretend phone for manual tests against a running Zirah (peer.py underneath).

    phone.py send HOST[:PORT] FILE... [--pin CODE] [--text WORDS]   send files (or a text) to Zirah
    phone.py serve [PORT]                                           wait for Zirah to send here; print what comes
"""
import json, os, sys, time, tempfile, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from peer import Peer

home = os.environ.get("PHONE_HOME") or os.path.join(tempfile.gettempdir(), "nearby-phone")
cmd = sys.argv[1]
if cmd == "serve":
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 53418
    p = Peer(home, alias="Sam’s phone", port=port, reuse=True)
    p.serve()
    print("serving as", p.alias, "on", port, "key", p.fingerprint[:16], flush=True)
    seen = 0
    while True:
        time.sleep(0.5)
        while seen < len(p.received):
            name, data = p.received[seen]; seen += 1
            print("received", name, len(data), "bytes", hashlib.sha256(data).hexdigest()[:16], flush=True)
        for info in p.registered[:]:
            print("registered by", info.get("alias"), info.get("fingerprint", "")[:16], flush=True)
            p.registered.remove(info)
elif cmd == "send":
    target = sys.argv[2]
    host, _, port = target.partition(":")
    args = sys.argv[3:]
    pin = None; text = None; files = []
    while args:
        a = args.pop(0)
        if a == "--pin": pin = args.pop(0)
        elif a == "--text": text = args.pop(0)
        else: files.append(a)
    p = Peer(home, alias="Sam’s phone", reuse=True)
    offers = {}
    datas = {}
    for f in files:
        data = open(f, "rb").read()
        fid, o = p.offer(os.path.basename(f), data, ftype="image/jpeg" if f.lower().endswith(".jpg") else "application/octet-stream")
        offers[fid] = o; datas[fid] = data
    if text:
        fid, o = p.offer("x.txt", text.encode(), sha=False, ftype="text/plain"); o["preview"] = text; offers[fid] = o
    import http.client, ssl
    def conn():
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT); ctx.check_hostname = False; ctx.verify_mode = ssl.CERT_NONE
        ctx.load_cert_chain(p.cert, p.key)
        c = http.client.HTTPSConnection(host, int(port or 53317), context=ctx, timeout=120); c.connect(); return c
    c = conn()
    path = "/api/localsend/v2/prepare-upload" + ("?pin=" + pin if pin else "")
    c.request("POST", path, body=json.dumps({"info": p.info(), "files": offers}).encode(), headers={"Content-Type": "application/json"})
    r = c.getresponse(); body = r.read()
    print("prepare-upload:", r.status, body[:200].decode(errors="replace"), flush=True)
    if r.status == 200:
        res = json.loads(body)
        for fid, token in res["files"].items():
            c = conn()
            c.request("POST", "/api/localsend/v2/upload?sessionId=%s&fileId=%s&token=%s" % (res["sessionId"], fid, token), body=datas[fid])
            rr = c.getresponse(); rr.read()
            print("upload", offers[fid]["fileName"], rr.status, flush=True)
