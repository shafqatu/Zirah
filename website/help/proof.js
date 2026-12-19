// SPDX-License-Identifier: GPL-3.0-or-later
// The proof that both sides know the code, without telling it to anybody in between: the same
// as the desktop's (src/friend/go/proof), which does it as Magic Wormhole does. SPAKE2 on
// Ed25519 in its symmetric form, a key for each note by HKDF-SHA256, notes sealed with NaCl's
// secretbox.
//
// The arithmetic and the sealing are TweetNaCl's (tweetnacl.js: Debian's build of TweetNaCl-js
// 1.0.3, unchanged, in the public domain). What's here puts them together, and
// src/friend/tests/page.mjs holds every step of it against what the desktop's code makes of
// the same numbers (src/friend/go/proof/twin).
import "./tweetnacl.js";

/** Names Ferrix's help to the meeting point, and is part of the proof. */
export const APP = "shafqatu.github.io/Ferrix/help-v1";
const MAX_NOTE = 24 * 1024;

const utf8 = (s) => new TextEncoder().encode(s);
const hex = (b) => Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
const unhex = (s) => (typeof s === "string" && s.length % 2 === 0 && /^[0-9a-f]*$/i.test(s) ? Uint8Array.from(s.match(/../g) ?? [], (x) => parseInt(x, 16)) : null);
const join = (...parts) => {
  const all = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) { all.set(p, at); at += p.length; }
  return all;
};

// ---- SHA-256 (the browser's own gives its answer later, and every step would have to wait)

const K = new Uint32Array([
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
]);
const H = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19];

export function sha256(data) {
  const size = data.length, blocks = new Uint8Array((((size + 8) >> 6) + 1) * 64);
  blocks.set(data);
  blocks[size] = 0x80;
  const view = new DataView(blocks.buffer), h = Uint32Array.from(H), w = new Uint32Array(64);
  view.setUint32(blocks.length - 8, Math.floor(size / 2 ** 29));
  view.setUint32(blocks.length - 4, size << 3);
  const turn = (x, n) => (x >>> n) | (x << (32 - n));
  for (let at = 0; at < blocks.length; at += 64) {
    for (let i = 0; i < 16; i++) w[i] = view.getUint32(at + i * 4);
    for (let i = 16; i < 64; i++) {
      const a = w[i - 15], b = w[i - 2];
      w[i] = w[i - 16] + (turn(a, 7) ^ turn(a, 18) ^ (a >>> 3)) + w[i - 7] + (turn(b, 17) ^ turn(b, 19) ^ (b >>> 10));
    }
    let [a, b, c, d, e, f, g, k] = h;
    for (let i = 0; i < 64; i++) {
      const one = (k + (turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i]) | 0;
      const two = ((turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)) + ((a & b) ^ (a & c) ^ (b & c))) | 0;
      k = g; g = f; f = e; e = (d + one) | 0; d = c; c = b; b = a; a = (one + two) | 0;
    }
    [a, b, c, d, e, f, g, k].forEach((x, i) => { h[i] += x; });
  }
  const out = new Uint8Array(32), o = new DataView(out.buffer);
  h.forEach((x, i) => o.setUint32(i * 4, x));
  return out;
}

function hmac(key, data) {
  const pad = new Uint8Array(64);
  pad.set(key.length > 64 ? sha256(key) : key);
  return sha256(join(pad.map((x) => x ^ 0x5c), sha256(join(pad.map((x) => x ^ 0x36), data))));
}

export function hkdf(secret, info, size) {
  const key = hmac(new Uint8Array(32), secret);
  let last = new Uint8Array(0), out = last;
  for (let n = 1; out.length < size; n++) out = join(out, last = hmac(key, join(last, info, [n])));
  return out.slice(0, size);
}

// ---- points on the curve: [X, Y, Z, T], as TweetNaCl has them

const { gf, D, L, M, A, Z, pow2523, add, modL, scalarmult, scalarbase, pack25519, unpack25519, set25519 } = globalThis.nacl.lowlevel;
const ONE = gf([1]);
const I = gf([0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43, 0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83]);   // √−1
const ORDER = Uint8Array.from(L);
const ZERO = join([1], new Uint8Array(31));            // the point that adds nothing
const same = (a, b) => a.length === b.length && a.reduce((d, x, i) => d | (x ^ b[i]), 0) === 0;
const bytes = (a) => { const o = new Uint8Array(32); pack25519(o, a); return o; };
const square = (o, a) => M(o, a, a);

function pack(p) {
  // 1/Z = Z^(q−2), from Z^((q−5)/8)
  const i = gf(), x = gf(), y = gf();
  pow2523(i, p[2]);
  for (let n = 0; n < 3; n++) square(i, i);
  for (let n = 0; n < 3; n++) M(i, i, p[2]);
  M(x, p[0], i);
  M(y, p[1], i);
  const o = bytes(y);
  o[31] ^= (bytes(x)[0] & 1) << 7;
  return o;
}

/** 32 bytes as a point, or null: not on the curve, written in another way than it should be,
 *  nothing (the zero), or not among the points that the base makes. */
function unpack(b) {
  if (b.length !== 32) return null;
  const y = gf(), y2 = gf(), up = gf(), down = gf(), t = gf(), x = gf(), check = gf();
  unpack25519(y, b);
  const plain = Uint8Array.from(b);
  plain[31] &= 127;
  if (!same(bytes(y), plain)) return null;
  // x² = (y² − 1) / (Dy² + 1), and x = up·down³·(up·down⁷)^((q−5)/8)
  square(y2, y);
  Z(up, y2, ONE);
  M(down, y2, D);
  A(down, down, ONE);
  square(t, down); M(t, t, down);                      // down³
  M(x, t, up);                                         // up·down³
  square(t, t); M(t, t, down); M(t, t, up);            // up·down⁷
  pow2523(t, t);
  M(x, x, t);
  square(check, x); M(check, check, down);
  if (!same(bytes(check), bytes(up))) M(x, x, I);
  square(check, x); M(check, check, down);
  if (!same(bytes(check), bytes(up))) return null;
  if ((bytes(x)[0] & 1) !== b[31] >> 7) Z(x, gf(), x);
  if ((bytes(x)[0] & 1) !== b[31] >> 7) return null;   // (x is 0 and said to be odd)
  const p = [x, y, gf([1]), gf()];
  M(p[3], x, y);
  return same(pack(p), ZERO) || !same(pack(times(p, ORDER)), ZERO) ? null : p;
}

function times(p, n) {
  const out = [gf(), gf(), gf(), gf()];
  scalarmult(out, p.map((x) => { const c = gf(); set25519(c, x); return c; }), n);   // (it writes on what it's given)
  return out;
}
function minus(p, q) {
  const out = p.map((x) => { const c = gf(); set25519(c, x); return c; }), less = q.map((x) => { const c = gf(); set25519(c, x); return c; });
  Z(less[0], gf(), less[0]);
  Z(less[3], gf(), less[3]);
  add(out, less);
  return out;
}
/** A long number, its greatest byte first, as one below the group's order. */
function reduced(long) {
  const x = new Float64Array(64), out = new Uint8Array(32);
  Array.from(long).reverse().forEach((b, i) => { x[i] = b; });
  modL(out, x);
  return out;
}

// The fixed point of the symmetric form (python-spake2's S, made from the word "symmetric")
const S = unpack(unhex("6f00dae87c1be1a73b5922ef431cd8f57879569c222d22b1cd71e8546ab8e6f1"));

// ---- one try at a code

/** {side, start, finish(hex), seal(phase, text), open(side, phase, hex), forget()}.
 *  start: the "pake" message, hex. random(n): for the tests. */
export function prove(code, random = (n) => crypto.getRandomValues(new Uint8Array(n))) {
  const side = hex(random(5)), word = utf8(code);
  let mine = reduced(random(64)), secret = reduced(hkdf(word, utf8("SPAKE2 pw"), 48)), key = null;
  // X = base·mine + S·secret
  const out = [gf(), gf(), gf(), gf()];
  scalarbase(out, mine);
  add(out, times(S, secret));
  const sent = pack(out);
  const keyOf = (who, phase) => hkdf(key, join(utf8("wormhole:phase:"), sha256(utf8(who)), sha256(utf8(phase))), 32);
  return {
    side,
    start: hex(utf8(JSON.stringify({ pake_v1: hex(join([0x53], sent)) }))),
    /** The other side's "pake" message, once. true doesn't mean that the code was right: the
     *  first note that opens does. */
    finish(body) {
      const me = mine, pw = secret;
      mine = secret = null;
      const raw = unhex(body);
      if (!me || !raw || raw.length > 1024) return false;
      let theirs;
      try { theirs = unhex(JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(raw)).pake_v1); } catch { return false; }
      if (!theirs || theirs.length !== 33 || theirs[0] !== 0x53) return false;
      theirs = theirs.slice(1);
      const point = unpack(theirs);
      if (!point || same(theirs, sent)) return false;
      const shared = pack(times(minus(point, times(S, pw)), me));
      // The desktop's library (gospake2) leaves zeros at the end of the shared point out, and then
      // takes the two messages as short as that: one try in 256. Both sides have to do the same,
      // or the right code would be a wrong one that time.
      let size = 32;
      while (size && shared[size - 1] === 0) size--;
      const all = (hex(sent) < hex(theirs) ? [sent, theirs, shared] : [theirs, sent, shared]).map((x) => x.subarray(0, size));
      key = sha256(join(sha256(word), sha256(utf8(APP)), ...all));
      for (const b of [me, pw, shared]) b.fill(0);
      return true;
    },
    seal(phase, text) {
      if (!key) return null;
      const nonce = random(24);
      return hex(join(nonce, globalThis.nacl.secretbox(utf8(text), nonce, keyOf(side, phase))));
    },
    /** A note of the other side's, or null: a wrong code, or somebody in between changed it. */
    open(who, phase, body) {
      const box = unhex(body);
      if (!key || !box || box.length < 40 || box.length > MAX_NOTE || who === side) return null;
      const plain = globalThis.nacl.secretbox.open(box.slice(24), box.slice(0, 24), keyOf(who, phase));
      try { return plain && new TextDecoder("utf-8", { fatal: true }).decode(plain); } catch { return null; }
    },
    forget() {
      if (key) key.fill(0);
      key = mine = secret = null;
    },
  };
}
