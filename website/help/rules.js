// SPDX-License-Identifier: GPL-3.0-or-later
// What the two computers may say to each other, and nothing else: the same rules
// as src/friend/go/wire/wire.go and src/friend/friendwire.cpp (CONTRACT.md, "What
// the two may say"). What comes from the other side is a stranger's, whoever it
// is; what doesn't hold to its rule is dropped and counted.

export const MAX_MESSAGE = 4096, MAX_NAME = 40, MAX_TEXT = 280, MAX_POINTS = 64, MAX_RECTS = 8;
export const MAX_FILE = 100 * 1024 * 1024, PIECE = 16 * 1024, MAX_KEY = 248;

const isUnit = (v) => typeof v === "number" && v >= 0 && v <= 1;
const isWhole = (v, least, most) => Number.isInteger(v) && v >= least && v <= most;
const isId = (v) => isWhole(v, 0, (1 << 20) - 1);
const isSmall = (v) => typeof v === "number" && Math.abs(v) <= 100;
const isBig = (v) => typeof v === "number" && v >= 16 && v <= 16384;
const units = (a, most) => Array.isArray(a) && a.length <= most && a.every(isUnit);

/** Plain words: no control signs, no signs that turn the text round. */
export function words(s, most, lines) {
  if (typeof s !== "string" || s.length > 4 * most || !s.trim()) return false;
  const all = Array.from(s);
  return all.length <= most && all.every((c) => (c === "\n" && lines) || !/[\p{Cc}\p{Cs}\u2028\u2029\u202a-\u202e\u2066-\u2069\u200e\u200f\ufffd]/u.test(c));
}
export const goodName = (s) => words(s, MAX_NAME) && !s.includes("<");
export const goodFileName = (s) => words(s, 120) && s === s.trim() && !/[/\\]/.test(s) && !/^[.-]/.test(s);

const at = (m) => isUnit(m.x) && isUnit(m.y);
const id = (m) => isId(m.id);
const isMay = (v, no) => v === "see" || v === "point" || v === "use" || (no && v === "no");

// Kind: [fields that must be there, fields that may be, check]
/** What the friend (this page) may say. */
export const FRIEND = {
  at: ["x y", "", at],
  away: ["", ""],
  draw: ["id p", "", (m) => id(m) && units(m.p, 2 * MAX_POINTS) && m.p.length >= 2 && m.p.length % 2 === 0],
  ring: ["id x y", "", (m) => id(m) && at(m)],
  note: ["id x y s", "", (m) => id(m) && at(m) && words(m.s, MAX_TEXT, true)],
  clear: ["", ""],
  ask: ["", ""],
  give: ["", ""],
  move: ["x y", "", at],
  button: ["n on", "", (m) => isWhole(m.n, 1, 3) && typeof m.on === "boolean"],
  wheel: ["x y", "", (m) => isSmall(m.x) && isSmall(m.y)],
  key: ["n on", "s", (m) => isWhole(m.n, 1, MAX_KEY) && typeof m.on === "boolean" && (!("s" in m) || m.s === " " || words(m.s, 1))],
  file: ["id s len", "", (m) => id(m) && goodFileName(m.s) && isWhole(m.len, 1, MAX_FILE)],
  "file-end": ["id", "", id],
  "file-off": ["id", "", id],
  look: ["", ""],
  bye: ["", ""],
};
/** What the one who is helped may say. */
export const HELPED = {
  hello: ["s may", "", (m) => goodName(m.s) && isMay(m.may, false)],
  may: ["may", "len", (m) => isMay(m.may, true) && (!("len" in m) || isWhole(m.len, 0, 600))],
  paused: ["on", "", (m) => typeof m.on === "boolean"],
  covered: ["r", "", (m) => units(m.r, 4 * MAX_RECTS) && m.r.length % 4 === 0],
  size: ["x y", "", (m) => isBig(m.x) && isBig(m.y)],
  clear: ["", ""],
  "file-yes": ["id", "", id],
  "file-no": ["id", "", id],
  "file-done": ["id", "", id],
  bye: ["", ""],
};

const fields = (s) => (s ? s.split(" ") : []);

/** Does a message hold to its kind's rule? */
export function right(m, side) {
  if (!m || typeof m !== "object" || Array.isArray(m) || typeof m.t !== "string" || !Object.hasOwn(side, m.t)) return false;
  const [must, can, check] = side[m.t], have = Object.keys(m);
  return fields(must).every((f) => Object.hasOwn(m, f)) &&
    have.every((f) => f === "t" || fields(must).includes(f) || fields(can).includes(f)) &&
    (!check || check(m));
}

/** Reads a message of the other side's, or gives null. */
export function read(raw, side = HELPED) {
  if (typeof raw !== "string" || !raw || raw.length > MAX_MESSAGE || new TextEncoder().encode(raw).length > MAX_MESSAGE) return null;
  let m;
  try { m = JSON.parse(raw); } catch { return null; }
  return right(m, side) ? m : null;
}

/** Writes a message of this side's, or gives null. */
export function write(m, side = FRIEND) {
  if (!right(m, side)) return null;
  const raw = JSON.stringify(m);
  return new TextEncoder().encode(raw).length <= MAX_MESSAGE ? raw : null;
}

/** So much a second on average, with room for a burst; and only so much rubbish in all. */
export class Meter {
  constructor(perSecond, burst, rubbish = Infinity) {
    Object.assign(this, { perSecond, burst, rubbish, left: burst, last: null, count: 0 });
  }
  take(n, now) {
    if (this.last !== null) this.left = Math.min(this.burst, this.left + Math.max(0, now - this.last) / 1000 * this.perSecond);
    this.last = now;
    if (this.left < n) return false;
    this.left -= n;
    return true;
  }
  /** One more bad message; true when that's enough. */
  bad() { return ++this.count > this.rubbish; }
}

/** A file's name as the other side takes it: one plain name. */
export function fileName(name, otherwise) {
  let s = Array.from(String(name).normalize("NFC"), (c) => (/\p{Zs}/u.test(c) ? " " : /[/\\]/.test(c) || !words(c, 1) ? "_" : c)).join("").replace(/^[\s.-]+/, "").trim();
  const all = Array.from(s);
  if (all.length > 120) {
    const ending = (s.match(/\.[^.\s]{1,10}$/) || [""])[0];
    s = all.slice(0, 120 - Array.from(ending).length).join("").trim() + ending;
  }
  return goodFileName(s) ? s : otherwise;
}

/** What the sealed "version" note says: {"app_versions": {"zirah-help": 1, "name": "Sam"}} */
export const version = (name) => JSON.stringify({ app_versions: { "zirah-help": 1, name } });
export function readVersion(text) {
  if (typeof text !== "string" || text.length > 4096) return null;
  let v;
  try { v = JSON.parse(text).app_versions; } catch { return null; }
  return v && Number.isInteger(v["zirah-help"]) && v["zirah-help"] >= 1 && goodName(v.name) ? v.name : null;
}

/** The connection's details out of their note: what the browser is given, or null. Nothing is
 *  ever sent through a relay, so a relay's address has no business in them. */
export function readDetails(text) {
  if (typeof text !== "string" || text.length > 16 * 1024) return null;
  let sdp;
  try { sdp = JSON.parse(text).sdp; } catch { return null; }
  if (typeof sdp !== "string" || !sdp.startsWith("v=0")) return null;
  // One picture and one channel, the picture one way: anything more isn't ours
  const parts = sdp.split(/\r?\n/).filter((l) => l.startsWith("m=")).map((l) => l.slice(2).split(" ")[0]);
  if (parts.filter((p) => p === "video").length !== 1 || parts.filter((p) => p === "application").length !== 1 || parts.length !== 2) return null;
  return withoutRelays(sdp);
}
export const withoutRelays = (sdp) => sdp.split(/\r?\n/).filter((l) => !/^a=candidate:.* typ relay/.test(l)).join("\r\n");
