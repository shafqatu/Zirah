// SPDX-License-Identifier: GPL-3.0-or-later
// The meeting point (../meeting/): node meeting.mjs
// First its rules with connections on paper, then serve.mjs itself with the page's own side.
import assert from "node:assert/strict";
import { randomBytes } from "node:crypto";
import { request } from "node:http";
import { connect } from "node:net";
import { APP, CLAIMS, CONNECTIONS, HOLD, LIFE, MISSES, Meeting, NUMBERS, REGIONS, WINDOW, oneHome, regionOf } from "../meeting/meeting.js";
import { meetingServer } from "../meeting/serve.mjs";
import { Ahead, Mailbox } from "../../../website/help/mailbox.js";

let count = 0, failed = 0;
async function test(name, f) {
  count++;
  const late = new Promise((_, no) => { setTimeout(() => no(new Error("stuck")), 10000).unref(); });
  try { await Promise.race([f(), late]); console.log("ok   " + name); } catch (e) { failed++; console.log("FAIL " + name + "\n     " + (e.stack || e)); }
}

/** A meeting point on paper. nap(): everything it only had in mind is gone, as on Cloudflare. */
function place(more = {}) {
  const p = { t: 1e12, boxes: new Map(), alarm: null, lines: [], puts: 0, reads: 0 };
  const store = {
    get: async (k) => (p.reads++, structuredClone(p.boxes.get(k))), put: async (k, v) => { p.puts++; p.boxes.set(k, structuredClone(v)); },
    delete: async (k) => { p.boxes.delete(k); }, list: async () => (p.reads += p.boxes.size, [...p.boxes]), wake: async (at) => { p.alarm = at; }, waking: async () => p.alarm,
  };
  const start = () => { p.meeting = new Meeting({ store, now: () => p.t, region: 0, ...more }); };
  start();
  p.nap = () => { start(); for (const c of p.lines) if (!c.over) { c.kept = structuredClone(c.saved); p.meeting.back(c); } };
  p.later = async (ms) => {
    const until = p.t + ms;
    while (p.alarm !== null && p.alarm <= until) { p.t = Math.max(p.t, p.alarm); p.alarm = null; p.nap(); p.meeting.due = 0; await p.meeting.tick(); }
    p.t = until;
  };
  p.line = async (address = "192.0.2.1") => {
    const c = { address, kept: {}, got: [], over: null, keep() { c.saved = structuredClone(c.kept); }, send: (m) => { assert.ok(!c.over); c.got.push(m); }, close: (code, why) => { c.over = why; } };
    p.lines.push(c);
    await p.meeting.opened(c);
    c.say = async (m) => { c.got.length = 0; await p.meeting.said(c, typeof m === "string" ? m : JSON.stringify({ id: "1", ...m })); return c.got.at(-1); };
    c.bind = (side) => c.say({ type: "bind", appid: APP, side, client_version: ["zirah-help", "1"] });
    return c;
  };
  return p;
}
const A = "aaaaaaaaaa", B = "bbbbbbbbbb", C = "cccccccccc";
/** The mailboxes in the store (beside them it keeps how often each home asked: "homes"). */
const boxes = (p) => [...p.boxes].filter(([k]) => k.startsWith("box:")).map(([, b]) => b);

/** Anna with a number, Sam with it too. */
async function two(p) {
  const a = await p.line(), b = await p.line("198.51.100.7");
  await a.bind(A); await b.bind(B);
  const { nameplate } = await a.say({ type: "allocate" }), { mailbox } = await a.say({ type: "claim", nameplate });
  await a.say({ type: "open", mailbox });
  assert.deepEqual(await b.say({ type: "claim", nameplate }), { type: "claimed", mailbox });
  await b.say({ type: "open", mailbox });
  return { a, b, nameplate, mailbox };
}

await test("two meet, leave their notes, and nothing is left of them", async () => {
  for (const naps of [false, true]) {
    const p = place(), nap = () => naps && p.nap();
    const a = await p.line();
    assert.deepEqual(a.got, [{ type: "welcome", welcome: {} }]);
    await a.bind(A); nap();
    const { type, nameplate } = await a.say({ type: "allocate" }); nap();
    assert.equal(type, "allocated");
    assert.ok(/^[1-9][0-9]?$/.test(nameplate) && regionOf(nameplate) === 0, nameplate);
    const { mailbox } = await a.say({ type: "claim", nameplate }); nap();
    await a.say({ type: "open", mailbox });
    await a.say({ type: "add", phase: "pake", body: "aa" }); nap();
    assert.deepEqual(a.got, [{ type: "message", side: A, phase: "pake", body: "aa" }]);   // (its own too: so it knows that it's there)
    const b = await p.line("2001:db8::1");
    await b.bind(B); nap();
    assert.equal((await b.say({ type: "claim", nameplate })).mailbox, mailbox); nap();
    assert.deepEqual(await b.say({ type: "open", mailbox }), { type: "message", side: A, phase: "pake", body: "aa" }); nap();
    await b.say({ type: "release", nameplate }); await a.say({ type: "release", nameplate }); nap();
    a.got.length = 0;
    await b.say({ type: "add", phase: "pake", body: "bb" });
    assert.deepEqual(a.got, [{ type: "message", side: B, phase: "pake", body: "bb" }]);
    await b.say({ type: "add", phase: "pake", body: "cc" });   // said twice: the first stands
    assert.equal(b.got.length, 0);
    assert.deepEqual(await a.say({ type: "close", mailbox, mood: "happy" }), { type: "closed" }); nap();
    assert.equal(boxes(p).length, 1);
    assert.deepEqual(await b.say({ type: "close", mailbox, mood: "happy" }), { type: "closed" });
    assert.equal(boxes(p).length, 0);
    assert.ok(p.puts <= 12, String(p.puts));
    // What's left: how often the two homes asked, for ten minutes, by a scrambled code
    const homes = JSON.stringify(p.boxes.get("homes"));
    assert.equal(Object.keys(p.boxes.get("homes").at).length, 2);
    for (const address of ["192.0.2.1", "2001:db8::", "2001:db8:0:0::"]) assert.ok(!homes.includes(address), homes);
    await p.later(LIFE);
    assert.equal(p.boxes.size, 0);
  }
});

await test("a third one gets nothing, whatever it calls itself", async () => {
  const p = place(), { nameplate, mailbox } = await two(p);
  const c = await p.line("203.0.113.5");
  await c.bind(C);
  assert.deepEqual(await c.say({ type: "release", nameplate }), { type: "released" });
  assert.equal((await c.say({ type: "claim", nameplate })).error, "crowded");
  assert.equal((await c.say({ type: "open", mailbox })).error, "crowded");
  assert.equal((await c.say({ type: "add", phase: "0", body: "aa" })).error, "nobody");
  assert.deepEqual(await c.say({ type: "close", mailbox, mood: "errory" }), { type: "closed" });
  assert.equal(boxes(p).length, 1);
  assert.equal((await c.say({ type: "list" })).error, "unknown");
  for (const side of ["constructor", "__proto__", "toString", "", "AAAAAAAAAA", 5, null, "a".repeat(11)]) {
    const d = await p.line("203.0.113.6");
    await d.bind(side);
    assert.ok(d.over, String(side));
  }
});

await test("a number that nobody has is answered at once", async () => {
  const p = place(), c = await p.line();
  await c.bind(A);
  let i = 0;
  for (const n of ["1", "10", "2", "0", "", "-1", "1e1", "9999999", "__proto__", 1, null, {}, undefined]) {
    c.address = "192.0.2." + ++i;   // (each a home of its own: one has five such tries)
    assert.equal((await c.say({ type: "claim", nameplate: n })).error, "nobody", String(n));
  }
  for (const m of ["", "1", "1-00", null, 5, "x".repeat(1000)]) assert.equal((await c.say({ type: "open", mailbox: m })).error, "nobody", String(m));
});

await test("numbers that nobody has: five tries, then nothing is told, though it naps", async () => {
  const p = place(), host = await p.line("203.0.113.50");
  await host.bind(C);
  const { nameplate } = await host.say({ type: "allocate" });
  const answers = [];
  for (let i = 0; i < 12; i++) {
    // a new connection for each, and a nap between: as a sweep would
    const c = await p.line("2001:db8:1:2:" + i.toString(16) + "::9");
    await c.bind(A);
    answers.push((await c.say({ type: "claim", nameplate: String(i * 9 + 100) })).error);
    c.over = "x"; p.meeting.gone(c);
    p.nap();
  }
  assert.deepEqual(answers, [...Array(MISSES).fill("nobody"), ...Array(12 - MISSES).fill("too many")]);
  // …nor whether somebody has that one: the live number gets the same answer
  const d = await p.line("2001:db8:1:2::77");
  await d.bind(A);
  assert.equal((await d.say({ type: "claim", nameplate })).error, "too many");
  assert.equal(Object.keys(boxes(p)[0].named).length, 1);   // (and it stays the friend's)
  // Another home has its own five
  const o = await p.line("2001:db8:1:3::9");
  await o.bind(A);
  assert.equal((await o.say({ type: "claim", nameplate: "1000" })).error, "nobody");
  // Ten minutes later that one may again
  await p.later(WINDOW);
  const e = await p.line("2001:db8:1:2::9");
  await e.bind(B);
  assert.equal((await e.say({ type: "claim", nameplate: "1000" })).error, "nobody");
});

await test("others' numbers: five in ten minutes, also when they come at once", async () => {
  const p = place(), numbers = [];
  for (let i = 0; i < 8; i++) {
    const h = await p.line("198.51.100." + i);
    await h.bind(C);
    numbers.push((await h.say({ type: "allocate" })).nameplate);
  }
  const sides = ["1111111111", "2222222222", "3333333333", "4444444444", "5555555555", "6666666666", "7777777777", "8888888888"];
  const lines = await Promise.all(numbers.map(async (n, i) => { const c = await p.line("192.0.2.9"); await c.bind(sides[i]); return c; }));
  // All at the same moment, as a sweep with many connections would: five get through, no more
  const got = await Promise.all(lines.map((c, i) => c.say({ type: "claim", nameplate: numbers[i] })));
  assert.equal(got.filter((m) => m.type === "claimed").length, CLAIMS, JSON.stringify(got));
  assert.equal(got.filter((m) => m.error === "too many").length, numbers.length - CLAIMS);
  // Then a number that nobody has isn't answered either
  assert.equal((await lines[0].say({ type: "claim", nameplate: "4000" })).error, "too many");
  // What a friend asks for again (a dropped line, the same side) isn't counted
  const first = lines[got.findIndex((m) => m.type === "claimed")];
  assert.equal((await first.say({ type: "claim", nameplate: numbers[lines.indexOf(first)] })).type, "claimed");
  // And misses that come at once: five
  const q = place(), many = await Promise.all(Array.from({ length: 12 }, async () => { const c = await q.line("192.0.2.10"); await c.bind(A); return c; }));
  const missed = await Promise.all(many.map((c, i) => c.say({ type: "claim", nameplate: String(9 * i + 1) })));
  assert.equal(missed.filter((m) => m.error === "nobody").length, MISSES);
});

await test("making numbers: one a connection, three at once, ten in ten minutes, though it naps", async () => {
  const p = place(), made = [];
  const make = async () => { const c = await p.line("192.0.2.20"); await c.bind(A); const m = await c.say({ type: "allocate" }); p.nap(); return [c, m]; };
  for (let i = 0; i < HOLD; i++) made.push(await make());
  assert.ok(made.every(([, m]) => m.type === "allocated"));
  const [c0] = made[0];
  assert.equal((await c0.say({ type: "allocate" })).error, "too many");   // (one a connection)
  assert.equal((await make())[1].error, "too many");                      // (three at once)
  // One that's closed by its maker doesn't count any more, nor one a stranger keeps open
  const [, { nameplate }] = made[0], box = boxes(p).find((b) => b.number === nameplate);
  const stranger = await p.line("203.0.113.66");
  await stranger.bind(B);
  await stranger.say({ type: "claim", nameplate });
  await stranger.say({ type: "open", mailbox: box.id });
  await c0.say({ type: "open", mailbox: box.id });
  await c0.say({ type: "close", mailbox: box.id, mood: "scary" });
  assert.equal(boxes(p).length, HOLD);
  for (let i = HOLD; i < NUMBERS; i++) {
    const [c, m] = await make();
    assert.equal(m.type, "allocated", String(i));
    await c.say({ type: "open", mailbox: boxes(p).find((b) => b.number === m.nameplate).id });
    await c.say({ type: "close", mailbox: boxes(p).find((b) => b.number === m.nameplate).id });
  }
  assert.equal((await make())[1].error, "too many");   // (ten in all)
  // Another home makes its own
  const o = await p.line("192.0.2.21");
  await o.bind(A);
  assert.equal((await o.say({ type: "allocate" })).type, "allocated");
  await p.later(WINDOW);
  assert.equal((await make())[1].type, "allocated");
});

await test("what's counted costs a few writes, and a sweep no more than its tries", async () => {
  const p = place();
  for (let i = 0; i < 40; i++) { const c = await p.line("192.0.2.30"); await c.bind(A); await c.say({ type: "claim", nameplate: String(9 * i + 1) }); await c.say({ type: "allocate" }); }
  // five misses, three numbers (as many as one may have at once) and their mailboxes: nothing more
  assert.equal(p.puts, MISSES + 2 * Math.min(NUMBERS, HOLD));
  // Many homes: the oldest are let go of, the store stays small
  const q = place();
  for (let i = 0; i < 2100; i++) { const c = await q.line("10." + (i >> 8) + "." + (i & 255) + ".1"); await c.bind(A); await c.say({ type: "claim", nameplate: "1" }); c.over = "x"; q.meeting.gone(c); }
  assert.equal(Object.keys(q.boxes.get("homes").at).length, 2000);
  // A number made reads its own home's mailboxes and a few free numbers, never all the place's
  // (Cloudflare counts each one read: many homes with three each would use up the day's)
  const r = place();
  for (let i = 0; i < 300; i++) { const c = await r.line("10.1." + (i >> 8) + "." + (i & 255)); await c.bind(A); await c.say({ type: "allocate" }); }
  assert.ok(boxes(r).length >= 290);
  for (let i = 0; i < 3; i++) {
    const c = await r.line("10.2.0.1"), before = r.reads;
    await c.bind(A);
    assert.ok((await c.say({ type: "allocate" })).nameplate);
    assert.ok(r.reads - before <= 30, String(r.reads - before));
  }
  const c = await r.line("10.2.0.1");
  await c.bind(A);
  assert.equal((await c.say({ type: "allocate" })).error, "too many");   // (three at once)
});

await test("numbers: short while there are any, always this region's", async () => {
  for (let region = 0; region < REGIONS; region++) {
    const p = place({ region }), seen = new Set();
    for (let i = 0; i < 60; i++) {
      const c = await p.line("10.0.0." + i);
      await c.bind(A);
      const { nameplate } = await c.say({ type: "allocate" });
      assert.equal(regionOf(nameplate), region);
      assert.ok(!seen.has(nameplate));
      if (i < 4) assert.ok(Number(nameplate) < 1000);
      assert.ok(Number(nameplate) <= 999999);
      seen.add(nameplate);
      // (a second number on the same connection)
      await c.say({ type: "open", mailbox: p.boxes.get("box:" + nameplate).id });
      assert.equal((await c.say({ type: "allocate" })).error, "too many");
    }
  }
});

await test("everything goes after eleven minutes, also after naps", async () => {
  const p = place(), { a, b } = await two(p);
  await p.later(LIFE - 60000);
  p.nap();
  const c = await p.line("203.0.113.9");   // (somebody new doesn't put it off)
  assert.equal(boxes(p).length, 1);
  assert.equal(a.over, null);
  await p.later(60001);
  assert.equal(p.boxes.size, 0);   // (also how often they asked)
  assert.ok(a.over && b.over);
  assert.equal(c.over, null);
  await p.later(LIFE);
  assert.ok(c.over);
  assert.equal(p.alarm, null);
});

await test("nonsense, too much, too long: the connection ends, the rest stays", async () => {
  const p = place(), { a, b, nameplate, mailbox } = await two(p);
  for (const junk of ["", "{", "null", "5", "[]", "{}", '{"type":5}', new ArrayBuffer(8), "x".repeat(50000), JSON.stringify({ type: "bind", appid: "other", side: A }), JSON.stringify({ type: "claim", nameplate })]) {
    const c = await p.line("203.0.113.1");
    await c.say(junk);
    assert.ok(c.over, String(junk).slice(0, 40));
    assert.equal(c.got.at(-1).type, "error");
  }
  for (const m of [{ phase: "", body: "aa" }, { phase: "x".repeat(33), body: "aa" }, { phase: "0", body: "a" }, { phase: "0", body: "zz" }, { phase: "0", body: 5 }, { phase: 1, body: "aa" }, { phase: "0", body: "aa".repeat(20481) }]) {
    const c = await p.line("203.0.113.2");
    await c.bind(B);
    await c.say({ type: "open", mailbox });
    await c.say({ type: "add", ...m });
    assert.ok(c.over, JSON.stringify(m).slice(0, 60));
  }
  for (let i = 0; i < 20 && !b.over; i++) await b.say({ type: "add", phase: "p" + i, body: "aa" });
  assert.equal(b.got.at(-1).error, "too many");
  for (let i = 0; i < 60 && !b.over; i++) await b.say({ type: "ping" });
  assert.ok(b.over);
  assert.equal(a.over, null);
  assert.equal(boxes(p).length, 1);
  assert.equal(boxes(p)[0].notes.length, 8);
});

await test("closed for a while: everybody is told, nobody gets in", async () => {
  const p = place({ closed: "Back on Monday" }), c = await p.line();
  assert.deepEqual(c.got, [{ type: "welcome", welcome: { error: "Back on Monday" } }]);
  await c.bind(A);
  assert.ok(c.over);
});

await test("one home is one address", () => {
  assert.equal(oneHome("192.0.2.7"), "192.0.2.7");
  assert.equal(oneHome("::ffff:192.0.2.7"), "192.0.2.7");
  for (const a of ["2001:db8:1:2::1", "2001:0db8:1:2:3:4:5:6", "2001:db8:1:2:ffff::", "2001:db8:1:2::5%en0"]) assert.equal(oneHome(a), "2001:db8:1:2::", a);
  assert.notEqual(oneHome("2001:db8:1:3::1"), oneHome("2001:db8:1:2::1"));
  assert.equal(oneHome("::1"), "0:0:0:0::");
});

// ---- the real thing, on this computer

const { server, meeting, boxes: kept } = meetingServer({ pages: ["https://shafqatu.github.io"] });
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const port = server.address().port, address = `ws://127.0.0.1:${port}/v1`;
const until = async (f, what) => { for (let i = 0; i < 400; i++) { if (f()) return; await new Promise((r) => setTimeout(r, 5)); } throw new Error("never: " + what); };
const rawUpgrade = (headers, path = "/v1") => new Promise((done) => {
  const q = request({ port, host: "127.0.0.1", path, headers: { connection: "Upgrade", upgrade: "websocket", "sec-websocket-version": "13", "sec-websocket-key": randomBytes(16).toString("base64"), ...headers } });
  q.on("upgrade", (r, socket) => { done([r.statusCode, socket]); });
  q.on("response", (r) => { r.resume(); done([r.statusCode]); });
  q.on("error", () => done([0]));
  q.end();
});

await test("serve.mjs and the page's side of it: a whole meeting", async () => {
  const desk = new WebSocket(address), got = [];
  desk.onmessage = (e) => got.push(JSON.parse(e.data));
  const say = (m) => desk.send(JSON.stringify(m));
  await until(() => got[0]?.type === "welcome", "welcome");
  say({ type: "bind", appid: APP, side: A });
  say({ type: "allocate" });
  await until(() => got.length === 2, "number");
  const number = got[1].nameplate;
  say({ type: "claim", nameplate: number });
  await until(() => got.length === 3, "mailbox");
  say({ type: "open", mailbox: got[2].mailbox });
  say({ type: "add", phase: "pake", body: "aa".repeat(20000) });
  await until(() => got.length === 4, "note");
  const heard = [], ended = [], ahead = new Ahead(address);
  await until(() => ahead.early.length, "the early welcome");
  const box = new Mailbox({ address, number, app: APP, side: B, ahead, heard: (m) => heard.push(m), ended: (w) => ended.push(w) });
  box.add("pake", "bb");
  await until(() => heard.length && got.length === 5, "both notes");
  assert.equal(heard[0].body.length, 40000);
  assert.deepEqual(got[4], { type: "message", side: B, phase: "pake", body: "bb" });
  box.close("happy");
  say({ type: "close", mailbox: got[2].mailbox });
  await until(() => ended.length && ![...kept.keys()].some((k) => k.startsWith("box:")), "the end");
  assert.deepEqual(ended, ["closed"]);
  desk.close();
  await until(() => !meeting.here.size, "nobody there");
  const nobody = [];
  new Mailbox({ address, number, app: APP, side: B, heard() {}, ended: (w) => nobody.push(w) });
  await until(() => nobody.length, "an answer");
  assert.deepEqual(nobody, ["nobody"]);
});

await test("serve.mjs: only Zirah's own pages, only its one address, only so many", async () => {
  const statuses = [];
  for (const [h, path] of [[{}], [{ origin: "https://shafqatu.github.io" }], [{ origin: "http://127.0.0.1:8000" }], [{ origin: "https://evil.example" }], [{ origin: "https://shafqatu.github.io.evil.example" }], [{ origin: "null" }], [{}, "/v1?n=42"], [{}, "/v1?n=x"], [{}, "/v2"]]) {
    const [status, socket] = await rawUpgrade(h, path);
    statuses.push(status);
    socket?.destroy();
  }
  assert.deepEqual(statuses, [101, 101, 101, 403, 403, 403, 101, 400, 404]);
  await until(() => !meeting.here.size, "nobody there");
  const open = [];
  for (let i = 0; i < CONNECTIONS; i++) open.push(await rawUpgrade({}));
  assert.ok(open.every(([s]) => s === 101));
  assert.equal((await rawUpgrade({}))[0], 429);
  for (const [, s] of open) s.destroy();
  await until(() => !meeting.here.size, "nobody there");
});

await test("serve.mjs: broken frames end one connection and nothing else", async () => {
  const frame = (first, body, mask = true) => Buffer.concat([Buffer.from([first, (mask ? 0x80 : 0) | body.length]), mask ? Buffer.alloc(4) : Buffer.alloc(0), Buffer.from(body)]);
  for (const f of [frame(0x81, "x", false), Buffer.from([0x81, 0xff, 0, 0, 0, 0, 255, 255, 255, 255]), frame(0x81, "nonsense"), frame(0x88, ""), randomBytes(300), Buffer.concat(Array.from({ length: 700 }, () => frame(0x01, "x".repeat(100))))]) {
    const [, s] = await rawUpgrade({});
    s.on("error", () => {});
    let over = false;
    s.on("close", () => { over = true; });
    s.resume();
    s.write(f);
    if (f.length === 300) s.destroy();
    await until(() => over, "the end of it");
  }
  const s = connect(port, "127.0.0.1");
  s.on("error", () => {});
  s.resume();
  s.write("no web browser\r\n\r\n");
  await new Promise((r) => s.on("close", r));
  // In pieces, with a ping between them
  const ws = new WebSocket(address);
  await until(() => ws.readyState === 1, "still there");
  ws.close();
  const [, t] = await rawUpgrade({});
  let got = Buffer.alloc(0);
  t.on("data", (b) => { got = Buffer.concat([got, b]); });
  t.write(Buffer.concat([frame(0x01, '{"type":'), frame(0x89, "hi"), frame(0x80, '"ping"}')]));
  await until(() => got.includes("pong"), "an answer");
  assert.ok(got.includes(Buffer.from([0x8a, 2, 0x68, 0x69])));
  t.destroy();
});

server.close();
server.closeAllConnections();
console.log(failed ? `\n${failed} of ${count} FAILED` : `\nall ${count} pass`);
process.exit(failed ? 1 : 0);
