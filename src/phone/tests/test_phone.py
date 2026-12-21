#!/usr/bin/env python3
"""Zirah Phone against a pretend Android phone (peer.py): the bridge and the
engine (a ZIRAH_PHONE_TESTING build) on a private session bus, the phone on
this computer's own addresses. Run by run-tests.sh."""
import base64
import json
import os
import subprocess
import sys
import time

import dbus
from cryptography import x509
from cryptography.x509.oid import NameOID

sys.path.insert(0, os.path.dirname(__file__))
from peer import Phone, verification_key  # noqa: E402

HOME = os.environ["HOME"]
ENGINE_CERT = os.path.join(HOME, ".local/share/zirah/phone/identity/certificate.pem")
passed = failed = 0


def check(ok, what):
    global passed, failed
    print(("ok    " if ok else "FAIL  ") + what, flush=True)
    if ok:
        passed += 1
    else:
        failed += 1
    return ok


class Caller:
    """One D-Bus connection playing a caller (the bridge's test build tells them apart by name)."""

    def __init__(self, who):
        self.bus = dbus.bus.BusConnection(os.environ["DBUS_SESSION_BUS_ADDRESS"])
        self.bus.request_name("org.zirah.TestAs." + who)
        self.obj = None

    def call(self, method, *args, raw=False):
        if self.obj is None:
            self.obj = self.bus.get_object("org.zirah.Phone", "/org/zirah/Phone")
        r = self.obj.Call(method, json.dumps(list(args)), dbus_interface="org.zirah.Phone1", timeout=40)
        if raw:
            return str(r)
        try:
            return json.loads(str(r)) if str(r) else None
        except ValueError:
            return str(r)

    def fails(self, method, *args):
        try:
            self.call(method, *args)
            return None
        except dbus.DBusException as e:
            return e.get_dbus_message() or e.get_dbus_name()


def wait(cond, timeout=8, step=0.2):
    end = time.time() + timeout
    while time.time() < end:
        try:
            v = cond()
            if v:
                return v
        except dbus.DBusException:
            pass
        time.sleep(step)
    return None


shell, own, lock, stranger = Caller("shell"), Caller("own"), Caller("lock"), Caller("none")

# ---- started ----
st = wait(lambda: own.call("Status"), 15)
check(st and st["name"] and st["store"] in ("keyring", "memory", "waiting"), "the bridge answers, the engine is behind it")
st = wait(lambda: (lambda s: s if s["store"] == "keyring" else None)(own.call("Status")), 10)
check(st is not None, "the message key came (the test key in place of the keyring)")
engine_pem = open(ENGINE_CERT).read()
engine_id = own.call("Status")["id"]
check(len(engine_id) == 32, "this computer has a 32-character device id")
check(stranger.fails("Status") is not None, "another program is refused")
check(own.fails("Cards") is not None and shell.call("Cards") == [], "only the shell reads the desktop's cards")
check(lock.fails("Threads", "x") is not None and lock.call("LockCounts") == [], "the lock screen gets counts only")

# ---- not looking: an unknown phone is refused ----
p = Phone(home=os.environ["PHONE_HOME"])
p.listen()
p.announce()
time.sleep(1.5)
check(p.peer_identity is None, "an unknown phone isn't connected to while nobody links one")

# ---- linking: discovery, the handshake, the key ----
own.call("Look", True)
p.announce()
check(wait(lambda: p.peer_identity is not None), "while linking, Zirah hears the phone and connects to it (UDP 1716 → TCP)")
check(p.pre_identity.get("targetDeviceId") == p.id and p.pre_identity.get("targetProtocolVersion") == 8, "before TLS it names the phone it wants (protocol 8)")
check("deviceName" in p.pre_identity and p.pre_identity["deviceName"] == "Zirah", "outside TLS only a plain name")
ident = p.peer_identity
check(ident["deviceId"] == engine_id and ident["protocolVersion"] == 8 and ident["deviceType"] in ("desktop", "laptop"), "inside TLS its full identity")
check(ident["deviceName"] == "Alex’s Zirah", "and its real name, inside TLS only (%s)" % ident["deviceName"])
check("kdeconnect.sms.messages" in ident["incomingCapabilities"] and "kdeconnect.sms.request" in ident["outgoingCapabilities"], "it takes texts and can send them")
check(p.peer_cert is not None and x509.load_der_x509_certificate(p.peer_cert).subject.get_attributes_for_oid(NameOID.COMMON_NAME)[0].value == engine_id,
      "its certificate's Common Name is its device id")
st = own.call("Status")
check(any(h["id"] == p.id for h in st["heard"]), "the phone shows in Link a phone")

ts = int(time.time())
p.send("kdeconnect.pair", {"pair": True, "timestamp": ts})
cards = wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "pair"])
want = verification_key(p.cert_der, p.peer_cert, ts)
check(cards and cards[0]["key"] == want, "the phone asks to pair: the card shows the key the phone shows (%s)" % want)
check(own.call("Status")["pending"][0]["key"] == want, "Phone's window shows it too")
own.call("AnswerPair", p.id, True)
check(p.expect("kdeconnect.pair", where=lambda b: b.get("pair") is True) is not None, "Pair: the phone hears yes")
st = own.call("Status")
ph = [x for x in st["phones"] if x["id"] == p.id]
check(ph and ph[0]["here"] and ph[0]["kind"] == "android", "Alex's phone is linked")
check(own.fails("AnswerPair", p.id, True) is not None, "a second yes to the same request (gone now) says so, and the window stays")
own.call("Look", False)

# What a linked phone is asked for at once
for t in ("kdeconnect.notification.request", "kdeconnect.sms.request_conversations", "kdeconnect.contacts.request_all_uids_timestamps",
          "kdeconnect.mpris.request", "kdeconnect.connectivity_report.request"):
    check(p.expect(t) is not None, "linked: it asks " + t.split("kdeconnect.")[1])

# ---- the phone's state ----
now = int(time.time() * 1000)
p.send("kdeconnect.battery", {"currentCharge": 64, "isCharging": False, "thresholdEvent": 0})
p.send("kdeconnect.connectivity_report", {"signalStrengths": {"1": {"networkType": "4G", "signalStrength": 3}}})
p.send("kdeconnect.mpris", {"playerList": ["Podcasts"]})
check(p.expect("kdeconnect.mpris.request", where=lambda b: b.get("requestNowPlaying")) is not None, "music: it asks what's playing")
p.send("kdeconnect.mpris", {"player": "Podcasts", "title": "Morning Notes, episode 112", "artist": "Podcasts", "isPlaying": True, "pos": 760000, "length": 2280000})
ph = wait(lambda: (lambda x: x if x and x[0]["battery"] == 64 and x[0]["media"].get("title") else None)([x for x in own.call("Status")["phones"] if x["id"] == p.id]))
check(ph and ph[0]["signal"]["1"]["type"] == "4G" and ph[0]["signal"]["1"]["bars"] == 3, "battery 64%, 4G, three bars")
check(ph and ph[0]["media"]["title"].startswith("Morning Notes") and ph[0]["media"]["isPlaying"], "what's playing on the phone")
own.call("Media", p.id, "PlayPause")
check(p.expect("kdeconnect.mpris.request", where=lambda b: b.get("action") == "PlayPause") is not None, "play/pause goes to the phone")

# ---- names (the phone's contacts, for names only) ----
p.send("kdeconnect.contacts.response_uids_timestamps", {"uids": ["1", "2", "3"], "1": 1, "2": 1, "3": 1})
r = p.expect("kdeconnect.contacts.request_vcards_by_uid")
check(r is not None and sorted(r["body"]["uids"]) == ["1", "2", "3"], "it asks for the vCards")
p.send("kdeconnect.contacts.response_vcards", {"uids": ["1", "2", "3"],
       "1": "BEGIN:VCARD\nVERSION:3.0\nFN:Sam Lee\nTEL:+44 7700 900123\nEND:VCARD\n",
       "2": "BEGIN:VCARD\nVERSION:3.0\nFN:Priya Shah\nTEL:+44 7700 900456\nEND:VCARD\n",
       "3": "BEGIN:VCARD\nVERSION:3.0\nFN:Leo Morgan\nTEL:07700 900321\nEND:VCARD\n"})

# ---- conversations ----
def sms(_id, tid, addrs, body, date, typ=1, read=1, attachments=None):
    m = {"_id": _id, "thread_id": tid, "addresses": [{"address": a} for a in addrs], "body": body, "date": date, "type": typ, "read": read, "sub_id": 1, "event": 1}
    if attachments:
        m["attachments"] = attachments
    return m

p.send("kdeconnect.sms.messages", {"version": 2, "messages": [
    sms(10, 1, ["+44 7700 900123"], "Yes! 7 at the usual place?", now - 3600_000, typ=2),
    sms(20, 2, ["+44 7700 900456", "07700 900321"], "Who's bringing dessert on Sunday?", now - 7200_000),
    sms(30, 3, ["+44 7700 900789"], "Your code is 449-120", now - 86400_000)]})
th = wait(lambda: (lambda t: t if len(t) == 3 else None)(own.call("Threads", p.id)))
check(th is not None and th[0]["id"] == "1", "three conversations, newest first")
check(th and th[0]["people"][0]["name"] == "Sam Lee", "names from the phone's contacts")
check(th and th[1]["group"] and len(th[1]["people"]) == 2, "a group conversation")

# A new text beside the latest one isn't the conversation: opening it still asks the phone
p.send("kdeconnect.sms.messages", {"version": 2, "messages": [sms(21, 2, ["+44 7700 900456", "07700 900321"], "I can bake something", now - 7000_000, typ=2)]})
wait(lambda: [x for x in own.call("Threads", p.id) if x["id"] == "2" and x["last"]["body"].startswith("I can")] or None)
own.call("Thread", p.id, "2", False)
r = p.expect("kdeconnect.sms.request_conversation")
check(r is not None and r["body"]["threadID"] == 2, "two messages aren't the history: opening that conversation still asks the phone for it")

t1 = own.call("Thread", p.id, "1", False)
r = p.expect("kdeconnect.sms.request_conversation")
check(r is not None and r["body"]["threadID"] == 1, "opening a conversation asks the phone for it")
p.send("kdeconnect.sms.messages", {"version": 2, "messages": [
    sms(8, 1, ["+44 7700 900123"], "Did you get the slides?", now - 90000_000),
    sms(9, 1, ["+44 7700 900123"], "Yes, all good. Thanks!", now - 89000_000, typ=2),
    sms(11, 1, ["+44 7700 900123"], "Look what we found at the lake!", now - 3000_000,
        attachments=[{"part_id": 77, "mime_type": "image/png", "unique_identifier": "PART_77", "encoded_thumbnail": ""}])]})
t1 = wait(lambda: (lambda t: t if len(t["messages"]) == 4 else None)(own.call("Thread", p.id, "1", False)))
check(t1 is not None and [m["body"][:3] for m in t1["messages"]] == ["Did", "Yes", "Yes", "Loo"], "the conversation in date order")

# A picture: fetched when opened, made safe inside the engine's walls
png = subprocess.run(["python3", "-c", "import zlib,struct,sys\n"
                      "w,h=40,30\nraw=b''.join(b'\\x00'+bytes([200,120,40])*w for _ in range(h))\n"
                      "def c(t,d): return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))\n"
                      "sys.stdout.buffer.write(b'\\x89PNG\\r\\n\\x1a\\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+c(b'IDAT',zlib.compress(raw))+c(b'IEND',b''))"],
                     capture_output=True).stdout
key = t1["messages"][3]["parts"][0]["key"] if t1 else "77|PART_77"
check(own.call("Picture", p.id, key) in ("", None), "a picture not here yet: asked for")
r = p.expect("kdeconnect.sms.request_attachment")
check(r is not None and r["body"]["part_id"] == 77 and r["body"]["unique_identifier"] == "PART_77", "it asks the phone for that part")
th_, res = p.send_with_payload("kdeconnect.sms.attachment_file", {"filename": "PART_77"}, png, engine_pem)
th_.join(10)
check(res.get("ok") and res.get("client_cert"), "the engine fetched it over TLS, showing its certificate")
pic = wait(lambda: own.call("Picture", p.id, key))
check(pic and base64.b64decode(pic)[:3] == b"\xff\xd8\xff", "the picture comes back as a fresh JPEG (not the phone's own bytes)")

# A new text: a card, with words only for the shell
p.send("kdeconnect.sms.messages", {"version": 2, "messages": [sms(12, 1, ["+44 7700 900123"], "See you at 6? I can pick you up", int(time.time() * 1000), read=0)]})
card = wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "text"])
check(card and card[0]["fromName"] == "Sam Lee" and card[0]["text"].startswith("See you at 6") and card[0]["canReply"], "a new text: a card with a reply field")
check(lock.call("LockCounts") == [{"phone": "Alex’s phone", "count": 1}], "the lock screen: \"1 from Alex's phone\", no words")

# Replying
own.call("Send", {"phone": p.id, "thread": "1", "text": "Meet there, I'll be on the bike"})
r = p.expect("kdeconnect.sms.request")
check(r is not None and r["body"]["messageBody"] == "Meet there, I'll be on the bike" and r["body"]["addresses"] == [{"address": "+44 7700 900123"}]
      and r["body"]["version"] == 2, "a reply goes to the phone to send from its SIM")
t1 = own.call("Thread", p.id, "1", False)
check(t1["messages"][-1]["status"] == "sending", "shown at once as sending")
p.send("kdeconnect.sms.messages", {"version": 2, "messages": [sms(13, 1, ["+44 7700 900123"], "Meet there, I'll be on the bike", int(time.time() * 1000), typ=2)]})
t1 = wait(lambda: (lambda t: t if t["messages"][-1].get("status", "") == "" else None)(own.call("Thread", p.id, "1", False)))
check(t1 and sum(1 for m in t1["messages"] if m["body"].startswith("Meet there")) == 1, "the phone's copy replaces the stand-in")
own.call("MarkRead", p.id, "1")
check(not [c for c in shell.call("Cards") if c["kind"] == "text"], "reading it clears its card")

# A new message to a group
own.call("Send", {"phone": p.id, "to": ["+44 7700 900456", "07700 900321"], "text": "I can bake something"})
r = p.expect("kdeconnect.sms.request")
check(r is not None and len(r["body"]["addresses"]) == 2, "a text to two people")

# ---- notifications ----
p.send("kdeconnect.notification", {"id": "0|com.example.chat|1", "appName": "Stellar Chat", "title": "Sam Lee", "text": "Running 10 min late, sorry!",
                                   "isClearable": True, "time": str(int(time.time() * 1000)), "requestReplyId": "r-1", "actions": ["Mark read"]})
card = wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "note"])
check(card and card[0]["app"] == "Stellar Chat" and card[0]["canReply"] and card[0]["actions"] == ["Mark read"], "a notification with reply and its own button")
own.call("Reply", p.id, "0|com.example.chat|1", "No worries, see you soon")
r = p.expect("kdeconnect.notification.reply")
check(r is not None and r["body"] == {"requestReplyId": "r-1", "message": "No worries, see you soon"}, "a reply goes back to the app")
own.call("Act", p.id, "0|com.example.chat|1", "Mark read")
check(p.expect("kdeconnect.notification.action", where=lambda b: b == {"key": "0|com.example.chat|1", "action": "Mark read"}) is not None, "its button")
own.call("Dismiss", p.id, "0|com.example.chat|1")
check(p.expect("kdeconnect.notification.request", where=lambda b: b.get("cancel") == "0|com.example.chat|1") is not None, "cleared here, cleared there")

own.call("SetApp", p.id, "Arcadia games", False)
p.send("kdeconnect.notification", {"id": "0|games|2", "appName": "Arcadia games", "title": "Your lives are full", "text": "Play now!",
                                   "time": str(int(time.time() * 1000))})
time.sleep(0.8)
check(not [c for c in shell.call("Cards") if c.get("app") == "Arcadia games"], "an app switched off is held back")
ph = [x for x in own.call("Status")["phones"] if x["id"] == p.id][0]
check(ph["today"]["apps"]["Arcadia games"] == [0, 1] and ph["today"]["apps"]["Stellar Chat"][0] == 1, "counted here (came through / held back)")

# ---- calls ----
p.send("kdeconnect.telephony", {"event": "ringing", "phoneNumber": "+44 7700 900123", "contactName": "Sam Lee"})
check(wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "call" and c["name"] == "Sam Lee"]), "Sam Lee is calling: a card")
own.call("Mute", p.id)
check(p.expect("kdeconnect.telephony.request_mute") is not None, "Mute ringer")
p.send("kdeconnect.telephony", {"event": "ringing", "phoneNumber": "+44 7700 900123", "isCancel": True})
check(wait(lambda: not [c for c in shell.call("Cards") if c["kind"] == "call"]), "the call card goes when it stops ringing")
p.send("kdeconnect.telephony", {"event": "missedCall", "phoneNumber": "+44 7700 900456"})
check(wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "missed" and c["name"] == "Priya Shah"]), "a missed call, named")
check(wait(lambda: own.call("Calls", p.id)), "and in the calls list")

# ---- ring, clipboard, files ----
own.call("Ring", p.id, True)
check(p.expect("kdeconnect.findmyphone.request") is not None, "Ring my phone")
own.call("Ring", p.id, False)
check(p.expect("kdeconnect.findmyphone.request") is not None, "Stop ringing (a second request)")

check(own.fails("Clipboard", "x") is not None, "only the shell says what was copied")
shell.call("Clipboard", "Trip plan: Friday 18:00")
r = p.expect("kdeconnect.clipboard")
check(r is not None and r["body"]["content"] == "Trip plan: Friday 18:00", "a copy here goes to the phone")
p.send("kdeconnect.clipboard", {"content": "4F9A gate code"})
card = wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "clipboard"])
check(card and card[0]["text"] == "4F9A gate code" and card[0]["chars"] == 14, "a copy on the phone: the shell gets it to put on the clipboard")
p.send("kdeconnect.clipboard", {"content": "Trip plan: Friday 18:00"})
time.sleep(0.5)
check(len([c for c in shell.call("Cards") if c["kind"] == "clipboard"]) == 1, "our own copy coming back isn't a new one")

data = os.urandom(200_000)
th_, res = p.send_with_payload("kdeconnect.share.request", {"filename": "../../.bashrc"}, data, engine_pem)
th_.join(10)
card = wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "file"])
dest = card[0]["path"] if card else ""
check(card and dest == os.path.join(HOME, "Downloads/Nearby/_.bashrc"), "a file from the app lands in Downloads › Nearby, its name made safe")
check(dest and open(dest, "rb").read() == data, "whole")
check(dest and os.getxattr(dest, "user.zirah.via") == b"phone" and os.getxattr(dest, "user.zirah.from").decode() == "Alex’s phone", "marked where it came from")
p.send("kdeconnect.share.request", {"url": "javascript:alert(1)"})
p.send("kdeconnect.share.request", {"url": "https://example.com/cottages/12"})
card = wait(lambda: [c for c in shell.call("Cards") if c["kind"] == "link"])
check(card and len(card) == 1 and card[0]["url"] == "https://example.com/cottages/12", "a link becomes a card (web links only)")

# ---- kept encrypted ----
time.sleep(2.5)
mdir = os.path.join(HOME, ".local/share/zirah/phone/messages")
files = [f for f in os.listdir(mdir) if f.endswith(".fxph")]
check(files and os.path.exists(os.path.join(mdir, "CACHEDIR.TAG")), "kept on disk, in a folder Backup leaves out (CACHEDIR.TAG)")
blob = b"".join(open(os.path.join(mdir, f), "rb").read() for f in files)
check(b"Dinner" not in blob and b"Sam Lee" not in blob and b"bike" not in blob and blob.startswith(b"FXPH1"), "encrypted: no words on the disk")
pics = [f for _, _, fs in os.walk(mdir) for f in fs if f.endswith(".fxph")]
check(len(pics) >= 2, "the picture is kept encrypted too")

# An old message: gone after 30 days
p.send("kdeconnect.sms.messages", {"version": 2, "messages": [sms(5, 4, ["+44 7700 900999"], "Old news", now - 45 * 86400_000)]})
wait(lambda: len(own.call("Threads", p.id)) == 4)
time.sleep(2)
subprocess.run(["pkill", "-x", "zirah-phone-en"])   # the bridge starts it again; its key comes back
th = wait(lambda: (lambda t: t if t and len(t) >= 3 else None)(own.call("Threads", p.id)), 20)
if not check(th and not any(t["id"] == "4" for t in th) and any(t["id"] == "1" for t in th), "after a restart: kept ones back, a 45-day-old one gone"):
    print("   threads now:", [(t["id"], t["last"]["body"][:20]) for t in (own.call("Threads", p.id) or [])], own.call("Status")["store"])

# ---- the phone again, and certificate pinning ----
check(wait(lambda: p.closed.is_set()), "the engine restarted: the phone's link dropped")
p.drain()
p2 = Phone(home=os.environ["PHONE_HOME"] + "-impostor", device_id=p.id, new_key=True)
try:
    p2.connect("127.0.0.1", own.call("Status")["port"], engine_id)
    impostor = wait(lambda: p2.closed.is_set(), 3)
except Exception:  # noqa: BLE001
    impostor = True
check(impostor, "the same device id with another key is refused (pinned certificate)")
time.sleep(1.2)
p.connect("127.0.0.1", own.call("Status")["port"], engine_id, engine_pem)
check(wait(lambda: [x for x in own.call("Status")["phones"] if x["id"] == p.id and x["here"]]), "the real phone connects in again (TLS server side, Zirah shows its key)")

# ---- what it shares ----
own.call("SetShare", p.id, "texts", False)
check(wait(lambda: p.closed.is_set()), "turning texts off links again")
p.drain()
p.closed.clear()
time.sleep(1.2)
p.connect("127.0.0.1", own.call("Status")["port"], engine_id, engine_pem)
check("kdeconnect.sms.messages" not in p.peer_identity["incomingCapabilities"], "and texts are no longer asked for")
check(own.call("Threads", p.id) == [], "the kept texts went with it")
p.send("kdeconnect.sms.messages", {"version": 2, "messages": [sms(99, 9, ["+1"], "x", int(time.time() * 1000), read=0)]})
time.sleep(0.6)
check(own.call("Threads", p.id) == [], "texts sent anyway are dropped")

# ---- unlinking ----
own.call("Unlink", p.id)
check(p.expect("kdeconnect.pair", where=lambda b: b.get("pair") is False) is not None, "Unlink tells the phone")
check(not own.call("Status")["phones"] and not [f for f in os.listdir(mdir) if f.endswith(".fxph")], "and forgets it, with its messages")

print("\n%d passed, %d failed" % (passed, failed))
sys.exit(1 if failed else 0)
