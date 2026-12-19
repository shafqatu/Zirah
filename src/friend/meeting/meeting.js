// SPDX-License-Identifier: GPL-3.0-or-later
// The meeting point of "Get help from a friend" (../CONTRACT.md): where two homes leave each
// other the few sealed notes with which their computers find each other. It speaks the part of
// Magic Wormhole's mailbox protocol that Ferrix uses. It can't open the notes, never gets the
// screen, and forgets everything when the two have each other, at the latest after 11 minutes.
//
// This file is the rules, and knows nothing of where it runs: worker.js (Cloudflare) and
// serve.mjs (any computer with Node) lend it the connections, a clock and a place for what
// waits. It may be put to sleep between any two messages: everything it has to know again is in
// `store` (the mailboxes) and in each connection's `kept`.

export const APP = "shafqatu.github.io/Ferrix/help-v1";
export const LIFE = 11 * 60 * 1000;     // a mailbox's, and a connection's (a code lives 10 minutes)
const WINDOW = 10 * 60 * 1000;          // the limits for one address are for this long:
const NUMBERS = 30;                     //   codes made
const CLAIMS = 20;                      //   numbers asked for that somebody else made (a guessed one
                                        //   uses that code up)
export const CONNECTIONS = 20;          // at once, from one address
const MESSAGES = 40;                    // from one connection
const MAX_TEXT = 48 * 1024, MAX_BODY = 40 * 1024, NOTES = 8;

// Several of these run at the same time, each near its visitors. The number itself says which
// one has the mailbox, so nobody has to be asked.
export const REGIONS = 9;
export const regionOf = (number) => (/^[1-9][0-9]{0,5}$/.test(number) ? (Number(number) - 1) % REGIONS : -1);

/** An address as the limits count it: all of one home's IPv6 addresses are one. */
export function oneHome(address) {
  if (!address.includes(":")) return address;
  if (/^::ffff:[0-9.]+$/i.test(address)) return address.slice(7);
  const [front, back] = address.split("%")[0].split("::"), a = front ? front.split(":") : [];
  if (back !== undefined) { const b = back ? back.split(":") : []; while (a.length + b.length < 8) a.push("0"); a.push(...b); }
  return a.slice(0, 4).map((x) => parseInt(x, 16).toString(16)).join(":") + "::";
}

const short = (s, n) => typeof s === "string" && s.length > 0 && s.length <= n;

export class Meeting {
  /**
   * store: get(key), put(key, value), delete(key), list() → [[key, value]…], wake(at: ms) calls
   *   tick() then (only the last wake counts), waking() → when that will be, or nothing.
   * now(): ms. random(n): n random bytes.
   * closed: words for why nobody is let in just now ("": open).
   * A connection: {address, kept: {}, send(object), keep() (after kept changed), close(code, why)}.
   */
  constructor({ store, region = 0, now = Date.now, random = (n) => crypto.getRandomValues(new Uint8Array(n)), closed = "" }) {
    Object.assign(this, { store, region, now, random, closed });
    this.here = new Set();
    this.counts = new Map();   // address → {from, numbers, claims}; a nap forgets it, which is fine
  }

  /** Is there room for one more from there? */
  room(address) {
    const home = oneHome(address);
    let n = 0;
    for (const c of this.here) if (oneHome(c.address) === home) n++;
    return n < CONNECTIONS;
  }

  async opened(c) {
    this.here.add(c);
    c.kept = { since: this.now(), n: 0 };
    c.keep();
    c.send({ type: "welcome", welcome: this.closed ? { error: this.closed } : {} });
    await this.#wake(this.now() + LIFE);
  }

  /** One that was there before a nap. */
  back(c) { this.here.add(c); }

  gone(c) { this.here.delete(c); }

  async said(c, text) {
    const k = c.kept;
    k.n++;
    let m = null;
    if (typeof text === "string" && text.length <= MAX_TEXT && k.n <= MESSAGES && !this.closed) try { m = JSON.parse(text); } catch { /* (below) */ }
    if (!m || typeof m !== "object" || typeof m.type !== "string") return this.#out(c, "not a mailbox's message");
    const no = (error) => { c.keep(); c.send({ type: "error", error }); };
    if (m.type === "bind") {
      if (k.side || m.appid !== APP || !/^[0-9a-f]{10}$/.test(m.side)) return this.#out(c, "only for Ferrix's help");
      k.side = m.side;
      return c.keep();
    }
    if (m.type === "ping") { c.keep(); return c.send({ type: "pong" }); }
    if (!k.side) return this.#out(c, "must bind first");
    switch (m.type) {
      case "allocate": {
        if (k.number || !this.#may(c, "numbers", NUMBERS)) return no("too many");
        const number = await this.#freeNumber();
        if (!number) return no("too many");
        const id = number + "-" + Array.from(this.random(8), (x) => x.toString(16).padStart(2, "0")).join("");
        await this.#put({ number, id, made: this.now(), named: { [k.side]: true }, sides: {}, notes: [] });
        c.keep();
        return c.send({ type: "allocated", nameplate: number });
      }
      case "claim": {
        const box = await this.#get(m.nameplate), known = box && Object.hasOwn(box.named, k.side);
        if (!known && !this.#may(c, "claims", CLAIMS)) return no("too many");
        if (!box) return no("nobody");
        if (!known && Object.keys(box.named).length >= 2) return no("crowded");
        if (box.named[k.side] !== true) {
          box.named[k.side] = true;
          await this.#put(box);
        }
        c.keep();
        return c.send({ type: "claimed", mailbox: box.id });
      }
      case "open": {
        const box = short(m.mailbox, 100) ? await this.#get(m.mailbox.split("-")[0]) : null;
        if (!box || box.id !== m.mailbox) return no("nobody");
        if (!Object.hasOwn(box.named, k.side)) return no("crowded");
        box.sides[k.side] = true;
        await this.#put(box);
        k.number = box.number;
        c.keep();
        for (const n of box.notes) c.send({ type: "message", ...n });
        return;
      }
      case "add": {
        const box = k.number ? await this.#get(k.number) : null;
        if (!box || box.sides[k.side] !== true) return no("nobody");
        if (!short(m.phase, 32) || typeof m.body !== "string" || m.body.length > MAX_BODY || !/^([0-9a-f]{2})*$/.test(m.body)) return this.#out(c, "not a note");
        c.keep();
        // (said again after a connection dropped: there already)
        if (box.notes.some((n) => n.side === k.side && n.phase === m.phase)) return;
        if (box.notes.length >= NOTES) return no("too many");
        const note = { side: k.side, phase: m.phase, body: m.body };
        box.notes.push(note);
        await this.#put(box);
        for (const x of this.here) if (x.kept.number === box.number && Object.hasOwn(box.sides, x.kept.side)) x.send({ type: "message", ...note });
        return;
      }
      case "release": {
        const box = await this.#get(k.number ?? m.nameplate);
        if (box && box.named[k.side] === true) {
          box.named[k.side] = false;
          await this.#put(box);
        }
        c.keep();
        return c.send({ type: "released" });
      }
      case "close": {
        const number = k.number ?? (short(m.mailbox, 100) ? m.mailbox.split("-")[0] : ""), box = await this.#get(number);
        delete k.number;
        if (box && (!m.mailbox || box.id === m.mailbox) && Object.hasOwn(box.named, k.side)) {
          box.sides[k.side] = false;
          if (Object.values(box.sides).some(Boolean)) await this.#put(box);
          else await this.store.delete("box:" + box.number);
        }
        c.keep();
        return c.send({ type: "closed" });
      }
      default:
        return no("unknown");
    }
  }

  /** Now and then: what's too old goes. */
  async tick() {
    const old = this.now() - LIFE;
    let next = Infinity;
    for (const [key, box] of await this.store.list()) {
      if (box.made <= old) await this.store.delete(key);
      else next = Math.min(next, box.made);
    }
    for (const c of [...this.here]) {
      if (c.kept.since <= old) this.#out(c, "too long");
      else next = Math.min(next, c.kept.since);
    }
    for (const [a, n] of this.counts) if (n.from + WINDOW <= this.now()) this.counts.delete(a);
    this.due = 0;
    if (next < Infinity) await this.#wake(next + LIFE);
  }

  async #wake(at) {
    this.due ??= await this.store.waking();   // (asked for before a nap)
    if (this.due && this.due <= at) return;
    this.due = at;
    await this.store.wake(at);
  }

  async #get(number) {
    if (regionOf(String(number)) !== this.region) return null;
    const box = await this.store.get("box:" + number);
    return box && box.made > this.now() - LIFE ? box : null;
  }
  #put(box) { return this.store.put("box:" + box.number, box); }

  // Short ones first: they're read out on the phone. Four digits at most: no window takes more.
  async #freeNumber() {
    for (const many of [11, 110, 1110]) {
      for (let i = 0; i < 8; i++) {
        const [a, b] = this.random(2), number = String(((a * 256 + b) % many) * REGIONS + this.region + 1);
        if (!await this.#get(number)) return number;
      }
    }
    return "";
  }

  #may(c, what, most) {
    const home = oneHome(c.address), now = this.now();
    let n = this.counts.get(home);
    if (!n || n.from + WINDOW <= now) this.counts.set(home, n = { from: now, numbers: 0, claims: 0 });
    return ++n[what] <= most;
  }

  #out(c, why) {
    this.here.delete(c);
    c.send({ type: "error", error: why });
    c.close(4000, why);
  }
}
