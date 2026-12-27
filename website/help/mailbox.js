// SPDX-License-Identifier: GPL-3.0-or-later
// The meeting point, seen from a visitor: Magic Wormhole's mailbox protocol, with
// the promises Zirah made to the people who run the public one (src/friend/CONTRACT.md,
// "Good manners"; the same as src/friend/go/mailbox/client.go):
//
//   - one mailbox for one try, closed as soon as the two computers have each other,
//     when it's cancelled, over or tried wrongly, and when the page is left,
//   - a handful of small messages, never the screen,
//   - an error in its welcome is its last word: no second try,
//   - a connection that drops is tried again later and later, five times in all.

export const MAX_TRIES = 5, WAITS = [2000, 6000, 15000, 30000];
const MAX_IN = 64 * 1024, MAX_MESSAGES = 64, MAX_BODY = 16 * 1024, MAX_ADDS = 3;
const DIAL = 12000, ANSWER = 15000, CLOSING = 4000;

const isHex = (s) => typeof s === "string" && s.length % 2 === 0 && /^[0-9a-f]*$/i.test(s);

/** Is this the address with the number on it? Zirah's own meeting point has places all over the
 *  world, and the number says which one has the mailbox; its address is a locked one (wss). */
export const where = (address, number) => (address.startsWith("wss:") ? address + "?n=" + number : address);

// In front of Zirah's own meeting point (wss) Cloudflare blocks an address that knocks more than
// four times in ten seconds (src/friend/meeting/README.md, "On Cloudflare"): this page knocks three
// times at most in any ten seconds, however often a button is pressed. (For each clock: the tests'.)
export const KNOCKS = 3, KNOCK_SPAN = 10500;
const knocks = new WeakMap();
/** How long a new connection to address has to wait: 0, now. */
export function knockWait(address, clock = realClock) {
  if (!address.startsWith("wss:")) return 0;
  const now = clock.now(), last = (knocks.get(clock) ?? []).filter((t) => t > now - KNOCK_SPAN);
  knocks.set(clock, last);
  return last.length < KNOCKS ? 0 : Math.ceil(last[0] + KNOCK_SPAN - now);
}
function knocked(address, clock) {
  if (address.startsWith("wss:")) knocks.set(clock, [...(knocks.get(clock) ?? []), clock.now()]);
}

/** A connection made ahead, while the last of the form is filled in: it says nothing until a
 *  Mailbox takes it over, and is dropped if that doesn't come. Not when the page knocked often
 *  just now: then the Mailbox makes its own, a moment later. */
export class Ahead {
  constructor(address, socket = globalThis.WebSocket, clock = realClock) {
    this.address = address;
    this.early = [];
    if (knockWait(address, clock) > 0) return;
    knocked(address, clock);
    try { this.ws = new socket(address); } catch { return; }
    this.ws.onopen = () => { this.up = true; };
    this.ws.onmessage = (e) => { if (this.early.push(e) > 3) this.drop(); };
    this.ws.onclose = this.ws.onerror = () => this.drop();
  }
  drop() {
    const ws = this.ws;
    this.ws = null;
    if (!ws) return;
    ws.onopen = ws.onmessage = ws.onclose = ws.onerror = null;
    try { ws.close(1000); } catch { /* (was never open) */ }
  }
}

export class Mailbox {
  /**
   * ahead: an Ahead to the same address, or nothing.
   * address, number, app (the application's id there), side (ours: ten hex digits),
   * heard({side, phase, body}): a message of the other side's, body as hex ("" for rubbish),
   * ended(why): once; closed | refused | crowded | nobody | unreachable | toomuch.
   * opened(), trying(n): for who's curious. socket, clock: for the tests.
   */
  constructor({ address, number, app, side, heard, ended, opened = () => {}, trying = () => {}, ahead = null, socket = globalThis.WebSocket, clock = realClock }) {
    if (!/^[0-9]{1,6}$/.test(number)) throw new Error("not a number");
    Object.assign(this, { address: where(address, number), number, app, side, heard, ended, opened, trying, ahead, socket, clock });
    this.notes = [];        // ours: {phase, body, sent}
    this.seen = new Set();  // "side/phase"
    this.id = "";           // the mailbox's name
    this.tries = 0;
    this.mood = "";         // set: closing
    this.over = "";         // set: ended, and why
    this.gaveBack = false;  // the number: given back, or that was asked for
    this.let = false;       // …and the server said so
    this.link = null;
    this.timers = new Set();
    this.#connect();
  }

  /** Leaves a message (hex), now or as soon as the mailbox is open. */
  add(phase, body) {
    if (this.mood || this.over) return false;
    if (!isHex(body) || body.length > 2 * MAX_BODY || this.notes.length >= MAX_ADDS || this.notes.some((n) => n.phase === phase)) return false;
    this.notes.push({ phase, body, sent: false });
    this.#say();
    return true;
  }

  /** Empties and closes the mailbox, with Magic Wormhole's word for how it went:
   *  happy, lonely (nobody came), scary (a wrong code), errory. */
  close(mood) {
    if (this.over || this.mood) return;
    this.mood = mood;
    this.#after(CLOSING, () => this.#end("closed"));
    if (this.link) this.#say();
    else if (!this.id) this.#end("closed");   // nothing of ours is there
    else this.#again(500);
  }

  #after(ms, f) {
    const t = this.clock.set(() => { this.timers.delete(t); f(); }, ms);
    this.timers.add(t);
    return t;
  }
  #stop(t) { if (t) { this.clock.clear(t); this.timers.delete(t); } }

  #end(why) {
    if (this.over) return;
    this.over = why;
    for (const t of this.timers) this.clock.clear(t);
    this.timers.clear();
    this.#hangUp();
    this.ended(why);
  }

  #hangUp() {
    const l = this.link;
    this.link = null;
    if (!l) return;
    l.ws.onopen = l.ws.onmessage = l.ws.onclose = l.ws.onerror = null;
    try { l.ws.close(1000); } catch { /* (was never open) */ }
  }

  #connect() {
    this.retry = null;
    const ahead = this.ahead;
    this.ahead = null;
    let ws = ahead?.address === this.address ? ahead.ws : null;
    if (!ws) ahead?.drop();
    // (a new knock waits its turn: knockWait)
    const wait = ws ? 0 : knockWait(this.address, this.clock);
    if (wait > 0) {
      this.retry = this.#after(wait, () => this.#connect());
      return;
    }
    this.tries++;
    this.trying(this.tries);
    const up = Boolean(ws && ahead.up);
    if (!ws) knocked(this.address, this.clock);
    try { ws ??= new this.socket(this.address); } catch {   // (this browser won't, however often)
      this.#after(0, () => this.#end("unreachable"));
      return;
    }
    const l = this.link = { ws, up: false, welcomed: false, open: false, count: 0, got: 0, gaveBack: false, let: false, closing: false, closed: false, answer: null };
    const live = (f) => (e) => { if (this.link === l) f(e); };
    const dial = this.#after(DIAL, live(() => this.#cut()));
    ws.onopen = live(() => { this.#stop(dial); l.up = true; this.#expect(l); });
    ws.onclose = ws.onerror = live(() => { this.#stop(dial); this.#cut(); });
    ws.onmessage = live((e) => this.#message(l, e.data));
    // What it said already (its welcome), once whoever made this mailbox is ready
    if (up) this.#after(0, live(() => { ws.onopen(); for (const e of ahead.early) if (this.link === l) this.#message(l, e.data); }));
  }

  // The server owes an answer
  #expect(l) {
    this.#stop(l.answer);
    l.answer = this.#after(ANSWER, () => { if (this.link === l) this.#cut(); });
  }
  #answered(l) { this.#stop(l.answer); l.answer = null; }

  // The connection dropped: again, later, a few times
  #cut() {
    this.#answered(this.link);
    this.#hangUp();
    // Not delivered for sure: again with the next connection (the server keeps one
    // copy of each side's phase for us)
    for (const n of this.notes) if (!this.seen.has(this.side + "/" + n.phase)) n.sent = false;
    if (this.mood && (!this.id || this.tries > 2)) return this.#end("closed");
    if (this.tries >= MAX_TRIES) return this.#end(this.mood ? "closed" : "unreachable");
    const wait = WAITS[Math.min(this.tries - 1, WAITS.length - 1)];
    this.#again(this.mood ? 500 : wait + this.clock.random() * wait / 4);
  }
  #again(ms) {
    this.#stop(this.retry);
    if (this.tries >= MAX_TRIES) return this.#end("closed");
    this.retry = this.#after(ms, () => this.#connect());
  }

  #send(m) {
    const l = this.link;
    l.count++;
    try { l.ws.send(JSON.stringify({ ...m, id: l.count.toString(16).padStart(4, "0") })); } catch { /* onclose says the rest */ }
  }

  #leave() {
    for (const n of this.notes) {
      if (n.sent) continue;
      n.sent = true;
      this.#send({ type: "add", phase: n.phase, body: n.body });
    }
  }

  // What there is to say once the mailbox is open, or while it's closed
  #say() {
    const l = this.link;
    if (!l) return;
    if (!this.mood) {
      if (l.open) this.#leave();
      return;
    }
    if (l.closing) return;
    if (!this.id) {
      // Its name is on its way: without it nothing can be closed. Never asked for: nothing to close.
      if (!l.claimed) this.#end("closed");
      return;
    }
    if (!l.welcomed) return;
    // After a wrong code what was left last still goes: with it the other side learns that it
    // was wrong, instead of waiting. After a cancel nothing more is said: Anna's code lives on
    // if nobody tried it yet.
    if (l.open && this.mood === "scary") this.#leave();
    l.closing = true;
    if (!this.let && !l.gaveBack) {
      l.gaveBack = this.gaveBack = true;
      this.#send({ type: "release", nameplate: this.number });
    } else l.let = true;
    this.#send({ type: "close", mailbox: this.id, mood: this.mood });
    this.#expect(l);
  }

  #message(l, data) {
    if (typeof data !== "string" || data.length > MAX_IN) return this.#cut();
    let m;
    try { m = JSON.parse(data); } catch { return this.#cut(); }
    if (!m || typeof m !== "object") return this.#cut();
    if (++l.got > MAX_MESSAGES) return this.#end("toomuch");
    switch (m.type) {
      case "welcome": return this.#welcome(l, m.welcome);
      case "claimed": return this.#claimed(l, m.mailbox);
      case "message": return this.#heard(l, m);
      case "released":
        l.let = this.let = true;
        if (l.closing && l.closed) this.#end("closed");
        return;
      case "closed":
        if (!l.closing) return;
        l.closed = true;
        this.#answered(l);
        if (l.let) this.#end("closed");
        else this.#expect(l);
        return;
      case "error": return this.#end(this.mood ? "closed" : m.error === "crowded" || m.error === "nobody" ? m.error : "refused");
      default:   // ack, pong, nameplates; newer servers may say more: nothing here needs it
    }
  }

  #welcome(l, w) {
    if (l.welcomed) return this.#cut();
    const wanted = w && typeof w === "object" ? w["permission-required"] : null;
    // Its last word: no second try
    if (w && w.error) return this.#end(this.mood ? "closed" : "refused");
    if (wanted && typeof wanted === "object" && Object.keys(wanted).length && !Object.hasOwn(wanted, "none")) return this.#end(this.mood ? "closed" : "refused");
    l.welcomed = true;
    this.#answered(l);
    if (this.mood && !this.id) return this.#end("closed");
    this.#send({ type: "bind", appid: this.app, side: this.side, client_version: ["zirah-help", "1"] });
    if (!this.id || !this.gaveBack) {
      l.claimed = true;
      this.#send({ type: "claim", nameplate: this.number });
      return this.#expect(l);
    }
    // The number was given back on a connection that dropped
    l.open = true;
    this.#send({ type: "open", mailbox: this.id });
    if (!this.let && !this.mood) {
      l.gaveBack = true;
      this.#send({ type: "release", nameplate: this.number });
    }
    this.#say();
  }

  #claimed(l, id) {
    if (!l.claimed || l.open) return;
    if (typeof id !== "string" || !id || id.length > 100) return this.#end("refused");
    if (this.id && this.id !== id) return this.#end("crowded");   // another mailbox under the same number: not ours
    const first = !this.id;
    this.id = id;
    l.open = true;
    this.#answered(l);
    this.#send({ type: "open", mailbox: id });
    this.#say();
    if (first && !this.mood) this.opened();
  }

  #heard(l, m) {
    if (!l.open || typeof m.side !== "string" || !m.side || m.side.length > 64 || typeof m.phase !== "string" || m.phase.length > 32) return;
    const key = m.side + "/" + m.phase;
    if (this.seen.has(key)) return;
    this.seen.add(key);
    if (m.side === this.side || this.mood) return;
    // Somebody is here: the number isn't needed any more
    if (!this.gaveBack) {
      this.gaveBack = l.gaveBack = true;
      this.#send({ type: "release", nameplate: this.number });
    }
    this.heard({ side: m.side, phase: m.phase, body: isHex(m.body) && m.body.length <= 4 * MAX_BODY ? m.body.toLowerCase() : "" });
  }
}

export const realClock = {
  set: (f, ms) => setTimeout(f, ms),
  clear: (t) => clearTimeout(t),
  now: () => performance.now(),
  random: () => Math.random(),
};
