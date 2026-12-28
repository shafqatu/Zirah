#!/usr/bin/env python3
# A stand-in for deltachat-rpc-server in the unit tests: JSON-RPC 2.0, one
# object per line on stdin/stdout. Knows a handful of methods and hands out one
# event (IncomingMsg) after "misc_send_text_message", the way the core would
# when the other side answers.
import json, sys, threading, queue

events = queue.Queue()
accounts = []
out_lock = threading.Lock()

def send(obj):
    with out_lock:
        sys.stdout.write(json.dumps(obj) + "\n")
        sys.stdout.flush()

def answer(req):
    m, p, rid = req.get("method"), req.get("params") or [], req.get("id")
    if m == "get_next_event_batch":
        ev = events.get()
        if ev is None:
            return
        send({"jsonrpc": "2.0", "id": rid, "result": [ev]})
        return
    if m == "start_io_for_all_accounts":
        r = None
    elif m == "set_stock_strings":
        # the core takes {"number": "text"}; a key that isn't a number is refused
        if not isinstance(p[0], dict) or not all(k.isdigit() and isinstance(v, str) for k, v in p[0].items()):
            send({"jsonrpc": "2.0", "id": rid, "error": {"code": -32602, "message": "bad stock strings"}})
            return
        r = None
    elif m == "get_all_account_ids":
        r = accounts
    elif m == "add_account":
        accounts.append(len(accounts) + 1)
        r = accounts[-1]
    elif m == "get_fresh_msgs":
        r = [7, 8]
    elif m == "misc_send_text_message":
        events.put({"contextId": p[0], "event": {"kind": "IncomingMsg", "chatId": p[1], "msgId": 99}})
        r = 42
    elif m == "echo":
        r = p
    elif m == "big":
        r = "x" * int(p[0])
    else:
        send({"jsonrpc": "2.0", "id": rid, "error": {"code": -32601, "message": "no such method: %s" % m}})
        return
    send({"jsonrpc": "2.0", "id": rid, "result": r})

for line in sys.stdin:
    line = line.strip()
    if not line:
        continue
    req = json.loads(line)
    # Event batches wait in a thread, as the core's long poll does
    if req.get("method") == "get_next_event_batch":
        threading.Thread(target=answer, args=(req,), daemon=True).start()
    else:
        answer(req)
events.put(None)
