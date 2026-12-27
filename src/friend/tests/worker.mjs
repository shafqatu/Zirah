// SPDX-License-Identifier: GPL-3.0-or-later
// The meeting point's coat for Cloudflare (../meeting/worker.js): node worker.mjs
// Cloudflare's own parts are played by small stand-ins here: its sockets that outlive a nap, its
// storage, its alarm. What they can't show is Cloudflare itself (../meeting/README.md, "Try it").
import assert from "node:assert/strict";
import { registerHooks } from "node:module";
import { APP, LIFE, MISSES, WINDOW, regionOf } from "../meeting/meeting.js";

registerHooks({
  resolve: (what, context, next) => what === "cloudflare:workers" ? { url: "stand-in:workers", shortCircuit: true } : next(what, context),
  load: (url, context, next) => url === "stand-in:workers" ? { format: "module", shortCircuit: true, source: "export class DurableObject { constructor(ctx, env) { this.ctx = ctx; this.env = env; } }" } : next(url, context),
});

/** One end of a socket. What's said to the far end arrives at once. */
class End {
  constructor() { this.got = []; this.over = null; }
  send(text) { if (this.over) throw new Error("closed"); this.far.got.push(JSON.parse(text)); }
  close(code, why = "") { if (this.over) return; this.over = this.far.over = { code, why }; }
  serializeAttachment(o) { this.kept = structuredClone(o); }
  deserializeAttachment() { return this.kept === undefined ? null : structuredClone(this.kept); }
}
globalThis.WebSocketPair = class { constructor() { this[0] = new End(); this[1] = new End(); this[0].far = this[1]; this[1].far = this[0]; } };
const Plain = globalThis.Response;
globalThis.Response = class { constructor(body, init = {}) { if (init.status === 101) return { status: 101, webSocket: init.webSocket }; return new Plain(body, init); } };

const { default: worker, MeetingPoint } = await import("../meeting/worker.js");

/** Cloudflare's side: the objects by their names, each with its storage, sockets and alarm. */
function cloud(vars = {}) {
  const objects = new Map(), env = { PAGES: "https://shafqatu.github.io https://zirah.example", CLOSED: "", ...vars };
  const make = (o) => { o.it = new MeetingPoint(o.ctx, env); };
  env.MEETING = {
    idFromName: (name) => name,
    get: (id, options) => {
      if (!objects.has(id)) {
        const kept = new Map(), o = { id, options, sockets: [], alarm: null, kept };
        o.ctx = {
          storage: {
            get: async (k) => structuredClone(kept.get(k)), put: async (k, v) => { kept.set(k, structuredClone(v)); }, delete: async (k) => kept.delete(k),
            list: async ({ prefix }) => new Map([...kept].filter(([k]) => k.startsWith(prefix))), setAlarm: async (at) => { o.alarm = at; }, getAlarm: async () => o.alarm,
          },
          getWebSockets: () => o.sockets.filter((s) => !s.over), acceptWebSocket: (s) => { o.sockets.push(s); s.home = o; },
        };
        o.nap = () => make(o);
        o.ring = async () => { o.alarm = null; make(o); await o.it.alarm(); };
        make(o);
        objects.set(id, o);
      }
      return { fetch: (q) => objects.get(id).it.fetch(q) };
    },
  };
  const knock = (path, headers = {}, cf = { continent: "EU", longitude: "11.9" }) => {
    const q = new Request("https://meeting.example" + path, { headers: { "cf-connecting-ip": "192.0.2.1", ...headers } });
    q.cf = cf;
    return worker.fetch(q, env);
  };
  const come = async (path = "/v1", headers = {}, cf) => {
    const a = await knock(path, { upgrade: "websocket", ...headers }, cf);
    assert.equal(a.status, 101);
    const mine = a.webSocket, there = mine.far;
    const say = async (m) => { mine.got.length = 0; await there.home.it.webSocketMessage(there, JSON.stringify({ id: "1", ...m })); return mine.got.at(-1); };
    return { mine, there, say, bind: (side) => say({ type: "bind", appid: APP, side, client_version: ["zirah-help", "1"] }), leave: () => { mine.close(1000); there.home.it.webSocketClose(there); } };
  };
  return { objects, knock, come };
}

let failed = 0, count = 0;
async function test(name, f) {
  count++;
  try { await f(); console.log("ok   " + name); } catch (e) { failed++; console.log("FAIL " + name + "\n     " + (e.stack || e)); }
}
const A = "aaaaaaaaaa", B = "bbbbbbbbbb";

await test("a whole meeting, with a nap after every word", async () => {
  for (const naps of [false, true]) {
    const c = cloud(), a = await c.come(), home = a.there.home, nap = () => naps && home.nap();
    assert.deepEqual(a.mine.got, [{ type: "welcome", welcome: {} }]);
    nap(); await a.bind(A); nap();
    const { nameplate } = await a.say({ type: "allocate" }); nap();
    assert.equal(home.id, "region " + regionOf(nameplate));
    const { mailbox } = await a.say({ type: "claim", nameplate }); nap();
    await a.say({ type: "open", mailbox }); nap();
    // Sam asks from the other side of the world, and is brought to the same place by the number
    const b = await c.come("/v1?n=" + nameplate, { origin: "https://shafqatu.github.io" }, { continent: "OC", longitude: "151" });
    assert.equal(b.there.home, home);
    await b.bind(B); nap();
    assert.deepEqual(await b.say({ type: "claim", nameplate }), { type: "claimed", mailbox }); nap();
    await b.say({ type: "open", mailbox }); nap();
    a.mine.got.length = 0;
    await b.say({ type: "add", phase: "pake", body: "c0de" }); nap();
    assert.deepEqual(a.mine.got, [{ type: "message", side: B, phase: "pake", body: "c0de" }]);
    await a.say({ type: "close", mailbox, mood: "happy" }); nap();
    await b.say({ type: "close", mailbox, mood: "happy" }); nap();
    a.leave(); b.leave();
    // Left: how often the two homes asked, by scrambled codes, until their ten minutes are over
    assert.deepEqual([...home.kept.keys()].filter((k) => k !== "region"), ["homes"]);
    assert.ok(!JSON.stringify(home.kept.get("homes")).includes("192.0.2.1"));
    const real = Date.now;
    try { Date.now = () => real() + LIFE + 1000; await home.ring(); } finally { Date.now = real; }
    assert.deepEqual([...home.kept.keys()], ["region"]);
  }
});

await test("everybody goes to the place near them", async () => {
  const near = [[{ continent: "NA", longitude: "-122" }, 0, "wnam"], [{ continent: "NA", longitude: "-74" }, 1, "enam"], [{ continent: "SA", longitude: "-46" }, 2, "sam"], [{ continent: "EU", longitude: "-0.1" }, 3, "weur"], [{ continent: "EU", longitude: "21" }, 4, "eeur"],
    [{ continent: "AS", longitude: "74" }, 5, "apac"], [{ continent: "AS", longitude: "46" }, 8, "me"], [{ continent: "OC", longitude: "151" }, 6, "oc"], [{ continent: "AF", longitude: "36" }, 7, "afr"], [{}, 3, "weur"]];
  for (const [cf, region, hint] of near) {
    const c = cloud(), a = await c.come("/v1", {}, cf);
    assert.equal(a.there.home.id, "region " + region);
    assert.deepEqual(a.there.home.options, { locationHint: hint });
    await a.bind(A);
    assert.equal(regionOf((await a.say({ type: "allocate" })).nameplate), region);
  }
});

await test("only Zirah's pages, only its one address, only numbers", async () => {
  const c = cloud(), up = { upgrade: "websocket" };
  const status = async (...a) => (await c.knock(...a)).status;
  assert.deepEqual(await Promise.all([status("/v1", up), status("/v1", { ...up, origin: "https://shafqatu.github.io" }), status("/v1", { ...up, origin: "https://zirah.example" })]), [101, 101, 101]);
  assert.deepEqual(await Promise.all(["https://evil.example", "null", "https://shafqatu.github.io.evil.example", "http://shafqatu.github.io"].map((origin) => status("/v1", { ...up, origin }))), [403, 403, 403, 403]);
  assert.deepEqual(await Promise.all([status("/"), status("/v2", up), status("/v1"), status("/v1?n=x", up), status("/v1?n=0", up), status("/v1?n=", up), status("/v1?n=99999999999", up)]), [404, 404, 426, 400, 400, 400, 400]);
  assert.equal((await cloud({ PAGES: undefined }).knock("/v1", { ...up, origin: "https://shafqatu.github.io" })).status, 403);
});

await test("too many from one home, at the door and inside", async () => {
  const keys = [], c = cloud({ DOOR: { limit: async ({ key }) => { keys.push(key); return { success: keys.filter((k) => k === key).length <= 3 }; } } });
  const up = { upgrade: "websocket" }, from = (n) => ({ ...up, "cf-connecting-ip": "2001:db8:1:2::" + n });
  const got = [];
  for (let i = 1; i <= 5; i++) got.push((await c.knock("/v1", from(i))).status);
  got.push((await c.knock("/v1", { ...up, "cf-connecting-ip": "2001:db8:9:9::1" })).status);
  assert.deepEqual(got, [101, 101, 101, 429, 429, 101]);
  const d = cloud(), all = [];
  for (let i = 0; i < 30; i++) all.push((await d.knock("/v1", up)).status);
  assert.ok(all.includes(101) && all.at(-1) === 429);
});

await test("ten minutes later nothing is left, though it slept", async () => {
  const c = cloud(), a = await c.come(), home = a.there.home, real = Date.now;
  await a.bind(A);
  const { nameplate } = await a.say({ type: "allocate" });
  assert.equal(home.kept.size, 3);   // region, the mailbox, homes
  a.leave();
  home.nap();
  assert.ok(home.alarm);
  try { Date.now = () => real() + LIFE + 60000; await home.ring(); } finally { Date.now = real; }
  assert.deepEqual([...home.kept.keys()], ["region"]);
  const b = await c.come("/v1?n=" + nameplate);
  await b.bind(B);
  assert.equal((await b.say({ type: "claim", nameplate })).type, "error");
});

await test("tries at numbers nobody has: counted through its naps, as Cloudflare puts it to sleep", async () => {
  const c = cloud(), from = { "cf-connecting-ip": "2001:db8:5:6::1" }, answers = [];
  let home = null;
  for (let i = 0; i < MISSES + 3; i++) {
    const b = await c.come("/v1?n=" + (9 * i + 4), from);   // (all in region 3)
    home = b.there.home;
    await b.bind(B);
    answers.push((await b.say({ type: "claim", nameplate: String(9 * i + 4) })).error);
    b.leave();
    home.nap();
  }
  assert.deepEqual(answers, [...Array(MISSES).fill("nobody"), "too many", "too many", "too many"]);
  // Another address of the same home (its /64) is the same home; another home isn't
  const same = await c.come("/v1?n=4", { "cf-connecting-ip": "2001:db8:5:6:a:b:c:d" }), other = await c.come("/v1?n=4", { "cf-connecting-ip": "2001:db8:5:7::1" });
  await same.bind(A); await other.bind(A);
  assert.equal((await same.say({ type: "claim", nameplate: "4" })).error, "too many");
  assert.equal((await other.say({ type: "claim", nameplate: "4" })).error, "nobody");
  same.leave(); other.leave();
  assert.ok(!JSON.stringify(home.kept.get("homes")).includes("2001:db8"));
  // When the ten minutes are over (the alarm rings) it's all gone
  const real = Date.now;
  try { Date.now = () => real() + WINDOW + LIFE; await home.ring(); } finally { Date.now = real; }
  assert.deepEqual([...home.kept.keys()], ["region"]);
});

await test("closed for a while", async () => {
  const a = await cloud({ CLOSED: "Back on Monday" }).come();
  assert.deepEqual(a.mine.got, [{ type: "welcome", welcome: { error: "Back on Monday" } }]);
});

await test("a line that breaks takes nothing else with it", async () => {
  const c = cloud(), a = await c.come(), b = await c.come(), home = a.there.home;
  await a.bind(A);
  home.it.webSocketError(b.there);
  await home.it.webSocketMessage(b.there, "{}");
  assert.equal((await a.say({ type: "allocate" })).type, "allocated");
});

console.log(failed ? `\n${failed} of ${count} failed` : `\nall ${count} pass`);
process.exit(failed ? 1 : 0);
