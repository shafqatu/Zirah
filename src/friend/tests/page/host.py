#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Plays the desktop of the one who is helped, with the real zirah-friend-line,
so that the help page can be tried against it on one computer. Runs where the
line runs (the build VM):

    host.py LINE MEETING [--extra IP:PORT] [--picture FILE.ivf] [--say FIFO] [--seconds N]

LINE: zirah-friend-line, built with -tags friendtest. MEETING: a mailbox server
of our own (go/localmailbox/serve), ws://127.0.0.1:…/v1. What the line says goes
to standard output, one JSON object a line. Lines written into FIFO are messages
for the friend ({"t": "may", "may": "use", "len": 600}) or {"do": …} for the line.
By itself it lets the friend in, says yes to "ask" and to files."""
import argparse, hashlib, json, os, struct, subprocess, sys, threading, time

p = argparse.ArgumentParser()
p.add_argument("line"); p.add_argument("meeting")
p.add_argument("--extra", default=""); p.add_argument("--picture"); p.add_argument("--say"); p.add_argument("--seconds", type=int, default=600)
p.add_argument("--wait", type=float, default=2, help="seconds before the friend is let in")
p.add_argument("--may", default="point")
a = p.parse_args()
if not a.meeting.startswith("ws://127.0.0.1:"):
    sys.exit("host.py: only a mailbox server on this computer")

line = subprocess.Popen([a.line], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
lock = threading.Lock()
threading.Timer(a.seconds, line.kill).start()


def put(kind, body):
    with lock:
        line.stdin.write(struct.pack("<I", len(body) + 1) + kind + body)
        line.stdin.flush()


def tell(o): put(b"j", json.dumps(o).encode())
def say(m): tell({"do": "say", "m": m})
def log(o): print(json.dumps(o, ensure_ascii=False), flush=True)


def frames(path):
    data = open(path, "rb").read()
    at, out = struct.unpack_from("<H", data, 6)[0], []
    while at + 12 <= len(data):
        n = struct.unpack_from("<I", data, at)[0]
        out.append(data[at + 12:at + 12 + n])
        at += 12 + n
    return struct.unpack_from("<HH", data, 12), out


size, film = frames(a.picture) if a.picture else ((1280, 800), [])
fresh = threading.Event()


def show():
    began, i = time.monotonic(), 0
    while True:
        if fresh.is_set():   # the next whole picture
            fresh.clear()
            while film[i][0] & 1:
                i = (i + 1) % len(film)
        put(b"v", struct.pack("<I", int((time.monotonic() - began) * 1000)) + film[i])
        i = (i + 1) % len(film)
        time.sleep(0.1)


def let_in():
    time.sleep(a.wait)
    say({"t": "hello", "s": "Anna", "may": a.may})
    say({"t": "size", "x": size[0], "y": size[1]})
    if film:
        threading.Thread(target=show, daemon=True).start()


def listen():
    # open for writing too, so that it never ends between two messages
    with os.fdopen(os.open(a.say, os.O_RDWR), "r") as f:
        for l in iter(f.readline, ""):
            o = json.loads(l)
            tell(o) if "do" in o else say(o)


if a.say:
    threading.Thread(target=listen, daemon=True).start()
tell({"do": "host", "pictures": "teapot-lantern-anchor", "name": "Anna", "meeting": a.meeting, "finder": "", "lan": False, "port": 0, "seconds": 600, "extra": a.extra})
got = None
while True:
    head = line.stdout.read(4)
    if len(head) < 4:
        break
    body = line.stdout.read(struct.unpack("<I", head)[0])
    kind, body = body[:1], body[1:]
    if kind == b"f":
        got[1] += len(body)
        got[2].update(body)
        continue
    o = json.loads(body)
    log(o)
    if o["is"] == "linked":
        threading.Thread(target=let_in, daemon=True).start()
    elif o["is"] == "key":
        fresh.set()
    elif o["is"] == "said":
        m = o["m"]
        if m["t"] == "ask":
            threading.Timer(1.5, say, [{"t": "may", "may": "use", "len": 600}]).start()
        elif m["t"] == "give":
            say({"t": "may", "may": "point"})
        elif m["t"] == "file":
            got = [m, 0, hashlib.sha256()]
            threading.Timer(1.5, tell, [{"do": "file-yes", "id": m["id"], "len": m["len"]}]).start()
        elif m["t"] == "file-end":
            log({"file": got[0]["s"], "bytes": got[1], "of": got[0]["len"], "sha256": got[2].hexdigest()})
            say({"t": "file-done", "id": m["id"]})
os._exit(0)
