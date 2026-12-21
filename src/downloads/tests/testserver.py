#!/usr/bin/env python3
"""A web server for testing Zirah Downloads (not installed).

Every file is made up on the fly from its name, size and version, so any size
costs no disk. Each connection is held to a speed cap, the way a busy site or
a far-away server limits one connection, which is what pieces on several
connections get around.

  python3 testserver.py [--port 8765] [--rate 2]      rate: MB/s per connection

  /f/<name>?size=100M          the file (sizes: 500K, 100M, 2G...)
      &ranges=0                answers every request with the whole file (200)
      &rate=4                  this file's cap per connection, MB/s
      &v=2                     another version: other bytes, another ETag
      &maxconn=3               more than 3 at once for this file get 503
      &nolength=1              no Content-Length (and no ranges)
  /f/SHA256SUMS                checksums of the files asked for so far (when /config?sums=on)
  /config?sums=on|off|bad      SHA256SUMS: there, missing (404, the default), or wrong
  /go?to=<path>                a redirect (302) to path
  /stats                       requests and connections seen, as JSON (with the last 200 ranges asked for)
  /page?size=300M              a download page: a link to /f/zirah-test.raw.xz with its SHA-256 beside it
  /version?name=..&v=N         make <name> be version N from now on (the file "changes on its site")
"""
import argparse
import hashlib
import json
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

BLOCK = 1024 * 1024 + 7
LOCK = threading.Lock()
STATS = {"requests": 0, "ranged": 0, "busy": 0, "max_at_once": {}, "at_once": {}, "log": []}
VERSIONS = {}
SUMS = {}
FILES = {}
CONFIG = {"sums": "off"}
DEFAULT_RATE = 2.0


def parse_size(text):
    m = re.fullmatch(r"(\d+)([KMG]?)", text or "1M")
    if not m:
        return 1 << 20
    return int(m.group(1)) * {"": 1, "K": 1000, "M": 1000 ** 2, "G": 1000 ** 3}[m.group(2)]


_blocks = {}


def block_for(name, version):
    key = (name, version)
    if key not in _blocks:
        seed = hashlib.sha256(f"{name}:{version}".encode()).digest()
        out = bytearray()
        counter = 0
        while len(out) < BLOCK:
            out += hashlib.sha256(seed + counter.to_bytes(8, "big")).digest()
            counter += 1
        _blocks[key] = bytes(out[:BLOCK])
    return _blocks[key]


def content(name, version, start, end):
    """Bytes [start, end) of the file."""
    block = block_for(name, version)
    out = bytearray()
    pos = start
    while pos < end:
        off = pos % BLOCK
        n = min(BLOCK - off, end - pos)
        out += block[off:off + n]
        pos += n
    return bytes(out)


def checksum(name, version, size, algo="sha256"):
    key = (name, version, size, algo)
    if key not in SUMS:
        h = hashlib.new(algo)
        pos = 0
        while pos < size:
            n = min(8 << 20, size - pos)
            h.update(content(name, version, pos, pos + n))
            pos += n
        SUMS[key] = h.hexdigest()
    return SUMS[key]


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass

    def do_HEAD(self):
        self.handle_get(head=True)

    def do_GET(self):
        self.handle_get(head=False)

    def handle_get(self, head):
        url = urlparse(self.path)
        q = {k: v[-1] for k, v in parse_qs(url.query).items()}
        with LOCK:
            STATS["requests"] += 1
        if url.path == "/stats":
            return self.send_text(json.dumps(STATS), "application/json")
        if url.path == "/config":
            CONFIG.update({k: v for k, v in q.items() if k in CONFIG})
            return self.send_text(json.dumps(CONFIG) + "\n")
        if url.path == "/version":
            VERSIONS[q.get("name", "")] = q.get("v", "1")
            return self.send_text("ok\n")
        if url.path == "/page":
            size = parse_size(q.get("size", "300M"))
            name = q.get("name", "zirah-test.raw.xz")
            digest = checksum(name, VERSIONS.get(name, "1"), size)
            small = "release-notes.txt"
            html = f"""<!doctype html><html><head><meta charset="utf-8"><title>Zirah test downloads</title>
<style>body{{font:16px sans-serif;margin:40px}} td{{padding:10px 18px;border-top:1px solid #ddd}} code{{font-size:12px}}</style></head>
<body><h1>Zirah test downloads</h1><p>Pick a file.</p><table>
<tr><td><a id="big" href="/f/{name}?size={q.get('size','300M')}">{name}</a></td><td>{size/1e6:.0f} MB</td><td><code>{digest}</code></td></tr>
<tr><td><a id="small" href="/f/{small}?size=200K">{small}</a></td><td>0.2 MB</td><td></td></tr>
</table></body></html>"""
            return self.send_text(html, "text/html; charset=utf-8")
        if url.path == "/go":
            self.send_response(302)
            self.send_header("Location", q.get("to", "/"))
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if not url.path.startswith("/f/"):
            return self.send_text("not here\n", status=404)
        name = url.path[3:]
        size = parse_size(q.get("size"))
        if name in ("SHA256SUMS", "SHA512SUMS"):
            if CONFIG["sums"] == "off":
                return self.send_text("", status=404)
            algo = "sha256" if name == "SHA256SUMS" else "sha512"
            lines = []
            for fname, (fsize, ver) in list(FILES.items()):
                digest = checksum(fname, ver, fsize, algo)
                if CONFIG["sums"] == "bad":
                    digest = ("0" if digest[0] != "0" else "1") + digest[1:]
                lines.append(f"{digest}  {fname}")
            lines.append(f"{'ab' * (32 if algo == 'sha256' else 64)}  some-other-file.iso")
            return self.send_text("\n".join(lines) + "\n")
        if name.endswith((".sha256", ".sha256sum", ".sha512")):
            return self.send_text("", status=404)
        self.send_file(name, size, q, head)

    def send_text(self, text, ctype="text/plain", status=200):
        body = text.encode()
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_file(self, name, size, q, head):
        version = q.get("v") or VERSIONS.get(name, "1")
        FILES[name] = (size, version)
        etag = f'"{hashlib.sha1(f"{name}:{version}:{size}".encode()).hexdigest()[:16]}"'
        ranges = q.get("ranges", "1") == "1" and q.get("nolength") != "1"
        rate = float(q.get("rate", DEFAULT_RATE)) * 1e6
        maxconn = int(q.get("maxconn", "0"))
        key = name
        with LOCK:
            now = STATS["at_once"].get(key, 0) + 1
            if maxconn and now > maxconn:
                STATS["busy"] += 1
                busy = True
            else:
                busy = False
                STATS["at_once"][key] = now
                STATS["max_at_once"][key] = max(STATS["max_at_once"].get(key, 0), now)
        if busy:
            self.send_response(503)
            self.send_header("Retry-After", "2")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        try:
            start, end, status = 0, size, 200
            header = self.headers.get("Range")
            if_range = self.headers.get("If-Range")
            if ranges and header and (not if_range or if_range == etag):
                m = re.fullmatch(r"bytes=(\d+)-(\d*)", header.strip())
                if m:
                    first = int(m.group(1))
                    last = int(m.group(2)) if m.group(2) else size - 1
                    if first >= size:
                        self.send_response(416)
                        self.send_header("Content-Range", f"bytes */{size}")
                        self.send_header("Content-Length", "0")
                        self.end_headers()
                        return
                    start, end, status = first, min(last, size - 1) + 1, 206
                    with LOCK:
                        STATS["ranged"] += 1
                        STATS["log"] = (STATS["log"] + [[time.strftime("%H:%M:%S"), name, header, if_range or ""]])[-200:]
            self.send_response(status)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("ETag", etag)
            self.send_header("Last-Modified", "Tue, 01 Dec 2026 12:00:00 GMT")
            if ranges:
                self.send_header("Accept-Ranges", "bytes")
            if status == 206:
                self.send_header("Content-Range", f"bytes {start}-{end - 1}/{size}")
            if q.get("nolength") == "1":
                self.send_header("Connection", "close")
                self.close_connection = True
            else:
                self.send_header("Content-Length", str(end - start))
            self.end_headers()
            if head:
                return
            pos = start
            chunk = 64 * 1024
            began = time.monotonic()
            sent = 0
            while pos < end:
                n = min(chunk, end - pos)
                self.wfile.write(content(name, version, pos, pos + n))
                pos += n
                sent += n
                # Hold this connection to its cap
                ahead = sent / rate - (time.monotonic() - began)
                if ahead > 0:
                    time.sleep(ahead)
        except (BrokenPipeError, ConnectionResetError):
            pass
        finally:
            with LOCK:
                STATS["at_once"][key] = STATS["at_once"].get(key, 1) - 1


def main():
    global DEFAULT_RATE
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--rate", type=float, default=2.0, help="MB/s per connection")
    args = ap.parse_args()
    DEFAULT_RATE = args.rate
    server = ThreadingHTTPServer(("0.0.0.0", args.port), Handler)
    server.daemon_threads = True
    print(f"Zirah Downloads test server on :{args.port}, {args.rate} MB/s per connection", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
