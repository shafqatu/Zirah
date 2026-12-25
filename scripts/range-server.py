#!/usr/bin/env python3
"""A local web server for Zirah's update tests that answers byte ranges as
GitHub's release downloads do (docs/design.md, "Smaller updates"):
one range per request (206), several in one request refused (501), and,
with --redirect, every download sent on to a signed address that stops
working after --redirect-ttl seconds (403), as GitHub's does after 5 minutes,
or, with --redirect-uses N, after N requests (for tests: the same every run).

It listens on 127.0.0.1 only (a QEMU machine reaches it as 10.0.2.2) and
serves one folder read-only, never above it.

    range-server.py [--port 8000] [--directory DIR] [--redirect] [--redirect-ttl 300]
                    [--redirect-uses N] [--rate KBPS] [--control FILE] [--log FILE]

For tests, --control names a JSON file read before each request, to change
what the server does while a computer downloads:
    {"cut": 2000000}            close the connection after that many bytes of
                                each response (a download that breaks off)
    {"down": true}              refuse every connection (the server is away)
    {"corrupt": ["NAME"]}       flip one byte in every 4 KiB piece served of
                                those files (pieces that don't check out)
    {"rate": 500}               at most that many KB/s per response
    {"noranges": true}          answer every request with the whole file (200),
                                as a plain server that doesn't do ranges
    {"only": ["NAME"], ...}     cut, down, rate and noranges for those files
                                only (one download breaks off, the rest don't)
Every response is logged (--log, else stderr) as one line:
    TIME METHOD PATH STATUS RANGE BYTES_SENT
"""
import argparse
import email.utils
import json
import os
import posixpath
import re
import secrets
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ARGS = None
TOKENS = {}            # token -> [expiry, requests left (None: any)]
LOCK = threading.Lock()


def control():
    if not ARGS.control:
        return {}
    try:
        with open(ARGS.control) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def log(line):
    text = time.strftime("%H:%M:%S ") + line + "\n"
    with LOCK:
        if ARGS.log:
            with open(ARGS.log, "a") as f:
                f.write(text)
        else:
            sys.stderr.write(text)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "Zirah-range-server"

    def log_message(self, *a):
        pass

    def deny(self, code, why=b""):
        self.send_response(code)
        self.send_header("Content-Length", str(len(why)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(why)
        log(f"{self.command} {self.path} {code} - 0")

    def local_path(self, path):
        path = urllib.parse.unquote(urllib.parse.urlsplit(path).path)
        parts = [p for p in posixpath.normpath(path).split("/") if p and p not in (".", "..")]
        full = os.path.join(ARGS.directory, *parts)
        root = os.path.realpath(ARGS.directory)
        real = os.path.realpath(full)
        if real != root and not real.startswith(root + os.sep):
            return None
        return real

    def do_HEAD(self):
        self.serve()

    def do_GET(self):
        self.serve()

    def serve(self):
        c = control()
        only = c.get("only")
        if only is not None and posixpath.basename(urllib.parse.urlsplit(self.path).path) not in only:
            c = {"corrupt": c.get("corrupt")}
        if c.get("down"):
            self.close_connection = True
            self.connection.close()
            log(f"{self.command} {self.path} DOWN - 0")
            return
        path = self.path
        # GitHub-like: the address one asks for sends on to a signed one
        if ARGS.redirect:
            m = re.match(r"^/_signed/([0-9a-f]{32})(/.*)$", path)
            if m:
                with LOCK:
                    t = TOKENS.get(m.group(1), [0, None])
                    spent = t[1] is not None and t[1] <= 0
                    if t[1] is not None:
                        t[1] -= 1
                if time.time() > t[0] or spent:
                    return self.deny(403, b"Request has expired")
                path = m.group(2)
            else:
                f = self.local_path(path)
                if f is None or not os.path.isfile(f):
                    return self.deny(404)
                tok = secrets.token_hex(16)
                with LOCK:
                    TOKENS[tok] = [time.time() + ARGS.redirect_ttl, ARGS.redirect_uses or None]
                self.send_response(302)
                self.send_header("Location", f"/_signed/{tok}{path}")
                self.send_header("Content-Length", "0")
                self.end_headers()
                log(f"{self.command} {self.path} 302 - 0")
                return
        f = self.local_path(path)
        if f is None or not os.path.isfile(f):
            return self.deny(404)
        size = os.path.getsize(f)
        start, end, status = 0, size - 1, 200
        rng = None if c.get("noranges") else self.headers.get("Range")
        if rng:
            m = re.fullmatch(r"\s*bytes=(\d*)-(\d*)\s*", rng)
            if "," in rng:
                return self.deny(501, b"Multiple ranges are not supported")
            if not m or (m.group(1) == "" and m.group(2) == ""):
                return self.deny(416)
            if m.group(1) == "":
                start, end = max(0, size - int(m.group(2))), size - 1
            else:
                start = int(m.group(1))
                end = min(int(m.group(2)), size - 1) if m.group(2) else size - 1
            if start >= size or start > end:
                self.send_response(416)
                self.send_header("Content-Range", f"bytes */{size}")
                self.send_header("Content-Length", "0")
                self.end_headers()
                log(f"{self.command} {self.path} 416 {rng} 0")
                return
            status = 206
        length = end - start + 1
        self.send_response(status)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(length))
        self.send_header("Last-Modified", email.utils.formatdate(os.path.getmtime(f), usegmt=True))
        if status == 206:
            self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        self.end_headers()
        sent = 0
        if self.command == "GET":
            cut = int(c.get("cut") or 0)
            rate = float(c.get("rate") or ARGS.rate or 0) * 1000
            corrupt = os.path.basename(f) in (c.get("corrupt") or [])
            t0 = time.time()
            try:
                with open(f, "rb") as fh:
                    fh.seek(start)
                    left = length
                    while left > 0:
                        chunk = fh.read(min(65536, left))
                        if not chunk:
                            break
                        if corrupt:
                            b = bytearray(chunk)
                            base = start + sent
                            for i in range(len(b)):
                                if (base + i) % 4096 == 100:
                                    b[i] ^= 0xFF
                            chunk = bytes(b)
                        if cut and sent + len(chunk) > cut:
                            chunk = chunk[: max(0, cut - sent)]
                            self.wfile.write(chunk)
                            sent += len(chunk)
                            self.close_connection = True
                            self.wfile.flush()
                            self.connection.shutdown(2)
                            log(f"{self.command} {self.path} {status} {rng or '-'} {sent} CUT")
                            return
                        self.wfile.write(chunk)
                        sent += len(chunk)
                        left -= len(chunk)
                        if rate:
                            ahead = sent / rate - (time.time() - t0)
                            if ahead > 0:
                                time.sleep(ahead)
            except (BrokenPipeError, ConnectionResetError):
                log(f"{self.command} {self.path} {status} {rng or '-'} {sent} GONE")
                return
        log(f"{self.command} {self.path} {status} {rng or '-'} {sent}")


def main():
    global ARGS
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--port", type=int, default=8000)
    p.add_argument("--directory", default=".")
    p.add_argument("--redirect", action="store_true")
    p.add_argument("--redirect-ttl", type=float, default=300)
    p.add_argument("--redirect-uses", type=int, default=0, help="requests a signed address answers (0: any)")
    p.add_argument("--rate", type=float, default=0, help="KB/s per response")
    p.add_argument("--control")
    p.add_argument("--log")
    ARGS = p.parse_args()
    ARGS.directory = os.path.realpath(ARGS.directory)
    srv = ThreadingHTTPServer(("127.0.0.1", ARGS.port), Handler)
    srv.daemon_threads = True
    print(f"Serving {ARGS.directory} on http://127.0.0.1:{ARGS.port}/ (byte ranges; QEMU: http://10.0.2.2:{ARGS.port}/)", flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
