#!/usr/bin/env python3
"""A pretend Android phone for a running Zirah in QEMU (peer.py), from the Mac:
QEMU forwards a port of the Mac to the guest's 1716, and the guest reaches the
Mac (the phone's payloads) at 10.0.2.2. The phone connects in (as when it
heard Zirah announce itself), asks to pair, then behaves like a phone with
KDE Connect: battery, signal, music, names, conversations, a new text, a chat
notification with reply, a call, a copy. Everything Zirah sends is logged.

  qemu_phone.py PORT ENGINE_ID [--hold SECONDS] [--log FILE] [--home DIR]
"""
import argparse
import json
import os
import sys
import threading
import time
import zlib
import struct

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from peer import Phone  # noqa: E402

a = argparse.ArgumentParser()
a.add_argument("port", type=int)
a.add_argument("engine_id")
a.add_argument("--hold", type=int, default=900)
a.add_argument("--log", default="/tmp/qemu-phone.log")
a.add_argument("--home", default="/tmp/qemu-phone")
a.add_argument("--no-pair", action="store_true", help="already linked: just connect")
a.add_argument("--zirah-cert", help="Zirah's certificate (PEM), asked for and checked in TLS")
args = a.parse_args()
log = open(args.log, "a", buffering=1)


def say(*w):
    print(time.strftime("%H:%M:%S"), *w, file=log)
    print(time.strftime("%H:%M:%S"), *w, flush=True)


now = lambda: int(time.time() * 1000)  # noqa: E731


def sms(_id, tid, addrs, body, date, typ=1, read=1, attachments=None):
    m = {"_id": _id, "thread_id": tid, "addresses": [{"address": x} for x in addrs], "body": body, "date": date, "type": typ, "read": read, "sub_id": 1, "event": 1}
    if attachments:
        m["attachments"] = attachments
    return m


def png(w=320, h=200):
    raw = b"".join(b"\x00" + bytes([40 + x // 3 % 200, 130, 200 - y % 150]) * 1 for y in range(h) for x in range(w))
    raw = b"".join(b"\x00" + b"".join(bytes([60 + (x * 150) // w, 140 + (y * 80) // h, 210]) for x in range(w)) for y in range(h))
    c = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))  # noqa: E731
    return b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(raw)) + c(b"IEND", b"")


p = Phone(home=args.home, name="Alex’s phone")
say("phone", p.id, "connecting to localhost:%d for %s" % (args.port, args.engine_id))
zirah_pem = open(args.zirah_cert).read() if args.zirah_cert else None
p.connect("127.0.0.1", args.port, args.engine_id, zirah_pem)
say("linked over TLS; Zirah says it is", p.peer_identity.get("deviceName"), p.peer_identity.get("deviceType"))
if not args.no_pair:
    ts = int(time.time())
    p.send("kdeconnect.pair", {"pair": True, "timestamp": ts})
    from peer import verification_key
    say("asked to pair; the key on this phone:", verification_key(p.cert_der, p.peer_cert, ts))
    r = p.expect("kdeconnect.pair", timeout=240)
    if not r or not r["body"].get("pair"):
        say("not paired:", r)
        sys.exit(1)
    say("PAIRED")

# What a linked phone answers by itself
served = {}


def answer():
    while not p.closed.is_set():
        try:
            pk = p.packets.get(timeout=0.5)
        except Exception:  # noqa: BLE001
            continue
        t, b = pk["type"], pk["body"]
        say("<-", t, json.dumps(b, ensure_ascii=False)[:200])
        if t == "kdeconnect.sms.request_conversations":
            p.send("kdeconnect.sms.messages", {"version": 2, "messages": [
                sms(10, 1, ["+44 7700 900123"], "Yes! 7 at the usual place?", now() - 3600_000, typ=2),
                sms(20, 2, ["+44 7700 900111", "07700 900321"], "Look what we found at the lake!", now() - 3000_000,
                    attachments=[{"part_id": 77, "mime_type": "image/png", "unique_identifier": "PART_77", "encoded_thumbnail": ""}]),
                sms(30, 3, ["+44 7700 900456"], "On my way, 10 min", now() - 5400_000)]})
        elif t == "kdeconnect.sms.request_conversation":
            tid = b.get("threadID")
            msgs = {1: [sms(8, 1, ["+44 7700 900123"], "Did you get the slides?", now() - 90000_000),
                        sms(9, 1, ["+44 7700 900123"], "Yes, all good. Thanks!", now() - 89000_000, typ=2),
                        sms(11, 1, ["+44 7700 900123"], "Dinner on Friday still on?", now() - 4000_000)],
                    2: [sms(18, 2, ["07700 900321"], "Who’s bringing dessert on Sunday?", now() - 9000_000),
                        sms(19, 2, ["+44 7700 900111", "07700 900321"], "I can bake something", now() - 7000_000, typ=2)]}.get(tid, [])
            if msgs:
                p.send("kdeconnect.sms.messages", {"version": 2, "messages": msgs})
        elif t == "kdeconnect.sms.request_attachment":
            th, res = p.send_with_payload("kdeconnect.sms.attachment_file", {"filename": b.get("unique_identifier", "")}, png(), zirah_pem)
            threading.Thread(target=lambda: (th.join(15), say("picture served:", res)), daemon=True).start()
        elif t == "kdeconnect.sms.request":
            say("SENT FROM THE PHONE:", b.get("messageBody"), "to", b.get("addresses"))
            p.send("kdeconnect.sms.messages", {"version": 2, "messages": [sms(int(time.time()) % 100000, 1, [x["address"] for x in b.get("addresses", [])],
                                                                             b.get("messageBody", ""), now(), typ=2)]})
        elif t == "kdeconnect.contacts.request_all_uids_timestamps":
            p.send("kdeconnect.contacts.response_uids_timestamps", {"uids": ["1", "2", "3", "4"], "1": 1, "2": 1, "3": 1, "4": 1})
        elif t == "kdeconnect.contacts.request_vcards_by_uid":
            p.send("kdeconnect.contacts.response_vcards", {"uids": ["1", "2", "3", "4"],
                   "1": "BEGIN:VCARD\nVERSION:3.0\nFN:Sam Lee\nTEL:+44 7700 900123\nEND:VCARD\n",
                   "2": "BEGIN:VCARD\nVERSION:3.0\nFN:Priya Shah\nTEL:+44 7700 900456\nEND:VCARD\n",
                   "3": "BEGIN:VCARD\nVERSION:3.0\nFN:Mum\nTEL:+44 7700 900111\nEND:VCARD\n",
                   "4": "BEGIN:VCARD\nVERSION:3.0\nFN:Leo Morgan\nTEL:07700 900321\nEND:VCARD\n"})
        elif t == "kdeconnect.mpris.request" and b.get("requestPlayerList"):
            p.send("kdeconnect.mpris", {"playerList": ["Podcasts"]})
        elif t == "kdeconnect.mpris.request" and b.get("requestNowPlaying"):
            p.send("kdeconnect.mpris", {"player": "Podcasts", "title": "Morning Notes, episode 112", "artist": "Northwind Radio", "isPlaying": True})
        elif t == "kdeconnect.connectivity_report.request":
            p.send("kdeconnect.connectivity_report", {"signalStrengths": {"1": {"networkType": "4G", "signalStrength": 3}}})
        elif t == "kdeconnect.notification.request" and b.get("request"):
            p.send("kdeconnect.notification", {"id": "0|com.example.ledger|4", "appName": "Pocket Ledger", "title": "Card payment", "text": "£12.40 at Corner Café",
                                               "isClearable": True, "time": str(now() - 2400_000), "silent": True})


threading.Thread(target=answer, daemon=True).start()
p.send("kdeconnect.battery", {"currentCharge": 64, "isCharging": False, "thresholdEvent": 0})
time.sleep(6)
say("a new text from Sam Lee")
p.send("kdeconnect.sms.messages", {"version": 2, "messages": [sms(12, 1, ["+44 7700 900123"], "See you at 6? I can pick you up", now(), read=0)]})
time.sleep(3)
say("a chat notification with reply")
p.send("kdeconnect.notification", {"id": "0|com.example.chat|1", "appName": "Stellar Chat", "title": "Jordan Kim", "text": "Can you send me the deck before Monday?",
                                   "isClearable": True, "time": str(now()), "requestReplyId": "r-1", "actions": ["Mark read"]})
end = time.time() + args.hold
step = 0
while time.time() < end and not p.closed.is_set():
    time.sleep(1)
    step += 1
    if step == 60:
        say("Sam Lee is calling")
        p.send("kdeconnect.telephony", {"event": "ringing", "phoneNumber": "+44 7700 900123", "contactName": "Sam Lee"})
    if step == 90:
        p.send("kdeconnect.telephony", {"event": "ringing", "phoneNumber": "+44 7700 900123", "isCancel": True})
        p.send("kdeconnect.telephony", {"event": "missedCall", "phoneNumber": "+44 7700 900123", "contactName": "Sam Lee"})
    if step == 100:
        say("a copy on the phone")
        p.send("kdeconnect.clipboard", {"content": "Gate code 4471, flat 3"})
say("done; the link", "dropped" if p.closed.is_set() else "still up")
