// SPDX-License-Identifier: GPL-3.0-or-later
// The meeting point (meeting.js) on Cloudflare's Workers: no machine to look after, and it runs
// close to whoever asks. Each region has one "durable object" that holds its mailboxes and how
// often each home asked; it sleeps while people wait, and wakes up for a message. Set up in
// wrangler.toml; how to put it up: README.md.
import { DurableObject } from "cloudflare:workers";
import { Meeting, REGIONS, oneHome, regionOf } from "./meeting.js";

// One for each region, in meeting.js's order: where Cloudflare should keep it
const PLACES = ["wnam", "enam", "sam", "weur", "eeur", "apac", "oc", "afr", "me"];

function nearest(cf = {}) {
  const east = Number(cf.longitude) || 0;
  switch (cf.continent) {
    case "NA": return east < -100 ? 0 : 1;
    case "SA": return 2;
    case "AS": return east < 60 ? 8 : 5;
    case "OC": return 6;
    case "AF": return 7;
    default: return east > 15 ? 4 : 3;
  }
}

const say = (status, words) => new Response(words, { status, headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" } });

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname !== "/v1") return say(404, "This is where two computers with Zirah find each other when a friend helps.\n");
    if (request.headers.get("upgrade")?.toLowerCase() !== "websocket") return say(426, "Only for Zirah's help.\n");
    // A browser says which page is asking: only Zirah's own. (A desktop says nothing.)
    const page = request.headers.get("origin");
    if (page && !(env.PAGES ?? "").split(" ").includes(page)) return say(403, "Only for Zirah's help.\n");
    const number = url.searchParams.get("n");
    const region = number === null ? nearest(request.cf) : regionOf(number);
    if (region < 0 || region >= REGIONS) return say(400, "Not a number.\n");
    // (a knock that gets in costs a request of the day's: meeting.js counts what each home asks inside)
    if (env.DOOR && !(await env.DOOR.limit({ key: oneHome(request.headers.get("cf-connecting-ip") ?? "") })).success) return say(429, "Too many from there.\n");
    const there = env.MEETING.get(env.MEETING.idFromName("region " + region), { locationHint: PLACES[region] });
    const headers = new Headers({ upgrade: "websocket", "x-address": request.headers.get("cf-connecting-ip") ?? "", "x-region": String(region) });
    return there.fetch(new Request("https://meeting/v1", { headers }));
  },
};

export class MeetingPoint extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.lines = new Map();   // WebSocket → meeting.js's connection
    const first = ctx.getWebSockets()[0];
    if (first) this.#start(first.deserializeAttachment().region);
  }

  #start(region) {
    const { storage } = this.ctx;
    this.meeting = new Meeting({
      region,
      closed: this.env.CLOSED ?? "",
      store: {
        get: (k) => storage.get(k),
        put: (k, v) => storage.put(k, v),
        delete: (k) => storage.delete(k),
        list: async () => [...await storage.list({ prefix: "box:" })],
        wake: (at) => storage.setAlarm(at),
        waking: () => storage.getAlarm(),
      },
    });
    for (const ws of this.ctx.getWebSockets()) this.meeting.back(this.#line(ws, ws.deserializeAttachment(), region));
  }

  #line(ws, { address, kept = {} }, region) {
    const c = {
      address, kept,
      send: (o) => { try { ws.send(JSON.stringify(o)); } catch { /* (just gone) */ } },
      keep: () => { try { ws.serializeAttachment({ address, region, kept: c.kept }); } catch { /* (just gone) */ } },
      close: (code, why) => { try { ws.close(code, why); } catch { /* (gone already) */ } },
    };
    this.lines.set(ws, c);
    return c;
  }

  async fetch(request) {
    const region = Number(request.headers.get("x-region")), address = request.headers.get("x-address");
    if (!this.meeting) {
      await this.ctx.storage.put("region", region);
      this.#start(region);
    }
    if (!this.meeting.room(address)) return say(429, "Too many from there.\n");
    const { 0: theirs, 1: ours } = new WebSocketPair();
    this.ctx.acceptWebSocket(ours);
    const c = this.#line(ours, { address }, region);
    await this.meeting.opened(c);
    return new Response(null, { status: 101, webSocket: theirs });
  }

  async webSocketMessage(ws, text) {
    const c = this.lines.get(ws);
    if (c) await this.meeting.said(c, text);
  }
  webSocketClose(ws) { this.#gone(ws); }
  webSocketError(ws) { this.#gone(ws); }
  #gone(ws) {
    const c = this.lines.get(ws);
    this.lines.delete(ws);
    if (c) this.meeting.gone(c);
    try { ws.close(1000); } catch { /* (closed already) */ }
  }

  async alarm() {
    if (!this.meeting) this.#start(await this.ctx.storage.get("region"));   // (awake for this alone)
    await this.meeting.tick();
  }
}
