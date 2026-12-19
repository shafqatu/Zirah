#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-or-later
// The meeting point (meeting.js) on any computer with Node, with nothing else to install:
//
//   serve.mjs [ADDRESS:]PORT [--page https://PAGE ...] [--folder FOLDER]
//
// It speaks plain HTTP: for others it belongs behind a web server that does the certificate
// (and then --behind, to believe its X-Forwarded-For). --page: web pages that may ask, besides
// those of this computer. --folder: serves the files in it too (to try the help page with).
// Everything is in memory.
import { createHash } from "node:crypto";
import { createReadStream, statSync } from "node:fs";
import { createServer } from "node:http";
import { extname, join, normalize } from "node:path";
import { pathToFileURL } from "node:url";
import { Meeting, regionOf } from "./meeting.js";

const TYPES = { ".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".json": "application/json", ".svg": "image/svg+xml", ".webp": "image/webp", ".png": "image/png", ".txt": "text/plain; charset=utf-8" };
const MAX_FRAME = 64 * 1024;

/** The WebSocket part (RFC 6455) that this needs: text one way and the other. */
class Line {
  constructor(socket, { text, over }) {
    this.socket = socket;
    this.got = Buffer.alloc(0);
    this.parts = [];
    this.gone = false;
    const end = () => { if (!this.gone) { this.gone = true; clearInterval(this.beat); over(); } };
    socket.on("data", (b) => { this.got = Buffer.concat([this.got, b]); try { this.#read(text); } catch { socket.destroy(); } });
    socket.on("end", () => socket.end());   // (a web server's connections stay half open otherwise)
    socket.on("close", end);
    socket.on("error", end);
    socket.setNoDelay(true);
    this.beat = setInterval(() => this.#frame(9, Buffer.alloc(0)), 30000);   // (so that routers keep it open)
  }
  #frame(kind, body) {
    if (this.gone || this.socket.destroyed) return;
    const n = body.length, head = n < 126 ? Buffer.from([0x80 | kind, n]) : n < 65536 ? Buffer.from([0x80 | kind, 126, n >> 8, n & 255]) : Buffer.concat([Buffer.from([0x80 | kind, 127, 0, 0, 0, 0]), Buffer.from([n >>> 24, (n >> 16) & 255, (n >> 8) & 255, n & 255])]);
    this.socket.write(Buffer.concat([head, body]));
  }
  #read(text) {
    for (;;) {
      const b = this.got;
      if (b.length < 2) return;
      const last = b[0] & 0x80, kind = b[0] & 15;
      let n = b[1] & 127, at = 2;
      if (!(b[1] & 0x80) || n === 127) throw new Error("not from a browser");
      if (n === 126) { if (b.length < 4) return; n = b.readUInt16BE(2); at = 4; }
      if (b.length < at + 4 + n) return;
      const mask = b.subarray(at, at + 4), body = Buffer.from(b.subarray(at + 4, at + 4 + n));
      for (let i = 0; i < n; i++) body[i] ^= mask[i & 3];
      this.got = b.subarray(at + 4 + n);
      if (kind === 8) { this.close(1000, ""); return; }
      if (kind === 9) { this.#frame(10, body); continue; }
      if (kind === 10) continue;
      this.parts.push(body);
      if (this.parts.reduce((s, p) => s + p.length, 0) > MAX_FRAME) throw new Error("too long");
      if (!last) continue;
      const whole = Buffer.concat(this.parts);
      this.parts = [];
      text(whole.toString("utf8"));
    }
  }
  send(s) { this.#frame(1, Buffer.from(s)); }
  close(code, why) {
    if (this.gone) return;
    this.#frame(8, Buffer.concat([Buffer.from([code >> 8, code & 255]), Buffer.from(why)]));
    this.socket.end();
  }
}

export function meetingServer({ pages = [], folder = "", behind = false, region = 0, meeting: more = {} } = {}) {
  const boxes = new Map();
  let timer = 0, queue = Promise.resolve();
  const turn = (f) => { queue = queue.then(f).catch((e) => console.error("meeting point:", e)); };   // one thing after the other
  const meeting = new Meeting({
    region, ...more,
    store: {
      get: async (k) => structuredClone(boxes.get(k)),
      put: async (k, v) => { boxes.set(k, structuredClone(v)); },
      delete: async (k) => { boxes.delete(k); },
      list: async () => [...boxes],
      wake: async (at) => { clearTimeout(timer); timer = setTimeout(() => turn(() => meeting.tick()), Math.max(0, at - Date.now())); timer.unref(); },
      waking: async () => 0,
    },
  });
  const own = (page) => { try { const u = new URL(page); return pages.includes(u.origin) || ["127.0.0.1", "localhost", "[::1]"].includes(u.hostname); } catch { return false; } };
  const server = createServer((q, a) => {
    if (!folder || (q.method !== "GET" && q.method !== "HEAD")) return a.writeHead(404, { "content-type": "text/plain" }).end("This is where two computers with Ferrix find each other when a friend helps.\n");
    let path = "";
    try { path = normalize(decodeURIComponent(new URL(q.url, "http://x").pathname)); } catch { /* (404) */ }
    let file = join(folder, path.endsWith("/") ? path + "index.html" : path);
    try { if (!extname(file)) file += ".html"; if (path.includes("..") || !statSync(file).isFile()) throw 0; } catch { return a.writeHead(404).end(); }
    a.writeHead(200, { "content-type": TYPES[extname(file)] ?? "application/octet-stream", "cache-control": "no-cache" });
    createReadStream(file).pipe(a);
  });
  server.on("upgrade", (q, socket) => {
    const url = new URL(q.url, "http://x"), n = url.searchParams.get("n");
    const no = (status) => socket.end(`HTTP/1.1 ${status} No\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`);
    const address = (behind && String(q.headers["x-forwarded-for"] ?? "").split(",").at(-1).trim()) || socket.remoteAddress || "";
    if (url.pathname !== "/v1" || !q.headers["sec-websocket-key"]) return no(404);
    if (q.headers.origin && !own(q.headers.origin)) return no(403);
    if (n !== null && regionOf(n) < 0) return no(400);
    if (!meeting.room(address)) return no(429);
    const key = createHash("sha1").update(q.headers["sec-websocket-key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest("base64");
    socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${key}\r\n\r\n`);
    const line = new Line(socket, { text: (s) => turn(() => meeting.here.has(c) && meeting.said(c, s)), over: () => turn(() => meeting.gone(c)) });
    const c = { address, kept: {}, send: (o) => line.send(JSON.stringify(o)), keep() {}, close: (code, why) => line.close(code, why) };
    turn(() => meeting.opened(c));
  });
  return { server, meeting, boxes };
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? "").href) {
  const args = process.argv.slice(2), pages = [];
  let folder = "", where = "", behind = false;
  while (args.length) {
    const a = args.shift();
    if (a === "--page") pages.push(new URL(args.shift()).origin);
    else if (a === "--folder") folder = args.shift();
    else if (a === "--behind") behind = true;
    else where = a;
  }
  const port = Number(where.split(":").at(-1)), address = where.includes(":") ? where.slice(0, where.lastIndexOf(":")).replace(/^\[|\]$/g, "") : "127.0.0.1";
  if (!port) { console.error("usage: serve.mjs [ADDRESS:]PORT [--page https://PAGE ...] [--folder FOLDER] [--behind]"); process.exit(2); }
  meetingServer({ pages, folder, behind }).server.listen(port, address, () => console.log(`The meeting point is at ws://${address}:${port}/v1` + (folder ? `, the files at http://${address}:${port}/` : "")));
}
