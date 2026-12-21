// The add-on's rules, in node, with a stand-in browser API and a stand-in
// bridge (no Firefox, no Downloads):
//   node tests/background-test.mjs
// Checks which downloads are handed over (size against Downloads' limit,
// unknown sizes, private windows, addresses that aren't http(s), downloads the
// add-on started itself), what Downloads gets (name, size, referrer, page,
// cookies from the right store, the checksum from the page), the panel and its
// buttons, that a failed hand-over leaves Firefox's copy alone, and that a
// download Firefox kept is marked with where it came from once finished. Then
// runs extension/checksum.js on every case in tests/checksum-test.html.
import { readFileSync } from "node:fs";
import { webcrypto } from "node:crypto";
import vm from "node:vm";

const dir = new URL("../extension/", import.meta.url);
const lookJs = new URL("../../passwords-firefox/extension/look.js", import.meta.url);
let checks = 0, failures = 0;
function check(cond, what, detail) {
  checks++;
  if (!cond) { failures++; console.log("FAIL " + what + (detail !== undefined ? "\n     " + JSON.stringify(detail) : "")); }
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const MB = 1000 * 1000;   // as Downloads counts (its setting is in these)

// ---- a small DOM, enough for checksum.js ------------------------------------------------------------------
const VOID = new Set(["area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"]);
const RAW = new Set(["script", "style", "textarea", "title"]);
const ENTITIES = { amp: "&", lt: "<", gt: ">", quot: "\"", apos: "'", nbsp: " ", mdash: "—", middot: "·" };
const decode = (s) => s.replace(/&(#x[0-9a-f]+|#\d+|[a-z]+);/gi, (m, e) =>
  e[0] === "#" ? String.fromCodePoint(e[1] === "x" || e[1] === "X" ? parseInt(e.slice(2), 16) : parseInt(e.slice(1), 10))
               : (ENTITIES[e.toLowerCase()] ?? m));

class Text {
  constructor(data) { this.nodeType = 3; this.data = data; this.parentElement = null; }
  get textContent() { return this.data; }
}
class Element {
  constructor(tag, attrs, doc) { this.nodeType = 1; this.tagName = tag.toUpperCase(); this.attrs = attrs; this.childNodes = []; this.parentElement = null; this.doc = doc; }
  append(n) { n.parentElement = this; this.childNodes.push(n); }
  get children() { return this.childNodes.filter((n) => n.nodeType === 1); }
  get textContent() { return this.childNodes.map((n) => n.textContent).join(""); }
  getAttribute(n) { return this.attrs.has(n) ? this.attrs.get(n) : null; }
  get href() {
    const h = this.getAttribute("href");
    if (h === null) return "";
    try { return new URL(h, this.doc.baseURI).href; } catch (e) { return h; }
  }
  get nextElementSibling() {
    if (!this.parentElement) return null;
    const s = this.parentElement.children;
    return s[s.indexOf(this) + 1] || null;
  }
  matches(selectors) {
    return selectors.split(",").some((sel) => {
      sel = sel.trim();
      if (sel === "a[href]") return this.tagName === "A" && this.attrs.has("href");
      if (/^[a-z]+$/.test(sel)) return this.tagName === sel.toUpperCase();
      throw new Error("the test DOM doesn't know the selector " + sel);
    });
  }
  querySelectorAll(selectors) {
    const out = [];
    const walk = (e) => { for (const c of e.children) { if (c.matches(selectors)) out.push(c); walk(c); } };
    walk(this);
    return out;
  }
  querySelector(selectors) { return this.querySelectorAll(selectors)[0] || null; }
}

function parseHtml(html, baseURI) {
  const doc = { baseURI };
  const root = new Element("#document", new Map(), doc);
  let cur = root;
  const tag = /<!--[\s\S]*?-->|<!DOCTYPE[^>]*>|<\/([a-zA-Z0-9]+)\s*>|<([a-zA-Z0-9]+)((?:\s+[^\s=>/]+(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>]+))?)*)\s*\/?>/g;
  let at = 0, m;
  while ((m = tag.exec(html))) {
    if (m.index > at) cur.append(new Text(decode(html.slice(at, m.index))));
    at = tag.lastIndex;
    if (m[1]) {
      for (let e = cur; e !== root; e = e.parentElement)
        if (e.tagName === m[1].toUpperCase()) { cur = e.parentElement; break; }
    } else if (m[2]) {
      const attrs = new Map();
      for (const a of (m[3] || "").matchAll(/([^\s=>/]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g))
        attrs.set(a[1].toLowerCase(), decode(a[2] ?? a[3] ?? a[4] ?? ""));
      const name = m[2].toLowerCase();
      const el = new Element(name, attrs, doc);
      cur.append(el);
      if (RAW.has(name)) {
        const end = html.toLowerCase().indexOf(`</${name}`, at);
        el.append(new Text(html.slice(at, end)));
        tag.lastIndex = html.indexOf(">", end) + 1;
        at = tag.lastIndex;
      } else if (!VOID.has(name)) cur = el;
    }
  }
  const html_ = root.children.find((e) => e.tagName === "HTML") || root;
  Object.assign(doc, {
    documentElement: html_,
    body: html_.querySelector("body"),
    querySelectorAll: (s) => root.querySelectorAll(s),
    querySelector: (s) => root.querySelector(s),
    getElementById: (id) => root.querySelectorAll("script").find((e) => e.getAttribute("id") === id) || null
  });
  return doc;
}

const PAGE_URL = "https://www.example.org/downloads/";
const sampleHtml = readFileSync(new URL("checksum-test.html", import.meta.url), "utf8");
const checksumJs = readFileSync(new URL("checksum.js", dir), "utf8");
/** A page's script world, as tabs.executeScript gives the add-on. */
function pageWorld(html, url) {
  const ctx = vm.createContext({ document: parseHtml(html, url), URL, console });
  return ctx;
}

// ---- 1. the checksum finder on the sample page --------------------------------------------------------------
{
  const world = pageWorld(sampleHtml, PAGE_URL);
  vm.runInContext(checksumJs, world, { filename: "checksum.js" });
  const cases = JSON.parse(world.document.getElementById("cases").textContent);
  check(cases.length >= 15, "the sample page has its cases", cases.length);
  for (const c of cases) {
    const urls = c.urls.map((u) => new URL(u, PAGE_URL).href);
    const got = world.zirahFindChecksum({ urls, names: [c.name] });
    check(got === c.expect, "checksum: " + c.what, { got, expect: c.expect });
  }
  // The name alone (a download from a script, no matching address) still finds a table row.
  check(world.zirahFindChecksum({ urls: [], names: ["alpha-1.0.iso"] }).startsWith("sha256:237e56"), "checksum: by name only");
  check(world.zirahFindChecksum(null) === "" && world.zirahFindChecksum({ urls: [42], names: [{}] }) === "", "checksum: odd arguments");
  // Run the way the background page runs it: its source, called with JSON.
  const viaSource = vm.runInContext(`(${world.zirahFindChecksum})(${JSON.stringify({ urls: ["https://cdn.example.org/files/nu.iso"], names: ["nu.iso"] })});`, world);
  check(viaSource === "sha256:379eb9100e0d6edf55345b05d5b6a84dc6c61187e2d91490fc54e2f48990cab1", "checksum: as injected source", viaSource);
}

// ---- 2. the stand-in bridge ---------------------------------------------------------------------------------
const bridgeLog = [];
const answers = {
  settings: { enabled: true, minBytes: 20 * MB },
  handOver: { status: "accepted", download: "dl-1" }
};
let disconnectOn = null;   // a request type that makes the bridge go away
function bridgeAnswer(m) {
  bridgeLog.push(m);
  switch (m.type) {
    case "hello": return { protocol: 1, version: "test", look: { theme: "Gel" } };
    case "settings": return answers.settings;
    case "handOver": return answers.handOver;
    case "takeBack": return { taken: true };
    default: return {};
  }
}

// ---- 3. the stand-in browser --------------------------------------------------------------------------------
const listeners = { created: [], changed: [], message: [], clicked: [] };
const items = new Map();   // id → download item
let nextItem = 100;
const calls = [];          // ["cancel", id], ["erase", id], ["download", options], ["executeScript", tabId, details], …
const icons = [];
const pageHtml = new Map([[PAGE_URL, sampleHtml]]);
let tabs = [
  { id: 1, url: PAGE_URL, incognito: false, active: true, lastAccessed: 10, cookieStoreId: "firefox-default", windowId: 1 },
  { id: 2, url: "https://www.example.org/news/", incognito: false, active: false, lastAccessed: 5, cookieStoreId: "firefox-default", windowId: 1 },
  { id: 3, url: PAGE_URL, incognito: true, active: true, lastAccessed: 50, cookieStoreId: "firefox-private", windowId: 2 }
];
let cookieJar = [];
let cookieMode = "plain";   // "fpi": the plain query throws as with first-party isolation
const cookieQueries = [];
let port = null;
const clone = (o) => JSON.parse(JSON.stringify(o));

const browser = {
  runtime: {
    id: "downloads@zirah",
    connectNative(name) {
      const onMsg = [], onDisc = [];
      port = {
        name,
        onMessage: { addListener: (f) => onMsg.push(f) },
        onDisconnect: { addListener: (f) => onDisc.push(f) },
        postMessage(m) {
          const copy = clone(m);
          if (disconnectOn === copy.type) {
            disconnectOn = null;
            bridgeLog.push(copy);
            const p = port;
            setTimeout(() => { port = null; onDisc.forEach((f) => f(p)); }, 1);
            return;
          }
          setTimeout(() => {
            const a = bridgeAnswer(copy);
            onMsg.forEach((f) => f(a.ok === false ? { v: 1, id: copy.id, ...a } : { v: 1, id: copy.id, ok: true, ...a }));
          }, 1);
        },
        push(m) { onMsg.forEach((f) => f(m)); }
      };
      return port;
    },
    onMessage: { addListener: (f) => listeners.message.push(f) }
  },
  downloads: {
    onCreated: { addListener: (f) => listeners.created.push(f) },
    onChanged: { addListener: (f) => listeners.changed.push(f) },
    async search(q) { return items.has(q.id) ? [clone(items.get(q.id))] : []; },
    async cancel(id) {
      calls.push(["cancel", id]);
      const it = items.get(id);
      if (!it || it.state !== "in_progress") throw new Error("Download " + id + " is not in progress");
      it.state = "interrupted";
    },
    async erase(q) { calls.push(["erase", q.id]); items.delete(q.id); return [q.id]; },
    async download(o) {
      calls.push(["download", clone(o)]);
      const id = nextItem++;
      const item = { id, url: o.url, filename: "/home/alex/Downloads/" + (o.filename || "x"), incognito: false, state: "in_progress",
                     startTime: new Date().toISOString(), totalBytes: 999 * MB, fileSize: -1, byExtensionId: "downloads@zirah",
                     cookieStoreId: o.cookieStoreId || "firefox-default", referrer: "" };
      items.set(id, item);
      // Firefox may tell onCreated before download() resolves.
      listeners.created.forEach((f) => f(clone(item)));
      return id;
    }
  },
  cookies: {
    async getAll(q) {
      cookieQueries.push(clone(q));
      if (cookieMode === "fpi" && !("firstPartyDomain" in q))
        throw new Error("First-Party Isolation is enabled, but the required 'firstPartyDomain' attribute was not set.");
      if (q.partitionKey) return [];
      const host = new URL(q.url).hostname;
      return clone(cookieJar.filter((c) => (c.storeId || "firefox-default") === (q.storeId || "firefox-default")
        && (c.hostOnly ? host === c.domain : (host === c.domain.replace(/^\./, "") || host.endsWith(c.domain)))));
    }
  },
  tabs: {
    async query(q) {
      if (q.active && q.lastFocusedWindow) return clone(tabs.filter((t) => t.active && t.windowId === 1));
      return clone(tabs);
    },
    async executeScript(tabId, d) {
      calls.push(["executeScript", tabId, d.file || "code"]);
      const tab = tabs.find((t) => t.id === tabId);
      if (!tab || !/^https?:/.test(tab.url)) throw new Error("Missing host permission for the tab");
      if (d.file) return [undefined];
      return [vm.runInContext(d.code, pageWorld(pageHtml.get(tab.url) || "<html><body></body></html>", tab.url))];
    },
    async sendMessage(tabId, m, o) { calls.push(["sendMessage", tabId, clone(m), o && o.frameId]); }
  },
  browserAction: {
    async setIcon(d) { icons.push(d); },
    async setTitle() {},
    onClicked: { addListener: (f) => listeners.clicked.push(f) }
  }
};
function canvas() {
  let lit = false;
  return { width: 0, height: 0, getContext: () => ({
    beginPath() {}, roundRect() {}, rect() {}, fill() { lit = true; }, save() {}, restore() {}, translate() {}, scale() {}, stroke() {},
    getImageData: (x, y, w, h) => ({ width: w, height: h, lit }) }) };
}
const context = vm.createContext({
  browser, document: { createElement: canvas }, Path2D: class {}, crypto: webcrypto, URL, TextEncoder, setTimeout, clearTimeout, console,
  navigator: { userAgent: "Mozilla/5.0 (X11; Linux aarch64; rv:128.0) Gecko/20100101 Firefox/128.0" }
});
vm.runInContext(readFileSync(lookJs, "utf8"), context, { filename: "look.js" });
for (const f of ["checksum.js", "background.js"]) vm.runInContext(readFileSync(new URL(f, dir), "utf8"), context, { filename: f });
const inside = (code) => vm.runInContext(code, context);

// ---- helpers ----------------------------------------------------------------------------------------------------
function start(props = {}) {
  const id = nextItem++;
  const item = {
    id, url: "https://cdn.example.org/files/alpha-1.0.iso", filename: "/home/alex/Downloads/alpha-1.0.iso",
    incognito: false, state: "in_progress", startTime: new Date().toISOString(), totalBytes: 30 * MB, fileSize: -1,
    mime: "application/x-iso9660-image", referrer: PAGE_URL, cookieStoreId: "firefox-default", ...props
  };
  items.set(id, item);
  listeners.created.forEach((f) => f(clone(item)));
  return id;
}
/** Wait until the background page has finished with every download (and what follows a hand-over). */
async function idle() {
  for (let i = 0; i < 600; i++) {
    await sleep(10);
    if (inside("handling.size") === 0) break;
  }
  await sleep(40);
}
function reset() {
  bridgeLog.length = 0;
  calls.length = 0;
  cookieQueries.length = 0;
  // Each case starts afresh: settings asked again, and an address restarted
  // in Firefox a moment ago (which isn't handed over for 5 s) forgotten.
  inside("settingsKnown = null; restarting.clear()");
}
const sent = (type) => bridgeLog.filter((m) => m.type === type);
const did = (what, id) => calls.some((c) => c[0] === what && (id === undefined || c[1] === id));

await sleep(20);

// ---- start --------------------------------------------------------------------------------------------------------
check(bridgeLog[0] && bridgeLog[0].type === "hello" && bridgeLog[0].v === 1, "hello at start (the bridge, not Downloads)", bridgeLog[0]);
check(!sent("settings").length, "no settings asked before there is a download");
check(icons.length >= 2 && icons.at(-1).imageData[16].lit === false, "the toolbar button is drawn, not lit", icons.length);
check(inside("look.theme") === "Gel", "the theme from hello", inside("look.theme"));

// ---- the rules on their own ---------------------------------------------------------------------------------------
check(inside("formatSize(3.1 * 1000 ** 3)") === "3.1 GB", "3.1 GB", inside("formatSize(3.1 * 1000 ** 3)"));
check(inside("formatSize(20 * 1000 * 1000)") === "20 MB", "20 MB");
check(inside("formatSize(512)") === "512 bytes" && inside("formatSize(1)") === "1 byte", "bytes");
check(inside("formatSize(1500)") === "1.5 KB" && inside("formatSize(150 * 1000 * 1000)") === "150 MB", "1.5 KB, 150 MB");
check(inside("shouldHandOver(20 * 1000 * 1000 + 1, {enabled: true, minBytes: 20 * 1000 * 1000})") === true, "one byte over the limit");
check(inside("shouldHandOver(20 * 1000 * 1000, {enabled: true, minBytes: 20 * 1000 * 1000})") === false, "exactly the limit stays");
check(inside("shouldHandOver(-1, {enabled: true, minBytes: 0})") === false, "an unknown size never goes");
check(inside("shouldHandOver(99e9, {enabled: false, minBytes: 1})") === false, "off in Downloads");
check(inside("sizeOf({totalBytes: -1, fileSize: 5})") === 5 && inside("sizeOf({totalBytes: 0, fileSize: -1})") === -1, "size from totalBytes or fileSize");
const now = Date.now();
const base = { id: 1, url: "https://a.example/x.iso", incognito: false, state: "in_progress", startTime: new Date(now).toISOString() };
const reason = (p) => context.skipReason({ ...base, ...p }, now);
check(reason({}) === null, "an ordinary download is a candidate");
check(reason({ incognito: true }) === "private" && reason({ incognito: undefined }) === "private", "private windows stay (and unknown counts as private)");
for (const u of ["blob:https://a.example/1234", "data:application/octet-stream;base64,AAAA", "file:///home/alex/x.iso", "ftp://a.example/x.iso",
                 "https://alex:secret@a.example/x.iso", "https://a.example/" + "x".repeat(17000), "https://a.example/ä.iso"])
  check(reason({ url: u }) === "address", "stays in Firefox: " + u.slice(0, 40));
check(reason({ byExtensionId: "downloads@zirah" }) === "ours", "a download the add-on started");
check(reason({ byExtensionId: "other@example" }) === null, "another add-on's download is a candidate");
check(reason({ state: "complete" }) === "state", "an already finished download");
check(reason({ startTime: new Date(now - 5 * 60 * 1000).toISOString() }) === "old", "an old download Firefox lists again");
check(context.plainName("/home/alex/Downloads/report‮gpj.exe") === "report_gpj.exe", "text-direction characters are replaced");
check(context.plainName("a\u0007b.iso") === "a_b.iso" && context.plainName("..") === "", "control characters, ..");
const long = context.plainName("é".repeat(200) + ".iso");
check(new TextEncoder().encode(long).length <= 255 && long.endsWith(".iso"), "long names fit 255 bytes and keep their ending", long.length);
check(context.fileName({ filename: "", url: "https://a.example/dl/My%20File.zip?x=1" }) === "My File.zip", "the name from the address");
check(context.fileName({ filename: "", url: "https://a.example/" }) === "download", "no name at all");

// ---- a big download from a page: handed over ----------------------------------------------------------------------
reset();
cookieJar = [
  { name: "session", value: "s3cr3t-value", domain: "cdn.example.org", hostOnly: true, path: "/", secure: true, httpOnly: true,
    session: true, storeId: "firefox-default" },
  { name: "pref", value: "dark", domain: ".example.org", hostOnly: false, path: "/files", secure: false, httpOnly: false,
    session: false, expirationDate: 1893456000.75, storeId: "firefox-default" },
  { name: "bad", value: "a;b", domain: ".example.org", hostOnly: false, path: "/", secure: false, httpOnly: false, session: true, storeId: "firefox-default" },
  { name: "other", value: "container", domain: ".example.org", hostOnly: false, path: "/", session: true, storeId: "firefox-container-2" }
];
let id = start();
await idle();
check(sent("settings").length === 1, "the settings are asked once the size is known", bridgeLog.map((m) => m.type));
check(did("cancel", id) && did("erase", id), "Firefox's copy is stopped and taken off its list", calls);
let h = sent("handOver")[0];
check(!!h, "handed over", bridgeLog);
if (h) {
  check(h.url === "https://cdn.example.org/files/alpha-1.0.iso" && h.filename === "alpha-1.0.iso" && h.size === 30 * MB, "address, name, size", h);
  check(h.mime === "application/x-iso9660-image" && h.referrer === PAGE_URL && h.page === PAGE_URL, "type, referrer, page", h);
  check(/Firefox\/128/.test(h.userAgent), "Firefox's user agent", h.userAgent);
  check(!("finalUrl" in h), "no final address when it's the same");
  check(h.checksum === "sha256:237e56e051700509eefba2242aba38b22c1f2bb2944bea6fdb74b2a5f5891178", "the checksum from the page", h.checksum);
  const names = (h.cookies || []).map((c) => c.name).sort();
  check(JSON.stringify(names) === JSON.stringify(["pref", "session"]), "the store's cookies for the address, the unsendable one left out", names);
  const s = (h.cookies || []).find((c) => c.name === "session"), p = (h.cookies || []).find((c) => c.name === "pref");
  check(s && s.expires === 0 && s.hostOnly === true && s.secure === true && s.httpOnly === true && s.domain === "cdn.example.org", "a session cookie", s);
  check(p && p.expires === 1893456000 && p.hostOnly === false && p.path === "/files" && p.domain === ".example.org", "a lasting cookie", p);
  check(p && Object.keys(p).sort().join() === "domain,expires,hostOnly,httpOnly,name,path,secure,value", "only the cookie fields the bridge takes", p);
}
check(cookieQueries.every((q) => q.storeId === "firefox-default"), "cookies from the download's store", cookieQueries);
check(calls.some((c) => c[0] === "executeScript" && c[1] === 1 && c[2] === "code"), "the checksum is looked for in the tab with the referrer", calls);
check(calls.some((c) => c[0] === "executeScript" && c[1] === 1 && c[2] === "/look.js") && calls.some((c) => c[2] === "/panel.js"), "the panel is put in that tab");
let shown = calls.find((c) => c[0] === "sendMessage");
const panel = shown && shown[2].panel;
check(shown && shown[1] === 1 && shown[3] === 0 && shown[2].type === "downloadsPanel", "the panel is shown in the page's top frame", shown);
check(panel && panel.name === "alpha-1.0.iso" && panel.size === "30 MB" && panel.from === "cdn.example.org" && panel.limit === "20 MB", "what the panel says", panel);
check(panel && /^[0-9a-f]{32}$/.test(panel.token) && panel.look.theme === "Gel", "a token and the theme", panel);
check(panel && !JSON.stringify(panel).includes("s3cr3t") && !("url" in panel), "the panel gets no cookies or addresses", panel);
check(icons.at(-1).imageData[16].lit === true, "the toolbar button is lit");

// ---- the panel's buttons ------------------------------------------------------------------------------------------
const ask = async (m, s) => { const r = listeners.message[0](m, s); return r === undefined ? undefined : await r; };
const fromTab = (tabId) => ({ id: "downloads@zirah", tab: { id: tabId }, frameId: 0, url: PAGE_URL });
let r = await ask({ type: "keep", token: panel.token }, fromTab(2));
check(r && r.ok === false, "Keep in Firefox from another tab is refused", r);
r = await ask({ type: "keep", token: panel.token }, { ...fromTab(1), frameId: 3 });
check(r === undefined, "and from a frame", r);
r = await ask({ type: "keep", token: panel.token }, { ...fromTab(1), id: "evil@example" });
check(r === undefined, "and from another add-on", r);
calls.length = 0;
bridgeLog.length = 0;
r = await ask({ type: "keep", token: panel.token }, fromTab(1));
await idle();
check(r && r.ok === true, "Keep in Firefox", r);
check(sent("takeBack").length === 1 && sent("takeBack")[0].download === "dl-1", "Downloads drops it", bridgeLog);
const again = calls.find((c) => c[0] === "download");
check(again && again[1].url === "https://cdn.example.org/files/alpha-1.0.iso" && again[1].filename === "alpha-1.0.iso"
      && !("cookieStoreId" in again[1]), "Firefox downloads it again", again);
check(!did("cancel") && !sent("handOver").length, "and keeps that one", calls);
calls.length = 0;
start({ byExtensionId: undefined });   // as if Firefox hadn't marked it as ours
await idle();
check(!did("cancel"), "the same address just restarted isn't handed over either", calls);
r = await ask({ type: "keep", token: panel.token }, fromTab(1));
check(r && r.ok === false, "a token works once", r);
bridgeLog.length = 0;
r = await ask({ type: "open" }, fromTab(1));
check(r && r.ok === true && sent("show").length === 1, "Open Downloads", r);
bridgeLog.length = 0;
listeners.clicked[0]({ id: 1 });
await sleep(10);
check(sent("show").length === 1, "the toolbar button opens Downloads");

// ---- small, exactly the limit, unknown, off ------------------------------------------------------------------------
reset();
id = start({ totalBytes: 10 * MB });
await idle();
check(!did("cancel", id) && !sent("handOver").length, "10 MB stays in Firefox", calls);
reset();
id = start({ totalBytes: 20 * MB });
await idle();
check(!did("cancel", id), "exactly 20 MB stays in Firefox");

reset();
id = start({ totalBytes: 0, fileSize: -1 });
setTimeout(() => { items.get(id).totalBytes = 25 * MB; }, 600);
await idle();
check(did("cancel", id) && sent("handOver").length === 1 && sent("handOver")[0].size === 25 * MB, "a size learnt within 3 s: handed over", bridgeLog.map((m) => m.type));

reset();
const t0 = Date.now();
id = start({ totalBytes: -1, fileSize: -1 });
await idle();
check(!did("cancel", id) && !sent("settings").length, "a size never learnt: stays, and Downloads isn't even asked", bridgeLog);
check(Date.now() - t0 >= 2900, "after waiting about 3 s", Date.now() - t0);

reset();
id = start({ totalBytes: 0 });
setTimeout(() => { items.get(id).state = "complete"; }, 300);
await idle();
check(!did("cancel", id), "finished while its size was unknown: stays");

reset();
answers.settings = { enabled: false, minBytes: 20 * MB };
id = start();
await idle();
check(!did("cancel", id) && sent("settings").length === 1, "handing over is off in Downloads: stays", bridgeLog);
answers.settings = { ok: false, error: "unavailable" };
reset();
id = start();
await idle();
check(!did("cancel", id), "Downloads can't be reached: stays");
answers.settings = { enabled: true, minBytes: 100 * MB };
reset();
id = start({ totalBytes: 50 * MB });
await idle();
check(!did("cancel", id), "Downloads' own limit counts (100 MB)");
answers.settings = { enabled: true, minBytes: 20 * MB };

// ---- settings are kept a while ------------------------------------------------------------------------------------
reset();
start({ totalBytes: 5 * MB });
await idle();
start({ totalBytes: 6 * MB });
await idle();
check(sent("settings").length === 1, "settings asked once for two downloads in a row", bridgeLog.map((m) => m.type));

// ---- never handed over --------------------------------------------------------------------------------------------
reset();
start({ incognito: true, totalBytes: 900 * MB });
start({ url: "blob:https://www.example.org/6f1c", totalBytes: 900 * MB });
start({ url: "data:application/zip;base64,UEsDBA==", totalBytes: 900 * MB });
start({ url: "file:///home/alex/big.iso", totalBytes: 900 * MB });
start({ byExtensionId: "downloads@zirah", totalBytes: 900 * MB });
await idle();
check(!did("cancel") && !bridgeLog.length, "private, blob:, data:, file: and our own downloads: nothing happens", { calls, bridgeLog });

// ---- a failed hand-over: Firefox's copy was never stopped, so it simply finishes -----------------------------------
for (const [what, setup] of [
  ["Downloads says no", () => { answers.handOver = { status: "declined" }; }],
  ["Downloads fails", () => { answers.handOver = { ok: false, error: "failed" }; }],
  ["Downloads too slow to start", () => { answers.handOver = { ok: false, error: "unavailable" }; }],
  ["the bridge goes away", () => { disconnectOn = "handOver"; }]
]) {
  reset();
  setup();
  id = start({ url: "https://cdn.example.org/files/beta-1.0.iso", filename: "/home/alex/Downloads/beta-1.0.iso", cookieStoreId: "firefox-container-2" });
  await idle();
  check(sent("handOver").length === 1, what + ": asked once", bridgeLog.map((m) => m.type));
  check(!did("cancel") && !did("erase") && !calls.some((c) => c[0] === "download"),
        what + ": Firefox's copy carries on (not stopped, nothing started again)", calls);
  check(!calls.some((c) => c[0] === "sendMessage"), what + ": no panel");
  answers.handOver = { status: "accepted", download: "dl-1" };
  await sleep(5);
}

// ---- finished just before the hand-over ---------------------------------------------------------------------------
reset();
const realCancel = browser.downloads.cancel;
browser.downloads.cancel = async (cid) => { calls.push(["cancel", cid]); throw new Error("Download is not in progress"); };
id = start();
await idle();
browser.downloads.cancel = realCancel;
check(sent("handOver").length === 1 && sent("takeBack").length === 1 && sent("takeBack")[0].download === "dl-1"
      && !calls.some((c) => c[0] === "download" || c[0] === "erase"), "it finished in Firefox meanwhile: Downloads lets go, nothing restarted", { calls, bridgeLog });

// ---- a download Firefox kept is finished: marked with where it came from -------------------------------------------
async function finish(props = {}, state = "complete") {
  reset();
  const it = start({ totalBytes: 2 * MB, ...props });
  await idle();
  bridgeLog.length = 0;
  items.get(it).state = state;
  listeners.changed.forEach((f) => f({ id: it, state: { previous: "in_progress", current: state } }));
  await sleep(30);
  return bridgeLog.slice();
}
let marked = await finish({ url: "https://tinytasks.example/get/Setup.exe?key=s3cr3t#top", filename: "/home/alex/Downloads/Setup.exe", referrer: PAGE_URL + "?session=s3cr3t" });
check(marked.length === 1 && marked[0].type === "mark" && marked[0].v === 1 && marked[0].path === "/home/alex/Downloads/Setup.exe", "marked once it's finished", marked);
check(marked[0] && marked[0].url === "https://tinytasks.example/get/Setup.exe" && marked[0].page === PAGE_URL, "with its address and page, without what's after the ?", marked);
check(marked[0] && Object.keys(marked[0]).sort().join() === "id,page,path,type,url,v", "and nothing else", marked);
marked = await finish({ url: "https://alex:secret@files.example/a.zip", referrer: "" });
check(marked.length === 1 && marked[0].url === "https://files.example/a.zip" && !("page" in marked[0]), "a name and password in the address are left out", marked);
marked = await finish({ url: "blob:https://www.example.org/6f1c", referrer: "" });
check(marked.length === 1 && !("url" in marked[0]) && marked[0].page === "https://www.example.org/", "made by a page's script: its site", marked);
marked = await finish({ url: "data:application/zip;base64,UEsDBA==", referrer: "" });
check(marked.length === 1 && !("url" in marked[0]) && !("page" in marked[0]), "a data: download: from Firefox, no address", marked);
check(!(await finish({ incognito: true })).length, "a private window's download isn't marked");
check(!(await finish({ incognito: undefined })).length, "nor one that doesn't say");
check(!(await finish({ url: "file:///home/alex/big.iso" })).length, "nor a file of this computer's");
check(!(await finish({ exists: false })).length, "nor one that's gone already");
check(!(await finish({ filename: "" })).length, "nor one without a path");
check(!(await finish({}, "interrupted")).length, "nor one that was stopped");
reset();
listeners.changed.forEach((f) => f({ id: 1, filename: { current: "/home/alex/Downloads/x" } }));
listeners.changed.forEach((f) => f({ id: 987654, state: { current: "complete" } }));
await sleep(20);
check(!bridgeLog.length, "other changes, and downloads Firefox doesn't know: nothing happens", bridgeLog);

// ---- which page --------------------------------------------------------------------------------------------------
reset();
id = start({ referrer: "https://www.example.org/" });
await idle();
h = sent("handOver")[0];
check(h && h.page === PAGE_URL && h.referrer === "https://www.example.org/", "only the site as referrer: a tab of that site (the one in front)", h && h.page);
reset();
tabs = tabs.map((t) => (t.id === 1 ? { ...t, incognito: true } : t));
id = start();
await idle();
h = sent("handOver")[0];
check(h && !("page" in h) && !("checksum" in h), "a private tab is never read", h);
tabs = tabs.map((t) => (t.id === 1 ? { ...t, incognito: false } : t));
reset();
id = start({ referrer: "" });
await idle();
h = sent("handOver")[0];
shown = calls.find((c) => c[0] === "sendMessage");
check(h && !("page" in h) && !("referrer" in h), "no referrer: no page", h);
check(shown && shown[1] === 1, "the panel goes to the tab in front", shown);

// ---- redirects, first-party isolation ----------------------------------------------------------------------------
reset();
id = start({ url: "https://www.example.org/go/k7", finalUrl: "https://cdn.example.org/kappa-1.2.dmg", filename: "/home/alex/Downloads/kappa-1.2.dmg" });
await idle();
h = sent("handOver")[0];
check(h && h.finalUrl === "https://cdn.example.org/kappa-1.2.dmg", "the final address goes too", h);
check(new Set(cookieQueries.map((q) => q.url)).size === 2, "cookies for both addresses", cookieQueries.map((q) => q.url));
check(h && h.checksum === "sha256:a5a68957e1b88ff93182e4ae14240dfa01c160ac82a580463a1a8cf0eb5f24c6", "checksum found by the link's text", h && h.checksum);
reset();
cookieMode = "fpi";
cookieJar = [
  { name: "mine", value: "1", domain: ".example.org", hostOnly: false, path: "/", session: true, firstPartyDomain: "example.org" },
  { name: "theirs", value: "2", domain: ".example.org", hostOnly: false, path: "/", session: true, firstPartyDomain: "elsewhere.example" }
];
id = start();
await idle();
h = sent("handOver")[0];
check(h && JSON.stringify(h.cookies.map((c) => c.name)) === "[\"mine\"]", "first-party isolation: the page's own site's cookies", h && h.cookies);
check(cookieQueries.some((q) => q.firstPartyDomain === null), "asked again with firstPartyDomain", cookieQueries);
cookieMode = "plain";

// ---- the theme ----------------------------------------------------------------------------------------------------
const before = icons.length;
port.push({ v: 1, event: "theme", look: { theme: "Mono" } });
check(inside("look.theme") === "Mono" && icons.length > before, "a theme change redraws the button");
port.push({ v: 1, event: "theme", look: { theme: "<script>" } });
check(inside("look.theme") === "Frosted", "an unknown theme falls back");

console.log(`${checks - failures}/${checks} checks passed`);
process.exit(failures ? 1 : 0);
