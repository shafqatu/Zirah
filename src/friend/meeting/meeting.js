// SPDX-License-Identifier: GPL-3.0-or-later
// The meeting point of "Get help from a friend" (../CONTRACT.md): where two homes leave each
// other the few sealed notes with which their computers find each other. It speaks the part of
// Magic Wormhole's mailbox protocol that Zirah uses. It can't open the notes, never gets the
// screen, and forgets everything when the two have each other, at the latest after 11 minutes.
//
// This file is the rules, and knows nothing of where it runs: worker.js (Cloudflare) and
// serve.mjs (any computer with Node) lend it the connections, a clock and a place for what
// waits. It may be put to sleep between any two messages: everything it has to know again is in
// `store` (the mailboxes, and how often each home asked) and in each connection's `kept`.

export const APP = "shafqatu.github.io/Zirah/help-v1";
export const LIFE = 11 * 60 * 1000;     // a mailbox's, and a connection's (a code lives 10 minutes)
export const WINDOW = 10 * 60 * 1000;   // the limits for one home are for this long:
export const NUMBERS = 10;              //   codes made (a visit makes one; a wrong try at it one more)
export const HOLD = 3;                  //   …and of those, how many it may have at once
export const CLAIMS = 5;                //   numbers asked for that somebody else made (a visit asks for
                                        //   one; a guessed one uses that code up)
export const MISSES = 5;                //   numbers asked for that nobody has (a person rarely mistypes)
export const CONNECTIONS = 20;          // at once, from one address
const MESSAGES = 40;                    // from one connection
const HOMES = 2000;                     // homes counted at once in one place (more: the oldest go)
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
const hex = (bytes) => Array.from(bytes, (x) => x.toString(16).padStart(2, "0")).join("");
const isBox = (key) => key.startsWith("box:");
// What each home asked in its ten minutes, by the place in [from, numbers, claims, misses]
const MADE = 1, CLAIMED = 2, MISSED = 3;
const fresh = () => ({ salt: "", at: {}, made: {} });

export class Meeting {
  /**
   * store: get(key), put(key, value), delete(key), list() → [[key, value]…] (at least those whose
   *   key begins with "box:"), wake(at: ms) calls tick() then (only the last wake counts),
   *   waking() → when that will be, or nothing.
   * now(): ms. random(n): n random bytes.
   * closed: words for why nobody is let in just now ("": open).
   * A connection: {address, kept: {}, send(object), keep() (after kept changed), close(code, why)}.
   */
  constructor({ store, region = 0, now = Date.now, random = (n) => crypto.getRandomValues(new Uint8Array(n)), closed = "" }) {
    Object.assign(this, { store, region, now, random, closed });
    this.here = new Set();
    // How often each home asked: in the store as "homes", so that a nap doesn't forget it (on
    // Cloudflare one comes after ten quiet seconds). {salt, at: {code: [from, numbers, claims, misses]},
    // made: {code: [[number, when]…]}}, a home by a scrambled code of its address with words of this
    // place's own (salt), never the address itself; each count gone after its ten minutes, each
    // number made with its mailbox (eleven), and the words with the last of them.
    this.tally = null;
    this.saved = false;        // "homes" is in the store
    this.making = new Map();   // code → numbers being made just now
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
      if (k.side || m.appid !== APP || !/^[0-9a-f]{10}$/.test(m.side)) return this.#out(c, "only for Zirah's help");
      k.side = m.side;
      return c.keep();
    }
    if (m.type === "ping") { c.keep(); return c.send({ type: "pong" }); }
    if (!k.side) return this.#out(c, "must bind first");
    switch (m.type) {
      case "allocate": {
        // One number for one connection. Who makes many, or keeps many at once, learns by the numbers
        // it gets which ones others have: a few at a time
        if (k.made) return no("too many");
        k.made = true;
        const home = this.#home(await this.#code(c)), held = await this.#held(home);
        if (home.n[MADE] >= NUMBERS || held + (this.making.get(home.code) ?? 0) >= HOLD) return no("too many");
        home.n[MADE]++;
        // (one on its way isn't in the store yet)
        this.making.set(home.code, (this.making.get(home.code) ?? 0) + 1);
        let number = "";
        try {
          number = await this.#freeNumber();
          const made = this.now();
          await this.#save(home, number && [number, made]);
          if (number) await this.#put({ number, id: number + "-" + hex(this.random(8)), made, named: { [k.side]: true }, sides: {}, notes: [], by: home.code, maker: k.side });
        } finally {
          const n = this.making.get(home.code) - 1;
          if (n) this.making.set(home.code, n); else this.making.delete(home.code);
        }
        if (!number) return no("too many");
        c.keep();
        return c.send({ type: "allocated", nameplate: number });
      }
      case "claim": {
        // (first: from reading the box to writing it, nothing but the store may be waited for)
        const code = await this.#code(c);
        const box = await this.#get(m.nameplate), known = box && Object.hasOwn(box.named, k.side);
        if (!known) {
          // Tries at numbers that nobody has and at others' numbers, each a few: a number that's
          // guessed right still needs its three pictures, and a wrong try uses that code up. Once
          // there were too many of either, it isn't said whether anybody has that one.
          const home = this.#home(code);
          if (home.n[CLAIMED] >= CLAIMS || home.n[MISSED] >= MISSES) return no("too many");
          home.n[box ? CLAIMED : MISSED]++;
          await this.#save(home);
        }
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
    const now = this.now();
    let next = Infinity, boxes = 0;
    for (const [key, box] of await this.store.list()) {
      if (!isBox(key)) continue;
      if (box.made + LIFE <= now) await this.store.delete(key);
      else { next = Math.min(next, box.made + LIFE); boxes++; }
    }
    for (const c of [...this.here]) {
      if (c.kept.since + LIFE <= now) this.#out(c, "too long");
      else next = Math.min(next, c.kept.since + LIFE);
    }
    // The homes' counts that are over go, and the numbers made whose mailboxes are. The words that
    // scramble their addresses stay as long as a mailbox that knows its maker by them is there; with
    // the last of both, all goes.
    const t = await this.#tallied(), pruned = this.#prune(t);
    if (!Object.keys(t.at).length && !boxes) {
      if (this.saved) await this.store.delete("homes");
      this.tally = Promise.resolve(fresh());
      this.saved = false;
    } else if (pruned && this.saved) await this.store.put("homes", t);
    for (const [from] of Object.values(t.at)) next = Math.min(next, from + WINDOW);
    for (const made of Object.values(t.made)) for (const [, when] of made) next = Math.min(next, when + LIFE);
    this.due = 0;
    if (next < Infinity) await this.#wake(next);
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

  // ---- how often one home asked

  #tallied() {
    this.tally ??= Promise.resolve(this.store.get("homes")).then((t) => {
      this.saved = Boolean(t);
      return { ...fresh(), ...t };
    });
    return this.tally;
  }

  /** A connection's home, as its scrambled code: {t, code}. */
  async #code(c) {
    const t = await this.#tallied();
    if (!t.salt) t.salt = hex(this.random(16));
    const scrambled = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(t.salt + " " + oneHome(c.address)));
    return { t, code: hex(new Uint8Array(scrambled).subarray(0, 12)) };
  }

  /** What that home did in its ten minutes so far. What's looked at and counted (#count) is one and
   *  the same for everybody from there, and nothing is waited for between the two: messages that come
   *  at the same time can't pass by each other. */
  #home({ t, code }) {
    if (!(t.at[code]?.[0] + WINDOW > this.now())) t.at[code] = [this.now(), 0, 0, 0];
    return { t, code, n: t.at[code] };
  }

  /** Writes down what that home did, counted just before, and a number it made ([number, when]):
   *  one row written. */
  async #save({ t, code, n }, made) {
    t.at[code] = n;
    if (made) (t.made[code] ??= []).push(made);
    this.#prune(t);
    for (const [list, when] of [[t.at, (a) => a[0]], [t.made, (m) => m.at(-1)[1]]]) {
      const codes = Object.keys(list);
      if (codes.length > HOMES) for (const old of codes.sort((a, b) => when(list[a]) - when(list[b])).slice(0, codes.length - HOMES)) delete list[old];
    }
    await this.store.put("homes", t);
    this.saved = true;
  }

  /** Takes away what's over. true: something was. */
  #prune(t) {
    const now = this.now();
    let some = false;
    for (const [code, [from]] of Object.entries(t.at)) if (from + WINDOW <= now) { delete t.at[code]; some = true; }
    for (const [code, made] of Object.entries(t.made)) {
      const live = made.filter(([, when]) => when + LIFE > now);
      if (live.length === made.length) continue;
      some = true;
      if (live.length) t.made[code] = live; else delete t.made[code];
    }
    return some;
  }

  /** How many numbers that home has just now, that it hasn't closed: only its own mailboxes are
   *  read (a few), never all of them. */
  async #held({ t, code }) {
    let n = 0;
    for (const number of new Set((t.made[code] ?? []).map(([number]) => number))) {
      const box = await this.#get(number);
      if (box?.by === code && box.sides[box.maker] !== false) n++;
    }
    return n;
  }

  #out(c, why) {
    this.here.delete(c);
    c.send({ type: "error", error: why });
    c.close(4000, why);
  }
}
