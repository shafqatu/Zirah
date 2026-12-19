// SPDX-License-Identifier: GPL-3.0-or-later
// One visit, from "Ask to come in" to the end: the meeting point, the proof of the
// code, the direct connection, what's said over it (the same as
// src/friend/go/visit/helper.go). It draws nothing: help.js does.
import { Mailbox, realClock } from "./mailbox.js";
import { isCode } from "./code.js";
import { APP, prove } from "./proof.js";
import { FRIEND, HELPED, Meter, PIECE, goodName, read, readDetails, readVersion, version, withoutRelays, write } from "./rules.js";

const CHANNEL = "ferrix-help";
// How long each step may take
export const TIMES = { nobody: 35000, proof: 40000, details: 45000, gather: 1500, more: 120, link: 25000 };

export class Visit {
  /**
   * code "42-teapot-lantern-anchor", name; meeting, finder: where.js; ahead: a connection to the
   * meeting point made ahead (mailbox.js), or nothing.
   * on(what, detail): trying (a try after the first), proved (their name), linked, picture (a
   *   MediaStream), said (a message), shaky, steady, over (why, once).
   * over: nobody used wrong refused unreachable blocked lost bye rubbish setup left
   */
  constructor({ code, name, meeting, finder, on, ahead, socket, peer = globalThis.RTCPeerConnection, clock = realClock }) {
    Object.assign(this, { name, on, finder, peer, clock });
    this.done = "";
    this.linked = false;
    this.other = "";
    this.proved = false;
    this.heardOffer = false;
    this.pc = this.dc = this.box = null;
    this.timer = null;
    this.out = new Meter(100, 100);        // (the other side hears at most 120 a second)
    this.in = new Meter(60, 200, 20);
    if (!isCode(code) || !goodName(name) || !peer) return void this.#later(() => this.#end("setup"));
    this.ex = prove(code);
    // The search for this computer's own addresses starts now, so that they're there when the
    // answer is written ("pool": a browser that can't simply starts later)
    try { this.pc = new peer({ iceServers: finder ? [{ urls: "stun:" + finder }] : [], iceCandidatePoolSize: 1 }); } catch { return void this.#later(() => this.#end("setup")); }   // never a relay
    this.box = new Mailbox({
      address: meeting, number: code.split("-")[0], app: APP, side: this.ex.side, ahead, socket, clock,
      opened: () => this.#within(TIMES.nobody, () => this.#end(this.other ? "lost" : "nobody", "lonely")),
      trying: (n) => { if (n > 1) this.on("trying", n); },
      heard: (m) => { try { this.#note(m); } catch { this.#end(this.proved ? "blocked" : "wrong", "errory"); } },
      ended: (why) => this.#boxGone(why),
    });
    this.box.add("pake", this.ex.start);
  }

  #later(f) { this.clock.set(f, 0); }
  #within(ms, f) {
    if (this.timer) this.clock.clear(this.timer);
    this.timer = f ? this.clock.set(() => { this.timer = null; f(); }, ms) : null;
  }

  #boxGone(why) {
    if (this.done || this.linked || this.waitingForLink) return;   // (not needed any more)
    if (why === "crowded") return this.#end("used");
    if (why === "nobody" && !this.other) return this.#end("nobody");
    this.#end(this.other ? "lost" : why === "refused" || why === "toomuch" ? "refused" : "unreachable");
  }

  // A note in the mailbox. One other side, each phase once, in this order.
  #note({ side, phase, body }) {
    if (this.done) return;
    this.other ||= side;
    if (side !== this.other) return this.#end("wrong", "scary");
    if (phase === "pake") {
      if (this.ex.finish(body) !== true) return this.#end("wrong", "scary");
      const sealed = this.ex.seal("version", version(this.name));
      if (!sealed || !this.box.add("version", sealed)) return this.#end("lost", "errory");
      this.#within(TIMES.proof, () => this.#end("lost", "lonely"));
    } else if (phase === "version") {
      const name = readVersion(this.ex.open(side, "version", body));
      if (!name) return this.#end("wrong", "scary");
      this.proved = true;
      this.#within(TIMES.details, () => this.#end("lost", "lonely"));
      this.on("proved", name);
    } else if (phase === "0") {
      const plain = this.ex.open(side, "0", body);
      if (!plain || !this.proved || this.heardOffer) return this.#end("wrong", "scary");
      this.heardOffer = true;
      this.#connect(plain).catch(() => this.#end("blocked", "errory"));
    } else this.#end("lost", "errory");
  }

  // Straight to the other computer. They offered; this side answers with every address it found.
  async #connect(plain) {
    const sdp = readDetails(plain);
    if (!sdp) return this.#end("blocked", "errory");
    const pc = this.pc;
    pc.ondatachannel = (e) => this.#channel(e.channel);
    pc.ontrack = (e) => {
      if (e.track.kind !== "video" || this.stream) return e.track.stop();
      // As it comes, not smoothed out first: it's somebody's hand that is watched
      if (e.receiver) { try { e.receiver.jitterBufferTarget = 0; } catch { /* (a browser that decides itself) */ } e.receiver.playoutDelayHint = 0; }
      this.stream = e.streams[0] || new MediaStream([e.track]);
      this.on("picture", this.stream);
    };
    pc.onconnectionstatechange = () => {
      if (this.done) return;
      const s = pc.connectionState;
      if (s === "failed" || s === "closed") this.#end(this.linked ? "lost" : "blocked", "errory");
      else if (s === "disconnected" && this.linked) this.on("shaky");
      else if (s === "connected" && this.linked) this.on("steady");
    };
    await pc.setRemoteDescription({ type: "offer", sdp });
    await pc.setLocalDescription(await pc.createAnswer());
    await this.#gathered(pc);
    if (this.done) return;
    const note = this.ex.seal("0", JSON.stringify({ sdp: withoutRelays(pc.localDescription.sdp) }));
    this.waitingForLink = true;
    if (!note || !this.box.add("0", note)) return this.#end("blocked", "errory");
    this.#within(TIMES.link, () => this.#end("blocked", "errory"));
  }

  // Until every address is found; or a moment after the finder's first answer; or so long. (One
  // question that nobody answers, IPv6 that leads nowhere, would hold it up for many seconds.)
  #gathered(pc) {
    return new Promise((done) => {
      if (pc.iceGatheringState === "complete") return done();
      let t = this.clock.set(done, TIMES.gather), first = true;
      pc.addEventListener("icegatheringstatechange", () => {
        if (pc.iceGatheringState !== "complete") return;
        this.clock.clear(t);
        done();
      });
      const found = (line) => {
        if (!first || !/ typ srflx /.test(line)) return;
        first = false;
        this.clock.clear(t);
        t = this.clock.set(done, TIMES.more);
      };
      pc.addEventListener("icecandidate", (e) => found(e.candidate?.candidate ?? ""));
      found(pc.localDescription?.sdp ?? "");
    });
  }

  #channel(dc) {
    if (this.dc || dc.label !== CHANNEL) return dc.close();   // one channel, theirs
    this.dc = dc;
    dc.binaryType = "arraybuffer";
    dc.onmessage = (e) => this.#heard(e.data);
    dc.onclose = () => this.#end(this.linked ? "lost" : "blocked", "errory");
    const open = () => {
      if (this.linked || this.done) return;
      this.linked = true;
      this.#within(0, null);
      this.box.close("happy");   // they have each other: the meeting point isn't needed any more
      this.ex.forget();
      this.on("linked");
    };
    if (dc.readyState === "open") open();
    else dc.onopen = open;
  }

  #heard(data) {
    if (this.done) return;
    const m = this.in.take(1, this.clock.now()) ? read(data, HELPED) : null;
    if (!m) {
      if (this.in.bad()) this.#end("rubbish");
      return;
    }
    if (m.t === "bye") return this.#end("bye");
    this.on("said", m);
  }

  /** Says something to the other computer. Pointing and moving may be left out when there's
   *  too much at once; false: it wasn't said. */
  say(m) {
    const raw = write(m, FRIEND);
    if (!raw || !this.dc || this.dc.readyState !== "open") return false;
    const room = this.out.take(1, this.clock.now());
    if (!room && (m.t === "at" || m.t === "away" || m.t === "move" || m.t === "wheel")) return false;
    try { this.dc.send(raw); } catch { return false; }
    return true;
  }

  /** Sends a file's bytes after "file-yes": pieces of 16 KB, no faster than they leave. part(0…1);
   *  resolves true when all went, false when it was stopped or couldn't be read. */
  async send(file, part, stopped = () => false) {
    const dc = this.dc, from = this.clock.now();
    dc.bufferedAmountLowThreshold = 256 * 1024;
    for (let at = 0; at < file.size; at += PIECE) {
      // A 10 MB a second at most: the other side ends a visit that pours more into it
      const early = at / 10e6 * 1000 - (this.clock.now() - from);
      if (early > 50) await new Promise((r) => this.clock.set(r, early));
      while (!stopped() && !this.done && dc.readyState === "open" && dc.bufferedAmount > 1024 * 1024)
        await new Promise((r) => { const t = this.clock.set(r, 500); dc.addEventListener("bufferedamountlow", () => { this.clock.clear(t); r(); }, { once: true }); });
      const piece = await file.slice(at, at + PIECE).arrayBuffer().catch(() => null);
      if (stopped() || this.done || dc.readyState !== "open" || !piece || piece.byteLength !== Math.min(PIECE, file.size - at)) return false;
      dc.send(piece);
      part(Math.min(1, (at + PIECE) / file.size));
    }
    return true;
  }

  /** Cancel, or Leave. now: the page is going away this moment. */
  leave(now = false) {
    if (this.done) return;
    this.say({ t: "bye" });
    this.#end("left", this.linked ? "happy" : "lonely", now);
  }

  #end(why, mood = "errory", now = false) {
    if (this.done) return;
    this.done = why;
    this.#within(0, null);
    if (this.box) this.box.close(mood);
    if (this.ex) this.ex.forget();
    const pc = this.pc, dc = this.dc;
    if (dc) dc.onclose = dc.onmessage = null;
    if (pc) {
      pc.onconnectionstatechange = pc.ontrack = pc.ondatachannel = null;
      // (the goodbye goes first)
      if (!now) this.clock.set(() => pc.close(), why === "left" ? 200 : 0);
    }
    this.on("over", why);
  }
}
