#!/usr/bin/env python3
"""Made-up data for the Phone window's headless renders (render.sh): two
linked phones, conversations, notifications, calls. sample.py PAGE > FILE"""
import json
import sys
import time

page = sys.argv[1] if len(sys.argv) > 1 else "messages"
now = int(time.time() * 1000)
H, D = 3600_000, 86400_000
today0 = now - (now % D)


def msg(i, body, date, out=False, frm="", parts=None, status=""):
    m = {"id": str(i), "out": out, "from": frm, "body": body, "date": date, "read": True, "status": status}
    if parts:
        m["parts"] = parts
    return m


android = {"id": "a1", "kind": "android", "name": "Alex’s phone", "model": "phone", "linkedAt": int((now - 2 * D) / 1000), "here": True,
           "since": now - 3 * H, "battery": 64, "charging": False, "signal": {"1": {"type": "4G", "bars": 3}},
           "media": {"player": "Podcasts", "title": "Morning Notes, episode 112", "artist": "Northwind Radio", "isPlaying": True},
           "ringing": page == "ringing", "unread": 2, "notes": 5,
           "shares": {"texts": True, "notifications": True, "names": True, "battery": True, "ring": True, "music": True, "clipboard": True, "calls": True, "files": True},
           "apps": {"Stellar Chat": True, "Messages (RCS)": True, "Huddle Meet": True, "Pocket Ledger": True, "Arcadia games": False, "Bank (made up)": True},
           "today": {"apps": {"Stellar Chat": [23, 0], "Messages (RCS)": [9, 0], "Huddle Meet": [7, 0], "Pocket Ledger": [4, 0], "Arcadia games": [0, 31], "Bank (made up)": [2, 0]}},
           "batteryToday": [[now - (18 - h) * H, max(20, 100 - h * 5 + (12 if h > 13 else 0)), h > 13] for h in range(0, 19)],
           "iphone": {}}
iphone = {"id": "bt:A4:83:E7:12:34:56", "kind": "iphone", "name": "Alex’s iPhone", "model": "iPhone", "linkedAt": int((today0 + 9 * H + 12 * 60_000) / 1000),
          "here": True, "since": today0 + 9 * H + 12 * 60_000, "battery": -1, "unread": 1, "notes": 3,
          "shares": {"texts": True, "notifications": True, "names": True, "calls": True},
          "apps": {"Huddle Meet": True, "Pocket Ledger": True, "Stellar Chat": True}, "today": {"apps": {"Huddle Meet": [3, 0], "Pocket Ledger": [2, 0], "Stellar Chat": [6, 0]}},
          "iphone": {"bt": True, "paired": True, "map": page != "iphone-away", "ancs": page != "iphone-switches", "mapSince": today0 + 9 * H}}
if page == "iphone-away":
    iphone["iphone"]["gone"] = today0 + 14 * H + 5 * 60_000
phones = [android, iphone]
# This computer's Bluetooth on "Link an iPhone": iphone-pair is on and visible;
# -texts too old for notifications, -hidden on but not visible (its two minutes
# ran out), -off, -none (no adapter), -asking (BlueZ hasn't answered yet)
pairing = page.startswith("iphone-pair")
bluetooth = {"iphone-pair-texts": {"present": True, "on": True, "visible": True, "notes": False},
             "iphone-pair-hidden": {"present": True, "on": True, "visible": False, "notes": True},
             "iphone-pair-off": {"present": True, "on": False, "visible": False, "notes": True},
             "iphone-pair-none": {"present": False, "on": False, "visible": False, "notes": False},
             "iphone-pair-asking": {}}.get(page, {"present": True, "on": True, "visible": pairing, "notes": True})
status = {"name": "Alex’s Zirah", "btName": "Alex’s Zirah", "id": "c04d1e77a9f02b637f3a91c24b0ed512", "port": 1716, "keep": "30days", "store": "keyring",
          "kept": {"messages": 412, "pictures": 24, "names": 212, "bytes": 3_100_000, "pictureBytes": 1_400_000, "oldest": now - 29 * D},
          "looking": page.startswith("android"), "bluetooth": bluetooth, "visibleUntil": now + 112_000 if bluetooth.get("visible") else 0,
          "heard": [{"id": "e6cfbf7960d240a68c074cf5f3cd0f00", "name": "Alex’s phone", "address": "192.168.1.24", "connected": True}] if page == "android-app" else [],
          "pending": [{"id": "e6cfbf7960d240a68c074cf5f3cd0f00", "name": "Alex’s phone", "key": "4F9AC21E", "theyAsked": True, "at": now}] if page == "android-key" else [],
          "iphones": [{"address": "A4:83:E7:12:34:57", "name": "Sam’s iPhone", "paired": True, "connected": True, "apple": True}] if pairing and bluetooth.get("on") else [],
          "network": {"id": "wlan0/aa", "name": "Home", "trusted": True, "open": True, "why": "trusted"},
          "hotspots": [{"network": "wlan0/ph", "phone": "a1", "name": "Alex’s phone", "at": int((now - 2 * D) / 1000)}],
          "phones": [] if page in ("answer", "works-before", "android-app", "android-key") or pairing else phones}
if page in ("android-allow",):
    status["phones"] = [android]

threads_a = [
    {"id": "1", "people": [{"number": "+44 7700 900123", "name": "Sam Lee"}], "group": False, "unread": 1, "last": {"body": "See you at 6? I can pick you up", "date": now - 8 * 60_000, "out": False}},
    {"id": "2", "people": [{"number": "+44 7700 900111", "name": "Mum"}, {"number": "07700 900321", "name": "Leo Morgan"}], "group": True, "unread": 1,
     "last": {"body": "", "pictures": 1, "date": now - 52 * 60_000, "out": False}},
    {"id": "3", "people": [{"number": "+44 7700 900456", "name": "Priya Shah"}], "group": False, "unread": 0, "last": {"body": "On my way, 10 min", "date": now - 95 * 60_000, "out": False}},
    {"id": "4", "people": [{"number": "Northwind", "name": "Northwind Parcels"}], "group": False, "unread": 0, "last": {"body": "Your parcel arrives tomorrow 8–12", "date": now - D, "out": False}},
    {"id": "5", "people": [{"number": "+44 7700 900789", "name": "Jordan Kim"}], "group": False, "unread": 0, "last": {"body": "Thanks for the notes!", "date": now - 2 * D, "out": False}},
    {"id": "6", "people": [{"number": "+44 7700 900789", "name": ""}], "group": False, "unread": 0, "last": {"body": "Your code is 449-120", "date": now - 3 * D, "out": False}},
    {"id": "7", "people": [{"number": "+44 7700 900111", "name": "Mum"}], "group": False, "unread": 0, "last": {"body": "Call me later x", "date": now - 4 * D, "out": False}}]
threads_i = [
    {"id": "i900123", "people": [{"number": "+44 7700 900123", "name": "Sam Lee"}], "group": False, "unread": 1, "last": {"body": "See you at 6? I can pick you up", "date": now - 8 * 60_000, "out": False, "kind": "imessage"}},
    {"id": "i900456", "people": [{"number": "+44 7700 900456", "name": "Priya Shah"}], "group": False, "unread": 0, "last": {"body": "On my way, 10 min", "date": now - 95 * 60_000, "out": False}},
    {"id": "i900111", "people": [{"number": "+44 7700 900111", "name": "Mum"}], "group": False, "unread": 0, "last": {"body": "Call me later x", "date": today0 + 11 * H + 40 * 60_000, "out": False, "kind": "imessage"}}]
thread_sam = {"id": "1", "people": [{"number": "+44 7700 900123", "name": "Sam Lee"}], "group": False, "messages": [
    msg(1, "Did you get the slides?", now - D - 5 * H, frm="+44 7700 900123"),
    msg(2, "Yes, all good. Thanks!", now - D - 5 * H + 120_000, out=True),
    msg(3, "Dinner on Friday still on?", now - 50 * 60_000, frm="+44 7700 900123"),
    msg(4, "Yes! 7 at the usual place?", now - 45 * 60_000, out=True),
    msg(5, "Perfect. See you at 6? I can pick you up", now - 9 * 60_000, frm="+44 7700 900123"),
    msg(6, "Or meet there, whatever’s easier", now - 8 * 60_000, frm="+44 7700 900123")]}
thread_group = {"id": "2", "people": [{"number": "+44 7700 900111", "name": "Mum"}, {"number": "07700 900321", "name": "Leo Morgan"}], "group": True, "messages": [
    dict(msg(1, "Who’s bringing dessert on Sunday?", now - 3 * H, frm="07700 900321"), fromName="Leo Morgan"),
    msg(2, "I can bake something", now - 2 * H, out=True),
    dict(msg(3, "Look what we found at the lake!", now - 52 * 60_000, frm="+44 7700 900111", parts=[{"key": "77|PART_77", "mime": "image/jpeg"}]), fromName="Mum")]}
thread_i = {"id": "i900123", "people": [{"number": "+44 7700 900123", "name": "Sam Lee"}], "group": False, "messages": [
    msg(1, "Dinner on Friday still on?", today0 + 13 * H + 20 * 60_000, frm="+44 7700 900123"),
    msg(2, "Yes! 7 at the usual place?", today0 + 13 * H + 41 * 60_000, out=True, status="sent"),
    msg(3, "Great, see you there", today0 + 13 * H + 58 * 60_000, frm="+44 7700 900123")]}
notes_a = [
    {"id": "n1", "app": "Stellar Chat", "title": "Sam Lee", "text": "Running 10 min late, sorry!", "time": now - 60_000, "replyId": "r1", "clearable": True, "actions": []},
    {"id": "n2", "app": "Messages (RCS chat)", "title": "Priya Shah", "text": "Are you coming to the book club tonight?", "time": now - 2 * 60_000, "replyId": "r2", "clearable": True, "actions": []},
    {"id": "n3", "app": "Huddle Meet", "title": "Stand-up starts in 5 minutes", "text": "Northwind team · 18:55", "time": now - 12 * 60_000, "clearable": True, "actions": ["Open on phone", "Dismiss"]},
    {"id": "n4", "app": "Pocket Ledger", "title": "Card payment", "text": "£12.40 at Corner Café", "time": now - 40 * 60_000, "clearable": True, "actions": []},
    {"id": "n5", "app": "Bank (made up)", "title": "Sign-in code", "text": "", "hidden": True, "time": now - H, "clearable": True, "actions": []}]
notes_i = [
    {"id": "ios:1", "app": "Huddle Meet", "title": "Stand-up starts in 5 minutes", "text": "Northwind team · 18:45", "time": now - 5 * 60_000, "clearable": True, "positive": False, "negative": True, "negativeLabel": "Clear"},
    {"id": "ios:2", "app": "Pocket Ledger", "title": "Card payment", "text": "£4.20 at Corner Café", "time": now - 30 * 60_000, "clearable": True}]
calls_a = [{"date": now - 3 * H, "event": "missed", "number": "+44 7700 900456", "name": "Priya Shah"},
           {"date": now - D, "event": "answered", "number": "+44 7700 900123", "name": "Sam Lee"},
           {"date": now - 2 * D, "event": "answered", "number": "+44 7700 900111", "name": "Mum"}]

# The shell's cards (shell pictures): newest last, as the service lists them
cards = {
    "shell-bar": [{"id": "c1", "kind": "text", "phone": "a1", "phoneName": "Alex’s phone", "thread": "1", "from": "+44 7700 900123", "fromName": "Sam Lee",
                   "text": "See you at 6? I can pick you up", "canReply": True, "at": now - 60_000}],
    "shell-cards": [{"id": "c2", "kind": "note", "phone": "a1", "phoneName": "Alex’s phone", "app": "Stellar Chat", "title": "Jordan Kim", "text": "Can you send me the deck before Monday?",
                     "canReply": True, "actions": [], "at": now - 120_000},
                    {"id": "c1", "kind": "text", "phone": "a1", "phoneName": "Alex’s phone", "thread": "1", "from": "+44 7700 900123", "fromName": "Sam Lee",
                     "text": "See you at 6? I can pick you up", "canReply": True, "at": now - 60_000}],
    "shell-iphone": [{"id": "c3", "kind": "note", "phone": "bt:A4:83:E7:12:34:56", "phoneName": "Alex’s iPhone", "app": "Huddle Meet", "title": "Stand-up starts in 5 minutes",
                      "text": "Northwind team · 18:45", "iphone": True, "negativeLabel": "Clear", "at": now - 60_000},
                     {"id": "c4", "kind": "text", "phone": "bt:A4:83:E7:12:34:56", "phoneName": "Alex’s iPhone", "thread": "i900456", "from": "+44 7700 900456", "fromName": "Priya Shah",
                      "text": "Are you coming to the book club tonight?", "canReply": True, "iphone": True, "at": now - 30_000}],
    "shell-call": [{"id": "c5", "kind": "call", "phone": "bt:A4:83:E7:12:34:56", "phoneName": "Alex’s iPhone", "name": "Sam Lee", "number": "", "answer": True, "decline": True, "at": now},
                   {"id": "c6", "kind": "call", "phone": "a1", "phoneName": "Alex’s phone", "name": "Sam Lee", "number": "+44 7700 900123", "canMute": True, "at": now}],
    "shell-clipboard": [{"id": "c7", "kind": "clipboard", "phone": "a1", "phoneName": "Alex’s phone", "chars": 18, "at": now}],
    "shell-pair": [{"id": "c8", "kind": "pair", "phone": "e6cf", "name": "Alex’s phone", "key": "4F9AC21E", "at": now},
                   {"id": "c9", "kind": "hotspot", "phone": "a1", "phoneName": "Alex’s phone", "network": "wlan0/ph", "networkName": "Alex’s phone", "at": now}],
    "shell-reply": [{"id": "c1", "kind": "text", "phone": "a1", "phoneName": "Alex’s phone", "thread": "1", "from": "+44 7700 900123", "fromName": "Sam Lee",
                     "text": "See you at 6? I can pick you up", "canReply": True, "at": now - 60_000}],
}.get(page, [])
if page.startswith("shell"):
    status["phones"] = phones
current = {"iphone-messages": iphone["id"], "iphone-away": iphone["id"], "iphone-switches": iphone["id"], "iphone-done": iphone["id"]}.get(page, android["id"])
pg = {"answer": "answer", "works": "works", "works-before": "works", "android-app": "link", "android-key": "link", "android-allow": "link",
      "iphone-switches": "link", "iphone-done": "link", "messages": "messages", "group": "messages", "iphone-messages": "messages",
      "iphone-away": "messages", "new": "messages", "notifications": "notifications", "calls": "calls", "phone": "phone", "ringing": "phone"}.get(page, "link" if pairing else "messages")
step = "iphone-pair" if pairing else page if page.startswith("android-") or page in ("iphone-switches", "iphone-done") else ""
print(json.dumps({
    "status": status, "current": current, "page": pg, "step": step, "sheet": "new" if page == "new" else "",
    "threadId": {"group": "2", "iphone-messages": "i900123", "iphone-away": "i900123"}.get(page, "1"),
    "threads": {android["id"]: threads_a, iphone["id"]: threads_i},
    "thread": {android["id"]: {"1": thread_sam, "2": thread_group}, iphone["id"]: {"i900123": thread_i}},
    "notes": {android["id"]: notes_a, iphone["id"]: notes_i},
    "calls": {android["id"]: calls_a, iphone["id"]: []},
    "names": [{"name": "Priya Shah", "number": "+44 7700 900456"}, {"name": "Priya Shah (work)", "number": "+44 20 7946 0321"}],
    "cards": cards, "replying": "c1" if page == "shell-reply" else "",
}))
