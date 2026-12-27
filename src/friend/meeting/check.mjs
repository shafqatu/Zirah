#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-or-later
// Tries a meeting point from this computer, the way two Zirah computers and the help page use it:
//
//   node check.mjs [ADDRESS] [--page https://PAGE]
//
// ADDRESS: wss://meet.zirah.org/v1 unless another is given (ws://127.0.0.1:4000/v1 for serve.mjs).
// One side makes a number, the other comes with it, each leaves the other a note, both leave;
// then the number is asked for once more, and nobody has it. The help page's site (--page,
// https://zirah.org) must be let in, any other site not. It takes a handful of the day's
// requests and leaves nothing behind. It knocks three times at most in any ten seconds, as the
// rate-limiting rule in front of the meeting point allows (README.md, "On Cloudflare"), so it
// takes about 12 seconds; two runs need ten seconds between them. Node 22 or newer, nothing to
// install. It ends with 0 when all is well, and otherwise says what isn't.
import { randomBytes } from "node:crypto";
import { request as plainRequest } from "node:http";
import { request as lockedRequest } from "node:https";
import { APP, regionOf } from "./meeting.js";

const args = process.argv.slice(2);
let address = "wss://meet.zirah.org/v1", page = "https://zirah.org";
while (args.length) {
  const a = args.shift();
  if (a === "--page") page = new URL(args.shift() ?? "").origin;
  else address = a;
}
const u = new URL(address), locked = u.protocol === "wss:";
if (!["ws:", "wss:"].includes(u.protocol) || u.search || u.hash) {
  console.error("usage: check.mjs [wss://HOST/v1] [--page https://PAGE]");
  process.exit(2);
}
// What Zirah's line says it is (Go's own); a browser says that it is one, and which page asks
const DESKTOP = { "user-agent": "Go-http-client/1.1" }, BROWSER = { "user-agent": "Mozilla/5.0 (check.mjs)" };
// Its own no (serve.mjs says it without words)
const refused = ({ status, body }) => status === 403 && (body === "Only for Zirah's help.\n" || body === "");
const WAIT = 15000;
// Cloudflare's rule blocks an address that knocks more than 4 times in 10 seconds: here never more
// than 3 in any 10, with a second to spare
const KNOCKS = 3, SPAN = 11000, knocked = [];
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
/** Waits until one more knock is all right, and counts it. */
async function pace() {
  const wait = knocked.length >= KNOCKS ? knocked.at(-KNOCKS) + SPAN - Date.now() : 0;
  if (wait > 0) await sleep(wait);
  knocked.push(Date.now());
}

const step = (what) => process.stdout.write(what.padEnd(56, " ") + " ");
const ok = (what = "") => console.log("ok" + (what ? "  " + what : ""));
function fail(why) {
  console.log("NO\n\n" + why);
  process.exit(1);
}

/** A plain HTTP request, or a WebSocket's first knock: {status, body}. */
const ask = (path, headers = {}) => new Promise((done) => {
  const q = (locked ? lockedRequest : plainRequest)({ host: u.hostname, port: u.port || (locked ? 443 : 80), path, headers, timeout: WAIT });
  q.on("upgrade", (r, socket) => { socket.destroy(); done({ status: r.statusCode, body: "" }); });
  q.on("response", (r) => {
    let body = "";
    r.setEncoding("utf8");
    r.on("data", (b) => { if (body.length < 4000) body += b; });
    r.on("end", () => done({ status: r.statusCode, body }));
  });
  q.on("timeout", () => q.destroy(new Error(`no answer in ${WAIT / 1000} seconds`)));
  q.on("error", (e) => done({ status: 0, body: e.message }));
  q.end();
});
const knock = async (headers) => (await pace(), ask(u.pathname, { connection: "Upgrade", upgrade: "websocket", "sec-websocket-version": "13", "sec-websocket-key": randomBytes(16).toString("base64"), ...headers }));

/** Why an answer isn't the meeting point's. */
function stranger({ status, body }) {
  if (status === 0) return `No connection: ${body}.\nIs it deployed, and does ${u.host} lead to it (Workers & Pages › zirah-meeting › Settings › Domains & Routes)? A new certificate can take a few minutes.`;
  if (status === 429) return `Answered 429: this computer knocked too often just now (the rate-limiting rule in front of it, or its own door). Wait ten seconds and run it again.`;
  const words = body.replace(/<[^>]*>/g, " ").replace(/\s+/g, " ").trim().slice(0, 300);
  if (status === 403 || status === 503 || /cloudflare|challenge|browser/i.test(body))
    return `Answered ${status}, but not by the meeting point: "${words}".\nThat's a protection of the zone in front of it, such as Bot Fight Mode or the Browser Integrity Check: Zirah's computers can't pass such checks.`;
  return `Answered ${status}: "${words}"`;
}

/** One side at the meeting point, as Zirah's line speaks to it. */
class Side {
  static async at(at) { await pace(); return new Side(at); }
  constructor(at) {
    this.me = randomBytes(5).toString("hex");
    this.got = [];
    this.n = 0;
    this.ws = new WebSocket(at, { headers: DESKTOP });
    this.ws.onmessage = (e) => { try { this.got.push(JSON.parse(e.data)); } catch { this.got.push({ type: "?" }); } this.look?.(); };
    this.ws.onclose = (e) => { this.over ??= `the connection ended (${e.code}${e.reason ? " " + e.reason : ""})`; this.look?.(); };
    this.ws.onerror = () => { this.over ??= "no connection"; this.look?.(); };
  }
  say(m) { this.ws.send(JSON.stringify({ id: String(++this.n), ...m })); }
  /** The next message that fits; an error fits every question. */
  next(fits, what) {
    return new Promise((done, no) => {
      const late = setTimeout(() => { this.look = null; no(new Error(`no ${what} in ${WAIT / 1000} seconds`)); }, WAIT);
      this.look = () => {
        const i = this.got.findIndex((m) => m.type === "error" || fits(m));
        if (i < 0 && !this.over) return;
        clearTimeout(late);
        this.look = null;
        if (i < 0) return no(new Error(this.over));
        done(this.got.splice(i, 1)[0]);
      };
      this.look();
    });
  }
  async want(type, more = () => true) {
    const m = await this.next((x) => x.type === type && more(x), `"${type}"`);
    if (m.type === "error") throw new Error(`the meeting point says "${m.error}"`);
    return m;
  }
  async come() {
    const { welcome } = await this.want("welcome");
    if (welcome?.error) fail(`It's closed, and says: "${welcome.error}"\n(CLOSED in wrangler.toml: "" opens it again.)`);
    this.say({ type: "bind", appid: APP, side: this.me, client_version: ["zirah-help", "1"] });
  }
  leave() { try { this.ws.close(1000); } catch { /* (gone already) */ } }
}

// As src/friend/go/mailbox and website/help/mailbox.js: only a locked address says the number
const at = (number) => (locked ? `${address}?n=${number}` : address);

const started = Date.now();
console.log(`The meeting point at ${address}\n`);

step(locked ? "It answers, with its certificate" : "It answers");
const front = await ask("/");
// (serve.mjs with --folder serves its files there)
if (locked ? front.status !== 404 || !front.body.startsWith("This is where two computers") : !front.status) fail(stranger(front));
ok();

step("A Zirah computer gets in");
const desk = await knock(DESKTOP);
if (desk.status !== 101) fail(stranger(desk));
ok();

step(`The help page (${page}) gets in`);
const ours = await knock({ ...BROWSER, origin: page });
if (ours.status !== 101) fail(refused(ours) ? `Refused: ${page} isn't in PAGES (wrangler.toml).` : stranger(ours));
ok();

step("Another site doesn't");
const theirs = await knock({ ...BROWSER, origin: "https://elsewhere.example" });
if (!refused(theirs)) fail(theirs.status === 101 ? "It was let in: PAGES (wrangler.toml) lets in more than Zirah's own pages." : stranger(theirs));
ok();

step("A pause: one address may knock only so often");
const paused = Date.now();
await pace();
knocked.pop();
ok(`${Math.round((Date.now() - paused) / 1000)} seconds`);

let anna, sam, nobody;
try {
  step("Anna asks for help and gets a number");
  anna = await Side.at(address);
  await anna.come();
  anna.say({ type: "allocate" });
  const { nameplate } = await anna.want("allocated");
  anna.say({ type: "claim", nameplate });
  const { mailbox } = await anna.want("claimed");
  anna.say({ type: "open", mailbox });
  const hers = randomBytes(16).toString("hex"), his = randomBytes(16).toString("hex");
  anna.say({ type: "add", phase: "pake", body: hers });
  await anna.want("message", (m) => m.side === anna.me && m.body === hers);   // (her own, back: it's there)
  ok(`${nameplate}, kept in region ${regionOf(nameplate)}`);

  step(`Sam comes with ${nameplate} and finds her note`);
  sam = await Side.at(at(nameplate));
  await sam.come();
  sam.say({ type: "claim", nameplate });
  const claimed = await sam.want("claimed");
  if (claimed.mailbox !== mailbox) fail(`Sam was given another mailbox: ${claimed.mailbox}`);
  sam.say({ type: "open", mailbox });
  await sam.want("message", (m) => m.side === anna.me && m.body === hers);
  ok();

  step("His note reaches her");
  sam.say({ type: "add", phase: "pake", body: his });
  await anna.want("message", (m) => m.side === sam.me && m.body === his);
  ok();

  step("Both leave, and nothing is left of them");
  for (const s of [anna, sam]) {
    s.say({ type: "release", nameplate });
    await s.want("released");
    s.say({ type: "close", mailbox, mood: "happy" });
    await s.want("closed");
    s.leave();
  }
  nobody = await Side.at(at(nameplate));
  await nobody.come();
  const asked = Date.now();
  nobody.say({ type: "claim", nameplate });
  const answer = await nobody.next((m) => m.type === "claimed", `answer to ${nameplate}`);
  if (answer.type !== "error" || answer.error !== "nobody") fail(`Asked for ${nameplate} again, it answered ${JSON.stringify(answer)}`);
  ok(`"nobody" for ${nameplate} after ${Date.now() - asked} ms`);
} catch (e) {
  fail(e.message);
} finally {
  for (const s of [anna, sam, nobody]) s?.leave();
}

console.log(`\nAll well, in ${((Date.now() - started) / 1000).toFixed(1)} seconds.`);
process.exit(0);
