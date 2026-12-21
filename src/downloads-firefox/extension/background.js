// The add-on's background page: it watches Firefox's downloads and hands the
// big ones over to Zirah Downloads, through the one connection to the bridge
// (org.zirah.downloads, started by Firefox).
//
//   downloads.onCreated ──▶ background ──native port──▶ zirah-downloads-bridge ──D-Bus──▶ Zirah Downloads
//
// The rules (see README.md for why):
//  - Downloads from private windows, and anything that isn't http or https
//    (blob:, data:, file: …), stay in Firefox.
//  - Only a download whose size is known (now, or within 3 seconds) and bigger
//    than Downloads' own limit (20 MB unless the person changed it) is handed
//    over, and only while handing over is on in Downloads.
//  - Handing over: Downloads gets the address, the file name, the site's
//    cookies for it and any checksum shown on the page while Firefox's copy
//    carries on. Only once Downloads has taken it is Firefox's copy stopped
//    (once) and taken off its list. If Downloads is slow to start, says no or
//    fails, nothing was stopped: Firefox just finishes its own copy.
//  - A download this add-on started itself ("Keep in Firefox", or a restart
//    after a failure) is never handed over.
//  - A download Firefox kept is marked once it's finished: the bridge writes
//    where it came from on the file itself, so Files can say so and Zirah can
//    ask before a program from the internet is opened. Not private windows'.
//
// The same file is the Chrome-type browsers' extension (Chrome, Edge, Brave,
// Chromium from the Zirah Store): there it runs in a service worker
// (chrome-background.js loads it), with chrome.* and the bridge reached
// through zirah-browser-shim (src/browser-helpers). What differs is kept to
// `api`, `action`, `answer`, `inPage` and drawing without a page; in Firefox
// everything is as before.
"use strict";

const HOST = "org.zirah.downloads";
const PROTOCOL = 1;
const CALL_MS = 110 * 1000;          // the bridge waits up to 100 s for Downloads to start (a slow computer)
const RETRY_MS = 10 * 1000;          // after the bridge couldn't start
const SIZE_WAIT_MS = 3000;           // an unknown size is waited for this long
const SIZE_POLL_MS = 250;
const SETTINGS_MS = 30 * 1000;       // Downloads' settings are asked again after this
const FRESH_MS = 60 * 1000;          // older "new" downloads are Firefox listing earlier ones
const PANEL_MS = 12 * 1000;          // the panel in the page, and the lit toolbar button
const OFFER_MS = 10 * 60 * 1000;     // "Keep in Firefox" works this long
const SCRIPT_MS = 2000;              // the checksum search in the page
const RESTART_MS = 5000;             // a restarted address isn't handed over again for this long
const MAX_URL = 16 * 1024;
const MAX_COOKIES = 200;
const COOKIE_BYTES = 64 * 1024;
const CHECKSUM = /^(sha256:[0-9a-f]{64}|sha512:[0-9a-f]{128})$/;
// The Downloads glyph: a ring of eight pieces round a down arrow.
const ICON_PATH = "M20.88 13.49A9 9 0 0 1 19.33 17.23M17.23 19.33A9 9 0 0 1 13.49 20.88M10.51 20.88A9 9 0 0 1 6.77 19.33" +
  "M4.67 17.23A9 9 0 0 1 3.12 13.49M3.12 10.51A9 9 0 0 1 4.67 6.77M6.77 4.67A9 9 0 0 1 10.51 3.12" +
  "M13.49 3.12A9 9 0 0 1 17.23 4.67M19.33 6.77A9 9 0 0 1 20.88 10.51 M12 7v9 M8 12.5l4 4 4-4";

// Firefox's browser.* (promises), or chrome.* in a Chrome-type browser
const api = globalThis.browser || globalThis.chrome;
const action = api.action || api.browserAction;
const RETRY_OFF_MS = 50 * 1000;      // Chrome-type browsers: after "turned off for this browser"
/** The browser, as the panel's "Keep in …" names it (chrome-background.js says which Chrome-type one). */
const BROWSER_NAME = typeof globalThis.zirahBrowserName === "string" ? globalThis.zirahBrowserName : "Firefox";

let look = ZirahLook.clean(null);

// ---- the bridge -------------------------------------------------------------------------------------------
class BridgeError extends Error {
  constructor(code) {
    super(code);
    this.code = code;
  }
}

let port = null;
let nextId = 1;
let failedAt = 0;
let helper = "";             // "on" (the bridge answered), "off" (the person turned it off for this browser), "lost"
const waiting = new Map();   // id → {resolve, reject, timer}

function connect() {
  if (port) return true;
  if (Date.now() - failedAt < (helper === "off" ? RETRY_OFF_MS : RETRY_MS)) return false;
  let p;
  try {
    p = api.runtime.connectNative(HOST);
  } catch (e) {
    failedAt = Date.now();
    return false;
  }
  port = p;
  p.onMessage.addListener(fromBridge);
  p.onDisconnect.addListener(() => {
    if (port === p) port = null;
    // (Chrome says why in runtime.lastError, Firefox in port.error)
    const lastError = globalThis.browser ? null : api.runtime.lastError;
    if (p.error || lastError) failedAt = Date.now();
    for (const [id, w] of waiting) {
      clearTimeout(w.timer);
      w.reject(new BridgeError("unavailable"));
      waiting.delete(id);
    }
  });
  return true;
}

function bridge(type, params = {}) {
  return new Promise((resolve, reject) => {
    if (!connect()) {
      reject(new BridgeError("unavailable"));
      return;
    }
    const id = nextId++;
    const timer = setTimeout(() => {
      waiting.delete(id);
      reject(new BridgeError("timeout"));
    }, CALL_MS);
    waiting.set(id, { resolve, reject, timer });
    try {
      port.postMessage({ ...params, v: PROTOCOL, id, type });
    } catch (e) {
      clearTimeout(timer);
      waiting.delete(id);
      reject(new BridgeError("unavailable"));
    }
  });
}

/** Whether the bridge is there; Chrome-type browsers' chrome-background.js follows it (Firefox has no hook). */
function helperIs(state) {
  if (state === helper) return;
  if (helper === "off") settingsKnown = null;   // turned on again: ask Downloads' settings now
  helper = state;
  if (typeof globalThis.zirahHelperState === "function") globalThis.zirahHelperState(state);
}

function fromBridge(m) {
  if (!m || typeof m !== "object") return;
  if (m.event === "theme") {
    setLook(m.look);
    return;
  }
  // A Chrome-type browser's helper the person turned off (zirah-browser-host says so and hangs up)
  if (m.event === "off") {
    failedAt = Date.now();
    settingsKnown = { enabled: false, minBytes: -1, at: Date.now() };
    helperIs("off");
    return;
  }
  const w = waiting.get(m.id);
  if (!w) return;
  waiting.delete(m.id);
  clearTimeout(w.timer);
  if (m.ok === true) w.resolve(m);
  else w.reject(new BridgeError(typeof m.error === "string" ? m.error : "failed"));
}

// ---- Downloads' settings ------------------------------------------------------------------------------------
let settingsKnown = null;   // {enabled, minBytes, at}
let settingsAsked = null;

/** Downloads' "hand over from Firefox" switch and size; off when Downloads can't be reached. */
function settings() {
  if (settingsKnown && Date.now() - settingsKnown.at < SETTINGS_MS) return Promise.resolve(settingsKnown);
  if (!settingsAsked) {
    settingsAsked = bridge("settings")
      .then((r) => ({ enabled: r.enabled === true && Number.isSafeInteger(r.minBytes) && r.minBytes >= 0,
                      minBytes: Number.isSafeInteger(r.minBytes) ? r.minBytes : -1 }),
            () => ({ enabled: false, minBytes: -1 }))
      .then((s) => {
        s.at = Date.now();
        settingsKnown = s;
        settingsAsked = null;
        return s;
      });
  }
  return settingsAsked;
}

// ---- the rules ----------------------------------------------------------------------------------------------
function parseUrl(s) {
  try { return typeof s === "string" ? new URL(s) : null; } catch (e) { return null; }
}
/** An http(s) address without a user name or password in it. */
function webUrl(s) {
  const u = parseUrl(s);
  return u && (u.protocol === "http:" || u.protocol === "https:") && u.hostname && !u.username && !u.password ? u : null;
}
/** The address as it may go to the bridge, or "". */
function sendable(s) {
  return typeof s === "string" && s.length <= MAX_URL && /^[\x21-\x7e]+$/.test(s) && webUrl(s) ? s : "";
}

const ours = new Set();         // downloads this add-on started
const restarting = new Map();   // address → when we restarted it in Firefox
const handling = new Set();

/** Why a new download stays in Firefox before its size is even looked at, or null. */
function skipReason(item, now) {
  if (!item || typeof item !== "object" || !Number.isInteger(item.id)) return "invalid";
  if (item.incognito !== false) return "private";
  if (!sendable(item.url)) return "address";
  if (item.byExtensionId === api.runtime.id || ours.has(item.id)) return "ours";
  const restarted = restarting.get(item.url);
  if (restarted !== undefined && now - restarted < RESTART_MS) return "ours";
  if (item.state !== undefined && item.state !== "in_progress") return "state";
  const started = Date.parse(item.startTime);
  if (Number.isFinite(started) && now - started > FRESH_MS) return "old";
  return null;
}

/** The download's size in bytes, or -1 while Firefox doesn't know it. */
function sizeOf(item) {
  const sizes = [item.totalBytes, item.fileSize].filter((n) => Number.isSafeInteger(n) && n > 0);
  return sizes.length ? Math.max(...sizes) : -1;
}

/** Bigger than Downloads' limit (not equal to it), while handing over is on. */
function shouldHandOver(size, s) {
  return !!s && s.enabled === true && Number.isSafeInteger(s.minBytes) && s.minBytes >= 0 && size > s.minBytes;
}

function lastSegment(u) {
  const url = parseUrl(u);
  if (!url) return "";
  const s = url.pathname.slice(url.pathname.lastIndexOf("/") + 1);
  try { return decodeURIComponent(s); } catch (e) { return s; }
}

/** A plain file name: no folders, no control or text-direction characters, at most 255 bytes. */
function plainName(s) {
  if (typeof s !== "string") return "";
  let n = s.slice(s.lastIndexOf("/") + 1).replace(/[\u0000-\u001f\u007f-\u009f؜‎‏‪-‮⁦-⁩]/g, "_");
  if (n === "." || n === "..") return "";
  const bytes = (t) => new TextEncoder().encode(t).length;
  if (bytes(n) > 255) {
    const dot = n.lastIndexOf(".");
    const ext = dot > 0 && n.length - dot <= 16 ? n.slice(dot) : "";
    const stem = Array.from(n.slice(0, n.length - ext.length));
    while (stem.length && bytes(stem.join("") + ext) > 255) stem.pop();
    n = stem.join("") + ext;
  }
  return n;
}

function fileName(item) {
  return plainName(item.filename) || plainName(lastSegment(item.url)) || "download";
}

/** "3.1 GB", "20 MB", "512 bytes": 1000-based, as Downloads shows sizes and its "bigger than 20 MB" setting. */
function formatSize(n) {
  if (!Number.isFinite(n) || n < 0) return "";
  if (n < 1000) return n === 1 ? "1 byte" : `${Math.round(n)} bytes`;
  const units = ["KB", "MB", "GB", "TB", "PB"];
  let v = n / 1000, i = 0;
  while (v >= 1000 && i < units.length - 1) {
    v /= 1000;
    i++;
  }
  const text = v < 9.95 ? v.toFixed(1).replace(/\.0$/, "") : String(Math.round(v));
  return `${text} ${units[i]}`;
}

// ---- watching downloads ---------------------------------------------------------------------------------------
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function current(id) {
  try {
    const found = await api.downloads.search({ id });
    return (Array.isArray(found) && found[0]) || null;
  } catch (e) {
    return null;
  }
}

/** The size once Firefox knows it, waiting up to 3 seconds; -1 if it doesn't, or the download stopped. */
async function knownSize(item) {
  let size = sizeOf(item);
  const until = Date.now() + SIZE_WAIT_MS;
  while (size <= 0 && Date.now() < until) {
    await sleep(SIZE_POLL_MS);
    const now = await current(item.id);
    if (!now || now.state !== "in_progress") return -1;
    size = sizeOf(now);
  }
  return size;
}

async function created(item) {
  if (skipReason(item, Date.now()) || handling.has(item.id)) return;
  handling.add(item.id);
  try {
    const size = await knownSize(item);
    if (size <= 0) return;   // still unknown: Firefox keeps it
    const s = await settings();
    if (!shouldHandOver(size, s)) return;
    const now = await current(item.id);
    if (!now || skipReason(now, Date.now())) return;   // finished or stopped meanwhile
    await handOver(now, size, s);
  } finally {
    handling.delete(item.id);
  }
}

api.downloads.onCreated.addListener((item) => { created(item).catch(() => {}); });

// ---- a download Firefox kept is finished ------------------------------------------------------------------------
/** An http(s) address with nothing private left in it (no sign-in, nothing after "?" or "#"), or "". */
function plainUrl(s) {
  const u = parseUrl(s);
  if (!u || (u.protocol !== "http:" && u.protocol !== "https:")) return "";
  u.username = u.password = u.search = u.hash = "";
  return sendable(u.href);
}

async function finished(id) {
  const item = await current(id);
  if (!item || item.state !== "complete" || item.exists === false || item.incognito !== false) return;
  if (typeof item.filename !== "string" || !item.filename.startsWith("/")) return;
  const from = parseUrl(item.url);
  if (!from || from.protocol === "file:") return;   // a file of this computer's, copied
  const tab = await pageOf(item);
  // A page's own script can make the file (blob:https://site/…): the site is known all the same
  const page = plainUrl(tab && tab.url) || plainUrl(item.referrer) || (from.protocol === "blob:" ? plainUrl(from.origin) : "");
  const url = plainUrl(item.url);
  const request = { path: item.filename };
  if (url) request.url = url;
  if (page) request.page = page;
  await bridge("mark", request);
}

if (api.downloads.onChanged)
  api.downloads.onChanged.addListener((d) => {
    // (no bridge, or an older one that doesn't know "mark": the file just isn't marked)
    if (d && d.state && d.state.current === "complete") finished(d.id).catch(() => {});
  });

// ---- handing over ----------------------------------------------------------------------------------------------
/** The tab the download was started from: the one showing the referrer (or, when only the site was sent, a tab of that site). */
async function pageOf(item) {
  const ref = webUrl(item.referrer);
  if (!ref) return null;
  let tabs;
  try {
    tabs = await api.tabs.query({});
  } catch (e) {
    return null;
  }
  const store = typeof item.cookieStoreId === "string" ? item.cookieStoreId : "";
  const usable = (Array.isArray(tabs) ? tabs : []).filter((t) => t && Number.isInteger(t.id) && t.id >= 0 && t.incognito === false
    && webUrl(t.url) && (!store || !t.cookieStoreId || t.cookieStoreId === store));
  const bare = (u) => webUrl(u).href.split("#")[0];
  let pool = usable.filter((t) => bare(t.url) === bare(ref.href));
  // A link to another site usually sends only "https://site/" as the referrer.
  if (!pool.length && ref.pathname === "/" && !ref.search) pool = usable.filter((t) => webUrl(t.url).origin === ref.origin);
  if (!pool.length) return null;
  pool.sort((a, b) => (Number(b.active === true) - Number(a.active === true)) || ((b.lastAccessed || 0) - (a.lastAccessed || 0)));
  return { tabId: pool[0].id, url: pool[0].url };
}

function hostOf(u) {
  const url = parseUrl(u);
  return url ? url.hostname.toLowerCase() : "";
}

/** A Firefox cookie as the bridge takes it, or null when it can't be sent in a header as it is. */
function cookieOut(c) {
  if (!c || typeof c !== "object") return null;
  const { name, value, domain, path } = c;
  if (typeof name !== "string" || typeof value !== "string" || typeof domain !== "string" || typeof path !== "string") return null;
  if (/[\u0000-\u001f\u007f-\u009f;=]/.test(name) || /[\u0000-\u001f\u007f-\u009f;]/.test(value) || name.length > 4096 || value.length > 4096) return null;
  if (!/^\.?[A-Za-z0-9_.:[\]-]{1,254}$/.test(domain) || !path.startsWith("/") || path.length > 1024 || /[\u0000-\u001f\u007f-\u009f;]/.test(path)) return null;
  const expires = c.session === true || !Number.isFinite(c.expirationDate) ? 0
    : Math.min(Number.MAX_SAFE_INTEGER, Math.max(0, Math.floor(c.expirationDate)));
  return { name, value, domain, path, secure: c.secure === true, httpOnly: c.httpOnly === true, hostOnly: c.hostOnly === true, expires };
}

/** The cookies Firefox would send to one address, from the download's cookie store. */
async function cookieList(url, storeId, pageUrl) {
  const base = { url };
  if (typeof storeId === "string" && storeId) base.storeId = storeId;
  let list;
  try {
    list = await api.cookies.getAll(base);
  } catch (e) {
    // First-party isolation wants a firstPartyDomain: ask across all of them
    // and keep the cookies of the page's own site.
    try {
      const all = await api.cookies.getAll({ ...base, firstPartyDomain: null });
      const host = hostOf(pageUrl) || hostOf(url);
      list = (Array.isArray(all) ? all : []).filter((c) => !c.firstPartyDomain || host === c.firstPartyDomain
        || host.endsWith("." + c.firstPartyDomain));
    } catch (e2) {
      list = [];
    }
  }
  if (!Array.isArray(list)) list = [];
  // A download from a frame of another site gets that site's cookies kept for the page.
  if (!list.length && pageUrl && hostOf(pageUrl) !== hostOf(url)) {
    try {
      const parted = await api.cookies.getAll({ ...base, partitionKey: { topLevelSite: webUrl(pageUrl).origin } });
      if (Array.isArray(parted)) list = parted;
    } catch (e) { /* no partitioned cookies, or this Firefox can't say */ }
  }
  return list;
}

async function cookiesFor(urls, storeId, pageUrl) {
  const out = new Map();   // name, domain, path → cookie
  for (const url of urls)
    for (const c of await cookieList(url, storeId, pageUrl)) {
      const k = cookieOut(c);
      const key = k && `${k.name}\n${k.domain}\n${k.path}`;
      if (k && !out.has(key)) out.set(key, k);
    }
  const kept = [];
  let bytes = 0;
  for (const c of out.values()) {
    const size = c.name.length + c.value.length + c.domain.length + c.path.length;
    if (kept.length >= MAX_COOKIES || bytes + size > COOKIE_BYTES) break;
    bytes += size;
    kept.push(c);
  }
  return kept;
}

function within(promise, ms) {
  let timer;
  return Promise.race([promise, new Promise((resolve, reject) => { timer = setTimeout(() => reject(new Error("timeout")), ms); })])
    .finally(() => clearTimeout(timer));
}

/** Code run in a page's top frame: Firefox's tabs.executeScript, or scripting.executeScript (Chrome-type
 *  browsers, MV3: no code strings there, only a function with its arguments, or files). The results, one a frame. */
function inPage(tabId, what) {
  if (api.tabs.executeScript) {
    const details = what.files ? { file: "/" + what.files[0] } : { code: `(${what.func})(${JSON.stringify(what.args[0])});` };
    return api.tabs.executeScript(tabId, details);
  }
  const details = what.files ? { target: { tabId }, files: what.files } : { target: { tabId }, func: what.func, args: what.args };
  return api.scripting.executeScript(details).then((all) => (Array.isArray(all) ? all.map((r) => r && r.result) : []));
}

/** A checksum shown for the file on its page, found by checksum.js run in that page; "" if none. */
async function checksumIn(tabId, urls, names) {
  try {
    const results = await within(inPage(tabId, { func: zirahFindChecksum, args: [{ urls, names }] }), SCRIPT_MS);
    const r = Array.isArray(results) ? results[0] : null;
    return typeof r === "string" && CHECKSUM.test(r) ? r : "";
  } catch (e) {
    return "";
  }
}

async function handOver(item, size, s) {
  const page = await pageOf(item);
  const name = fileName(item);
  const finalUrl = sendable(item.finalUrl) && item.finalUrl !== item.url ? item.finalUrl : "";
  const again = { url: item.url, filename: name, storeId: item.cookieStoreId };
  let r;
  try {
    const names = [...new Set([name, lastSegment(item.url), lastSegment(finalUrl)].filter(Boolean))];
    const [cookies, checksum] = await Promise.all([
      cookiesFor([item.url, finalUrl].filter(Boolean), item.cookieStoreId, page && page.url),
      page ? checksumIn(page.tabId, [item.url, finalUrl].filter(Boolean), names) : ""
    ]);
    const request = { url: item.url, filename: name, size, cookies };
    if (finalUrl) request.finalUrl = finalUrl;
    if (typeof item.mime === "string" && item.mime.length <= 255 && /^[\x20-\x7e]*$/.test(item.mime) && item.mime) request.mime = item.mime;
    if (sendable(item.referrer)) request.referrer = item.referrer;
    if (page && sendable(page.url)) request.page = page.url;
    const ua = typeof navigator === "object" && typeof navigator.userAgent === "string" ? navigator.userAgent : "";
    if (ua && ua.length <= 1024 && /^[\x20-\x7e]+$/.test(ua)) request.userAgent = ua;
    if (checksum) request.checksum = checksum;
    // Firefox's copy carries on meanwhile: if this fails, it simply finishes
    r = await bridge("handOver", request);
  } catch (e) {
    return;   // the bridge is missing, Downloads was too slow to start or failed: Firefox keeps its copy
  }
  if (r.status !== "accepted" || typeof r.download !== "string" || !r.download) return;   // Downloads said no
  // Downloads has it: Firefox's copy stops, once, and leaves its list
  try {
    await api.downloads.cancel(item.id);
  } catch (e) {
    // It finished (or stopped) in Firefox meanwhile: Firefox has it, Downloads lets go
    bridge("takeBack", { download: r.download }).catch(() => {});
    return;
  }
  Promise.resolve(api.downloads.erase({ id: item.id })).catch(() => {});
  announce({ download: r.download, again, name, size, from: hostOf(item.url), limit: s.minBytes, page });
}

/** Start the same download in Firefox again, and never hand that one over. */
async function restart(a) {
  const options = { url: a.url, conflictAction: "uniquify" };
  if (typeof a.storeId === "string" && a.storeId && a.storeId !== "firefox-default") options.cookieStoreId = a.storeId;
  restarting.set(a.url, Date.now());
  setTimeout(() => { if (Date.now() - (restarting.get(a.url) || 0) >= RESTART_MS) restarting.delete(a.url); }, RESTART_MS + 100);
  const tries = a.filename ? [{ ...options, filename: a.filename }, options] : [options];
  for (const t of tries) {
    try {
      ours.add(await api.downloads.download(t));
      return true;
    } catch (e) { /* a name Firefox won't take: let it choose one */ }
  }
  return false;
}

// ---- after a hand-over: the panel in the page, and the lit toolbar button ------------------------------------
const offers = new Map();   // token → {download, again, tabId, at}

function token() {
  const b = new Uint8Array(16);
  crypto.getRandomValues(b);
  return Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
}

/** The tab to show the panel in: where the download came from, or else the tab in front. */
async function panelTab(page) {
  if (page) return page.tabId;
  try {
    const [t] = await api.tabs.query({ active: true, lastFocusedWindow: true });
    if (t && Number.isInteger(t.id) && t.incognito === false && webUrl(t.url)) return t.id;
  } catch (e) { /* no window */ }
  return null;
}

async function announce(d) {
  lightIcon();
  const tabId = await panelTab(d.page);
  if (tabId === null) return;   // a page we can't draw in: the lit button says it
  const t = token();
  offers.set(t, { download: d.download, again: d.again, tabId, at: Date.now() });
  setTimeout(() => offers.delete(t), OFFER_MS);
  const panel = { token: t, look, name: d.name, size: formatSize(d.size), from: d.from, limit: d.limit > 0 ? formatSize(d.limit) : "" };
  if (BROWSER_NAME !== "Firefox") panel.browser = BROWSER_NAME;
  try {
    await inPage(tabId, { files: ["look.js"] });
    await inPage(tabId, { files: ["panel.js"] });
    await api.tabs.sendMessage(tabId, { type: "downloadsPanel", panel }, { frameId: 0 });
  } catch (e) { /* the tab went away or doesn't take scripts */ }
}

async function keep(t, tabId) {
  const o = typeof t === "string" ? offers.get(t) : undefined;
  if (!o || o.tabId !== tabId || Date.now() - o.at > OFFER_MS) return { ok: false, error: "stale" };
  offers.delete(t);
  try {
    await bridge("takeBack", { download: o.download });
  } catch (e) { /* Downloads is gone: Firefox fetches it all the same */ }
  return { ok: await restart(o.again) };
}

/** A message listener's answer: Firefox takes the promise; Chrome-type browsers take it through sendResponse. */
function answer(promise, sendResponse) {
  if (globalThis.browser) return promise;
  promise.then(sendResponse, () => sendResponse({ ok: false, error: "failed" }));
  return true;
}

api.runtime.onMessage.addListener((m, sender, sendResponse) => {
  if (!m || typeof m !== "object" || !sender || sender.id !== api.runtime.id || !sender.tab || !Number.isInteger(sender.tab.id)
      || sender.frameId !== 0) return undefined;
  if (m.type === "keep") return answer(keep(m.token, sender.tab.id), sendResponse);
  if (m.type === "open") return answer(bridge("show").then(() => ({ ok: true }), (e) => ({ ok: false, error: e.code || "failed" })), sendResponse);
  return undefined;
});

// ---- the toolbar button: opens Downloads -------------------------------------------------------------------------
let litUntil = 0;
let litTimer = null;

/** A canvas: a page's in Firefox's background page, an OffscreenCanvas in a service worker. */
function canvasOf(size) {
  if (typeof document !== "undefined") {
    const c = document.createElement("canvas");
    c.width = c.height = size;
    return c;
  }
  return new OffscreenCanvas(size, size);
}

function drawIcon(size, lit) {
  const tk = ZirahLook.tokens(look);
  const canvas = canvasOf(size);
  const g = canvas.getContext("2d");
  if (lit) {
    // On the accent for a moment after a hand-over, like Passwords' button with a password to save.
    g.fillStyle = tk.mono ? "#000000" : tk.accent;
    const r = tk.ir ? size * 0.22 : 0;
    g.beginPath();
    g.roundRect ? g.roundRect(0, 0, size, size, r) : g.rect(0, 0, size, size);
    g.fill();
  }
  g.save();
  const inset = lit ? size * 0.1 : 0;
  const s = (size - 2 * inset) / 24;
  g.translate(inset, inset);
  g.scale(s, s);
  g.lineWidth = 2;
  g.lineCap = "round";
  g.lineJoin = "round";
  g.strokeStyle = lit ? "#FFFFFF" : tk.chromeText;
  g.stroke(new Path2D(ICON_PATH));
  g.restore();
  return g.getImageData(0, 0, size, size);
}

function setIcon() {
  const lit = Date.now() < litUntil;
  try {
    Promise.resolve(action.setIcon({ imageData: { 16: drawIcon(16, lit), 32: drawIcon(32, lit) } })).catch(() => {});
  } catch (e) { /* no canvas */ }
}

function lightIcon() {
  litUntil = Date.now() + PANEL_MS;
  setIcon();
  clearTimeout(litTimer);
  litTimer = setTimeout(setIcon, PANEL_MS + 50);
}

function setLook(l) {
  look = ZirahLook.clean(l);
  setIcon();
}

action.onClicked.addListener(() => { bridge("show").catch(() => {}); });

// ---- start: the theme for the toolbar button (this starts the bridge, not Downloads) ---------------------------
/** Also how a Chrome-type browser's extension asks again after the person turned the helper off. */
function hello() {
  return bridge("hello").then((r) => {
    helperIs("on");
    setLook(r.look);
  }, () => { if (helper !== "off") helperIs("lost"); });
}

setIcon();
hello();
