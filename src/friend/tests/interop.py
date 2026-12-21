#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-3.0-or-later
"""Zirah's line against Magic Wormhole's own program (Debian's magic-wormhole).

    interop.py LINE SERVE

LINE is zirah-friend-line, SERVE the local mailbox server of the tests
(go/localmailbox/serve). The line asks for help; Magic Wormhole's Python
library plays the friend, over that local server: the same code proves both,
its version note opens, and the connection's details arrive. Then once more
with a wrong code. Nothing here goes to the public server.
"""
import json, socket, struct, subprocess, sys, time

from twisted.internet import defer, reactor, task, threads
import wormhole

APP = "shafqatu.github.io/Zirah/help-v1"
line_path, serve_path = sys.argv[1:3]
with socket.socket() as s:
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
url = "ws://127.0.0.1:%d/v1" % port
server = subprocess.Popen([serve_path, "127.0.0.1:%d" % port])
time.sleep(0.5)


class Line:
    def __init__(self):
        self.p = subprocess.Popen([line_path], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.tell({"do": "host", "pictures": "teapot-lantern-anchor", "name": "Anna", "meeting": url, "seconds": 60})

    def tell(self, m):
        raw = json.dumps(m).encode()
        self.p.stdin.write(struct.pack("<IB", len(raw) + 1, ord("j")) + raw)
        self.p.stdin.flush()

    def until(self, what):
        while True:
            head = self.p.stdout.read(5)
            if len(head) < 5:
                raise SystemExit("the line ended before " + what)
            n, _ = struct.unpack("<IB", head)
            m = json.loads(self.p.stdout.read(n - 1))
            print("  line:", m)
            if m["is"] == what:
                return m


@defer.inlineCallbacks
def visit(pictures, right):
    line = Line()
    number = (yield threads.deferToThread(line.until, "code"))["number"]
    w = wormhole.create(APP, url, reactor, versions={"zirah-help": 1, "name": "Pat"})
    w.set_code(number + "-" + pictures)
    if right:
        versions = yield w.get_versions()
        print("  Magic Wormhole reads:", versions)
        assert versions == {"zirah-help": 1, "name": "Anna"}, versions
        assert (yield threads.deferToThread(line.until, "proved"))["name"] == "Pat"
        details = json.loads((yield w.get_message()))
        assert "a=fingerprint:sha-256" in details["sdp"], details
        print("  and the sealed details,", len(details["sdp"]), "characters")
        line.tell({"do": "end"})
        yield w.close()
    else:
        try:
            yield w.get_versions()
            raise SystemExit("a wrong code was taken")
        except wormhole.errors.WrongPasswordError:
            pass
        assert (yield threads.deferToThread(line.until, "over"))["why"] == "wrong"
        try:
            yield w.close()
        except wormhole.errors.WrongPasswordError:
            pass
    line.p.stdin.close()
    line.p.wait(10)


@defer.inlineCallbacks
def both(_):
    try:
        print("the right code")
        yield visit("teapot-lantern-anchor", True)
        print("a wrong code")
        yield visit("teapot-lantern-apple", False)
        print("interop: OK")
    finally:
        server.terminate()

task.react(both)
