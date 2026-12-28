#!/usr/bin/env python3
"""The other side of a Zirah Chat test: a plain Delta Chat core
(deltachat-rpc-server) run on another machine (the build VM), with a throwaway
profile on a chatmail relay, that answers what the test machine sends.

    other_side.py --core PATH --dir DIR [--join LINK] [--minutes N]

Prints one line per thing that happens, starting with a tag:
    INVITE <link>        its invitation (paste it into Zirah Chat's Add someone)
    JOINED <chat id>     after --join: the chat with the one who invited it
    GOT <chat> <text>    a message came; it answers "pong: <text>" and reacts 👍
    FILE <chat> <name> <bytes>   a file came; it answers "got <name>, <bytes> bytes"
    EV <kind> …          the core's other events worth seeing
A message "send me a picture" gets a small PNG back; "edit" gets a message
that is then edited; "bye" ends it. Nothing here asks for or prints a password.
"""
import argparse
import json
import os
import struct
import subprocess
import sys
import threading
import time
import zlib


class Core:
    def __init__(self, program, folder):
        env = dict(os.environ, DC_ACCOUNTS_PATH=folder, RUST_LOG="warn")
        self.p = subprocess.Popen([program], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env, text=True, bufsize=1)
        self.next = 1
        self.waiting = {}
        self.lock = threading.Lock()
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.p.stdout:
            try:
                o = json.loads(line)
            except ValueError:
                continue
            w = self.waiting.pop(o.get("id"), None)
            if w:
                w[1] = o
                w[0].set()

    def call(self, method, *params, timeout=300):
        with self.lock:
            rid = self.next
            self.next += 1
            w = [threading.Event(), None]
            self.waiting[rid] = w
            self.p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": rid, "method": method, "params": list(params)}) + "\n")
            self.p.stdin.flush()
        if not w[0].wait(timeout):
            raise RuntimeError(f"{method}: no answer in {timeout} s")
        if "error" in w[1]:
            raise RuntimeError(f"{method}: {w[1]['error'].get('message')}")
        return w[1].get("result")


def say(*words):
    print(*words, flush=True)


def tiny_png():
    # 64×40, the steel blue of the boards with a lighter band: a real picture for the bubble
    w, h = 64, 40
    rows = b"".join(b"\x00" + b"".join(bytes((30, 64, 110) if y < 14 or y > 26 else (120, 170, 220)) for _ in range(w)) for y in range(h))
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--core", required=True)
    a.add_argument("--dir", required=True)
    a.add_argument("--join")
    a.add_argument("--name", default="Test friend")
    a.add_argument("--minutes", type=float, default=60)
    o = a.parse_args()
    os.makedirs(o.dir, mode=0o700, exist_ok=True)
    core = Core(o.core, o.dir)
    ids = core.call("get_all_account_ids")
    acc = ids[0] if ids else core.call("add_account")
    if not core.call("is_configured", acc):
        core.call("set_config", acc, "displayname", o.name)
        say("EV Configuring (the relay that answers fastest)")
        core.call("init_transports", acc, None, timeout=600)
    addr = [t.get("addr") for t in core.call("list_transports", acc)]
    say("EV Relays", " ".join(a.split("@")[-1] for a in addr if a))
    core.call("start_io", acc)
    say("INVITE", core.call("get_chat_securejoin_qr_code", acc, None))
    if o.join:
        say("JOINED", core.call("secure_join", acc, o.join))

    end = time.time() + o.minutes * 60
    picture = os.path.join(o.dir, "steel.png")
    with open(picture, "wb") as f:
        f.write(tiny_png())
    while time.time() < end:
        for ev in core.call("get_next_event_batch", timeout=3600) or []:
            e = ev.get("event", {})
            kind = e.get("kind")
            if kind == "IncomingMsg":
                chat, mid = e.get("chatId"), e.get("msgId")
                m = core.call("get_message", acc, mid)
                full = core.call("get_basic_chat_info", acc, chat)
                if full.get("isContactRequest"):
                    core.call("accept_chat", acc, chat)
                core.call("markseen_msgs", acc, [mid])
                text = m.get("text") or ""
                if m.get("file"):
                    say("FILE", chat, m.get("fileName"), m.get("fileBytes"))
                    core.call("misc_send_text_message", acc, chat, f"got {m.get('fileName')}, {m.get('fileBytes')} bytes")
                else:
                    say("GOT", chat, text.replace("\n", " ⏎ "))
                core.call("send_reaction", acc, mid, ["👍"])
                low = text.strip().lower()
                if low == "bye":
                    core.call("misc_send_text_message", acc, chat, "bye!")
                    time.sleep(5)
                    return 0
                if low == "send me a picture":
                    core.call("send_msg", acc, chat, {"text": "here’s one", "viewtype": "Image", "file": picture, "filename": "steel.png"})
                elif low == "edit":
                    sent = core.call("misc_send_text_message", acc, chat, "this will change")
                    time.sleep(3)
                    core.call("send_edit_request", acc, sent, "this did change")
                elif text and not m.get("file"):
                    core.call("misc_send_text_message", acc, chat, f"pong: {text}")
            elif kind in ("SecurejoinInviterProgress", "SecurejoinJoinerProgress"):
                say("EV", kind, e.get("progress"))
            elif kind in ("ReactionsChanged", "MsgsNoticed", "MsgRead", "MsgDelivered", "MsgFailed", "IncomingReaction", "MsgDeleted"):
                say("EV", kind, e.get("chatId"), e.get("msgId"))
            elif kind == "Error":
                say("EV Error", e.get("msg"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
