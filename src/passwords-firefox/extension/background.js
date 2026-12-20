// The add-on's background page: it owns the one connection to the bridge
// (org.ferrix.passwords, started by Firefox) and decides what each page may
// ask for. Content scripts run inside web pages' processes, so everything
// they say is checked here, and where a request comes from is always taken
// from the browser (the sender's tab and frame URL), never from the message.
//
//   content script ──runtime.sendMessage──▶ background ──native port──▶ bridge ──D-Bus──▶ keyring
//
// Kept here and nowhere in the page: which logins were offered to which
// frame (only those can be filled), a password typed at sign-in until the
// person answers "Save?" (the panel never gets it back), and strong
// passwords made for a tab (to keep the one used at sign-up).
//
// The same file is the Chrome-type browsers' extension (Chrome, Edge, Brave,
// Chromium from the Ferrix Store): there it runs in a service worker
// (chrome-background.js loads it), with chrome.* and the bridge reached
// through ferrix-browser-shim (src/browser-helpers). What differs is kept to
// `api`, `action`, `answer` and drawing without a page; in Firefox
// everything is as before.
"use strict";

const HOST = "org.ferrix.passwords";
const PROTOCOL = 1;
const QUICK_MS = 30 * 1000;          // most answers
const PROMPT_MS = 200 * 1000;        // the keyring's prompt waits up to 3 minutes
const RETRY_MS = 10 * 1000;          // after the bridge couldn't start
const OFFERED_MS = 10 * 60 * 1000;   // a listed login can be picked for this long
const CANDIDATE_MS = 5 * 60 * 1000;  // a typed password waits this long for the sign-in
const SAVE_MS = 3 * 60 * 1000;       // "Save this password?" is offered this long
const GENERATED_MS = 30 * 60 * 1000;
const KEY_PATH = "M15 7a4 4 0 1 1-3.9 4.9L4 19v2h3v-2h2v-2h2l1.1-1.1A4 4 0 0 1 15 7z M16 9h.01";

// Firefox's browser.* (promises), or chrome.* in a Chrome-type browser
const api = globalThis.browser || globalThis.chrome;
const action = api.action || api.browserAction;
const RETRY_OFF_MS = 50 * 1000;      // Chrome-type browsers: after "turned off for this browser"

let look = FerrixLook.clean(null);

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

function bridge(type, params = {}, mayPrompt = false) {
  return new Promise((resolve, reject) => {
    if (!connect()) {
      reject(new BridgeError("unavailable"));
      return;
    }
    const id = nextId++;
    const timer = setTimeout(() => {
      waiting.delete(id);
      reject(new BridgeError("timeout"));
    }, mayPrompt ? PROMPT_MS : QUICK_MS);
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
  helper = state;
  if (typeof globalThis.ferrixHelperState === "function") globalThis.ferrixHelperState(state);
}

function fromBridge(m) {
  if (!m || typeof m !== "object") return;
  if (m.event === "theme") {
    setLook(m.look);
    return;
  }
  // A Chrome-type browser's helper the person turned off (ferrix-browser-host says so and hangs up)
  if (m.event === "off") {
    failedAt = Date.now();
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

// ---- where a message came from ----------------------------------------------------------------------------
function parseUrl(s) {
  try { return typeof s === "string" ? new URL(s) : null; } catch (e) { return null; }
}
function bare(host) { return host.replace(/^www\./, ""); }
/** One host inside the other (accounts.example.com and example.com). Only decides whether to ask first. */
function sameSite(a, b) {
  a = bare(a);
  b = bare(b);
  return a === b || a.endsWith("." + b) || b.endsWith("." + a);
}
function isLocal(host) {
  return host === "localhost" || host.endsWith(".localhost") || host === "127.0.0.1" || host === "[::1]";
}
function isWeb(url) { return !!url && (url.protocol === "https:" || url.protocol === "http:") && !!url.hostname; }

/** The frame a message came from, as the browser knows it. */
function frameOf(sender) {
  if (!sender || sender.id !== api.runtime.id || !sender.tab || typeof sender.tab.id !== "number" || sender.tab.id < 0) return null;
  if (typeof sender.frameId !== "number") return null;
  const url = parseUrl(sender.url);
  if (!isWeb(url) || url.origin === "null") return null;
  const top = sender.frameId === 0 ? url : parseUrl(sender.tab.url);
  const host = url.hostname.toLowerCase();
  const topHost = isWeb(top) ? top.hostname.toLowerCase() : "";
  return {
    tabId: sender.tab.id,
    frameId: sender.frameId,
    origin: url.origin,
    host,
    topHost,
    topOrigin: isWeb(top) ? top.origin : "",
    active: sender.tab.active === true,
    secure: url.protocol === "https:" || isLocal(host),
    // A sign-in form shown by another site's page (an unknown top counts as other).
    crossSite: sender.frameId !== 0 && !(topHost && sameSite(host, topHost))
  };
}

// ---- per tab ----------------------------------------------------------------------------------------------
const tabs = new Map();
function tabState(id) {
  let t = tabs.get(id);
  if (!t) {
    t = {
      offered: new Map(),      // frameId → {origin, logins: Map(id → username), at}
      passkeys: new Map(),     // frameId → {origin, ids: Set(credential id), at}: offered in the fill list
      candidates: new Map(),   // frameId → a typed sign-in, waiting for submit or navigation
      generated: [],           // [{origin, host, password, at}], newest first
      picked: null,            // {host, login, at}: put first in the next step's list
      seen: null,              // {host, username, at}: the user name from a first step
      pending: null,           // the "Save?" waiting for an answer
      answered: null           // {origin, username, at}: don't ask twice about one sign-in
    };
    tabs.set(id, t);
  }
  return t;
}

function common(f) {
  return { site: bare(f.host), insecure: !f.secure, crossSite: f.crossSite ? (bare(f.topHost) || "another site") : null, look };
}

function str(v, max) { return typeof v === "string" && v.length <= max ? v : null; }

/** A login this frame was shown for its own site, recently. */
function offeredLogin(f, login) {
  const o = tabState(f.tabId).offered.get(f.frameId);
  if (typeof login !== "string" || !o || o.origin !== f.origin || Date.now() - o.at > OFFERED_MS || !o.logins.has(login))
    throw new BridgeError("notForSite");
  return { id: login, username: o.logins.get(login) };
}

function needsConfirm(f, m) {
  // http pages, and forms from another site's page, only when the person said so.
  if ((!f.secure || f.crossSite) && m.confirmed !== true) throw new BridgeError("needsConfirm");
}

function candidateOf(m, f) {
  const username = str(m.username, 512), password = str(m.password, 1024);
  if (username === null || !password || !["login", "signup", "change"].includes(m.kind)) return null;
  return { tabId: f.tabId, frameId: f.frameId, origin: f.origin, host: f.host, username: username.trim(), password, kind: m.kind, at: Date.now() };
}

// ---- "Save this password?" --------------------------------------------------------------------------------
function token() {
  const b = new Uint8Array(16);
  crypto.getRandomValues(b);
  return Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
}

function panelData(p) {
  return { token: p.token, site: bare(p.host), username: p.username, update: p.update, look };
}

function showSave(tabId, p) {
  p.shows++;
  call(() => api.tabs.sendMessage(tabId, { type: "showSave", save: panelData(p) }, { frameId: 0 })).catch(() => {});
}

function clearPending(tabId, only) {
  const t = tabs.get(tabId);
  if (!t || !t.pending || (only && t.pending !== only)) return;
  clearTimeout(t.pending.timer);
  t.pending.password = "";
  t.pending = null;
  setIcon(tabId, false);
}

async function promote(c) {
  if (Date.now() - c.at > CANDIDATE_MS) return;
  const t = tabState(c.tabId);
  // A two-step sign-in: the user name came with the first step.
  if (!c.username && t.seen && Date.now() - t.seen.at < OFFERED_MS && sameSite(t.seen.host, c.host)) c.username = t.seen.username;
  const p = t.pending;
  if (p && p.origin === c.origin && p.username === c.username && p.password === c.password) return;
  const a = t.answered;
  if (a && a.origin === c.origin && a.username === c.username && Date.now() - a.at < 60 * 1000) return;

  let check;
  try {
    check = await bridge("checkSave", { origin: c.origin, username: c.username, password: c.password });
  } catch (e) {
    return;
  }
  if (check.state === "same") {
    if (typeof check.login === "string") bridge("markUsed", { origin: c.origin, login: check.login }).catch(() => {});
    return;
  }
  if (check.state !== "new" && check.state !== "update") return;   // "never" for this site
  const made = t.generated.find((g) => g.origin === c.origin && g.password === c.password && Date.now() - g.at < GENERATED_MS);
  if (made && check.state === "new") {
    // "Kept in Passwords when you sign up": the person chose our strong password.
    t.generated = t.generated.filter((g) => g !== made);
    t.answered = { origin: c.origin, username: c.username, at: Date.now() };
    bridge("save", { origin: c.origin, username: c.username, password: c.password }).catch(() => {});
    return;
  }
  clearPending(c.tabId);
  const pending = {
    token: token(), origin: c.origin, host: c.host, username: c.username, password: c.password,
    update: check.state === "update", at: Date.now(), shows: 0
  };
  pending.timer = setTimeout(() => clearPending(c.tabId, pending), SAVE_MS);
  t.pending = pending;
  setIcon(c.tabId, true);
  // Now, in this page; after a navigation, the next page asks for it (pendingSave).
  showSave(c.tabId, pending);
}

// ---- passkeys ---------------------------------------------------------------------------------------------
// A frame may use passkeys when it is a secure page (https, or localhost) and
// of the same site as the tab's page; anything else goes to Firefox's own
// WebAuthn ("notHere"). The origin is always Firefox's record of the frame.
function passkeyFrame(f, needsActive) {
  if (!f.secure || f.crossSite) throw new BridgeError("notHere");
  // A tab in the background doesn't get to put a sheet in front of the person.
  if (needsActive && !f.active) throw new BridgeError("notFocused");
}

const B64 = /^[A-Za-z0-9_-]{1,2048}$/;
function b64(v) { return typeof v === "string" && B64.test(v) ? v : undefined; }
function b64List(v) {
  return Array.isArray(v) ? v.slice(0, 64).filter((x) => typeof x === "string" && /^[A-Za-z0-9_-]{1,1400}$/.test(x)) : undefined;
}

/** The bridge request: the page's fields, checked again, and the site from Firefox. */
function passkeyParams(m, f, kind) {
  const r = m && m.request && typeof m.request === "object" ? m.request : null;
  const picked = r && kind === "get" ? b64(r.picked) : undefined;
  passkeyFrame(f, picked === undefined);
  if (!r || !b64(r.challenge)) throw new BridgeError("badRequest");
  const p = { origin: f.origin, challenge: r.challenge };
  if (f.frameId !== 0 && f.topOrigin && f.topOrigin !== f.origin) {
    p.crossOrigin = true;
    p.topOrigin = f.topOrigin;
  }
  if (str(r.rpId, 253) !== null && r.rpId !== undefined) p.rpId = r.rpId;
  if (/^[A-Za-z0-9]{8,64}$/.test(r.token || "")) p.token = r.token;
  if (kind === "create") {
    if (!b64(r.userId)) throw new BridgeError("badRequest");
    p.userId = r.userId;
    for (const k of ["rpName", "userName", "userDisplayName"]) if (str(r[k], 256) !== null) p[k] = r[k];
    if (Array.isArray(r.algs)) p.algs = r.algs.filter(Number.isInteger).slice(0, 32);
    const exclude = b64List(r.exclude);
    if (exclude) p.exclude = exclude;
  } else {
    const allow = b64List(r.allow);
    if (allow) p.allow = allow;
    p.mediation = r.mediation === "conditional" ? "conditional" : "modal";
    if (picked !== undefined) p.picked = picked;
  }
  return p;
}

/** What goes back to the page: the keyring's answer, checked (base64url strings and the algorithm). */
function credentialOf(c, created) {
  if (!c || typeof c !== "object") throw new BridgeError("failed");
  const keys = created ? ["credentialId", "clientDataJSON", "attestationObject", "authenticatorData", "publicKey"]
                       : ["credentialId", "clientDataJSON", "authenticatorData", "signature"];
  const out = {};
  for (const k of keys) {
    if (typeof c[k] !== "string" || !/^[A-Za-z0-9_-]+$/.test(c[k])) throw new BridgeError("failed");
    out[k] = c[k];
  }
  if (created) out.alg = Number.isInteger(c.alg) ? c.alg : -7;
  else if (typeof c.userHandle === "string" && /^[A-Za-z0-9_-]*$/.test(c.userHandle)) out.userHandle = c.userHandle;
  return out;
}

/** The passkeys this frame may show in its fill list (no secrets), remembered as offered. */
async function passkeysFor(f, rpId) {
  try {
    passkeyFrame(f, false);
    const r = await bridge("passkeys", rpId ? { origin: f.origin, rpId } : { origin: f.origin });
    const list = (Array.isArray(r.passkeys) ? r.passkeys : []).filter((p) => p && b64(p.id)).slice(0, 20).map((p) => ({
      id: p.id, username: str(p.username, 512) || str(p.displayName, 256) || "", title: str(p.title, 256) || "",
      lastUsed: Number.isFinite(p.lastUsed) ? p.lastUsed : 0
    }));
    tabState(f.tabId).passkeys.set(f.frameId, { origin: f.origin, ids: new Set(list.map((p) => p.id)), at: Date.now() });
    return list;
  } catch (e) {
    return [];
  }
}

// ---- what content scripts may ask -------------------------------------------------------------------------
const handlers = {
  async logins(m, f) {
    // With a request as-you-type waiting in the page: its passkeys too, first in the list.
    const keys = m.passkeys === true ? passkeysFor(f, str(m.rpId, 253) || "") : Promise.resolve([]);
    let r;
    try {
      r = await bridge("logins", { origin: f.origin });
    } catch (e) {
      if (e.code === "locked") return { ok: true, locked: true, logins: [], passkeys: await keys, ...common(f) };
      throw e;
    }
    const list = (Array.isArray(r.logins) ? r.logins : []).filter((l) => l && typeof l.id === "string").slice(0, 50).map((l) => ({
      id: l.id, username: str(l.username, 512) || "", title: str(l.title, 256) || "", site: str(l.site, 256) || "",
      lastUsed: Number.isFinite(l.lastUsed) ? l.lastUsed : 0
    }));
    const t = tabState(f.tabId);
    t.offered.set(f.frameId, { origin: f.origin, logins: new Map(list.map((l) => [l.id, l.username])), at: Date.now() });
    const p = t.picked;
    const preferred = p && Date.now() - p.at < OFFERED_MS && sameSite(p.host, f.host) && list.some((l) => l.id === p.login) ? p.login : null;
    return { ok: true, logins: list, preferred, passkeys: await keys, ...common(f) };
  },

  // ---- passkeys (see passkeys.js and passkeys-page.js) ----
  async passkeyCreate(m, f) {
    const params = passkeyParams(m, f, "create");
    const r = await bridge("passkeyCreate", params, true);
    return { ok: true, credential: credentialOf(r.credential, true) };
  },

  async passkeyGet(m, f) {
    const params = passkeyParams(m, f, "get");
    if (params.picked !== undefined) {
      // Only a passkey this frame showed in its fill list, for its own site, lately.
      const o = tabState(f.tabId).passkeys.get(f.frameId);
      if (!o || o.origin !== f.origin || Date.now() - o.at > OFFERED_MS || !o.ids.has(params.picked)) throw new BridgeError("notForSite");
    }
    const r = await bridge("passkeyGet", params, true);
    return { ok: true, credential: credentialOf(r.credential, false) };
  },

  async passkeyCancel(m) {
    if (typeof m.token === "string" && /^[A-Za-z0-9]{8,64}$/.test(m.token)) bridge("passkeyCancel", { token: m.token }).catch(() => {});
    return { ok: true };
  },

  async fill(m, f) {
    const login = offeredLogin(f, m.login);
    needsConfirm(f, m);
    const r = await bridge("fill", { origin: f.origin, login: login.id }, true);
    tabState(f.tabId).picked = { host: f.host, login: login.id, at: Date.now() };
    return { ok: true, username: str(r.username, 512) || "", password: str(r.password, 4096) || "" };
  },

  // The first step of a two-step sign-in: the user name only, no secret.
  async picked(m, f) {
    const login = offeredLogin(f, m.login);
    needsConfirm(f, m);
    const t = tabState(f.tabId);
    t.picked = { host: f.host, login: login.id, at: Date.now() };
    t.seen = { host: f.host, username: login.username, at: Date.now() };
    return { ok: true, username: login.username };
  },

  async generate(m, f) {
    const params = {};
    if (Number.isInteger(m.maxLength) && m.maxLength >= 4 && m.maxLength <= 128) params.maxLength = m.maxLength;
    const r = await bridge("generate", params);
    if (typeof r.password !== "string" || !r.password) throw new BridgeError("failed");
    const t = tabState(f.tabId);
    t.generated.unshift({ origin: f.origin, host: f.host, password: r.password, at: Date.now() });
    t.generated.length = Math.min(t.generated.length, 5);
    return { ok: true, password: r.password, look };
  },

  async candidate(m, f) {
    const c = candidateOf(m, f);
    if (c) tabState(f.tabId).candidates.set(f.frameId, c);
    return { ok: true };
  },

  async submitted(m, f) {
    const c = candidateOf(m, f);
    if (c) {
      tabState(f.tabId).candidates.delete(f.frameId);
      promote(c);
    }
    return { ok: true };
  },

  async seen(m, f) {
    const username = str(m.username, 512);
    if (username) tabState(f.tabId).seen = { host: f.host, username: username.trim(), at: Date.now() };
    return { ok: true };
  },

  async pendingSave(m, f) {
    const p = tabs.has(f.tabId) ? tabs.get(f.tabId).pending : null;
    // Shown where the sign-in happened and on the page it led to; after that
    // only from the toolbar button.
    if (f.frameId !== 0 || !p || p.shows >= 2) return { ok: true };
    p.shows++;
    return { ok: true, save: panelData(p) };
  },

  async saveAnswer(m, f) {
    const t = tabs.get(f.tabId);
    const p = t && t.pending;
    if (f.frameId !== 0 || !p || m.token !== p.token || !["save", "never", "notNow"].includes(m.answer)) throw new BridgeError("stale");
    const { origin, username, password, update } = p;
    t.answered = { origin, username, at: Date.now() };
    clearPending(f.tabId, p);
    if (m.answer === "save") await bridge(update ? "update" : "save", { origin, username, password }, true);
    else if (m.answer === "never") await bridge("neverSave", { origin });
    return { ok: true };
  },

  async unlock() {
    const r = await bridge("unlock", {}, true);
    return { ok: true, allowed: r.allowed === true };
  },

  async openPasswords() {
    await bridge("openPasswords");
    return { ok: true };
  },

  async theme() {
    return { ok: true, look };
  }
};

api.runtime.onMessage.addListener((m, sender, sendResponse) => {
  if (!m || typeof m !== "object" || typeof m.type !== "string" || !Object.prototype.hasOwnProperty.call(handlers, m.type)) return undefined;
  const f = frameOf(sender);
  if (!f) return answer(Promise.resolve({ ok: false, error: "notHere" }), sendResponse);
  return answer(handlers[m.type](m, f).catch((e) => ({ ok: false, error: e && e.code ? e.code : "failed" })), sendResponse);
});

// ---- navigation: a typed password followed by leaving the page is a sign-in ------------------------------
function navigated(d, newDocument) {
  const t = tabs.get(d.tabId);
  if (!t) return;
  if (d.frameId === 0) {
    for (const c of t.candidates.values()) promote(c);
    t.candidates.clear();
    if (newDocument) {
      t.offered.clear();
      t.passkeys.clear();
    }
  } else {
    const c = t.candidates.get(d.frameId);
    if (c) promote(c);
    t.candidates.delete(d.frameId);
    if (newDocument) {
      t.offered.delete(d.frameId);
      t.passkeys.delete(d.frameId);
    }
  }
}
api.webNavigation.onCommitted.addListener((d) => {
  if (d.transitionType === "reload") {
    const t = tabs.get(d.tabId);
    if (t) t.candidates.delete(d.frameId);
    return;
  }
  navigated(d, true);
});
api.webNavigation.onHistoryStateUpdated.addListener((d) => navigated(d, false));
api.tabs.onRemoved.addListener((id) => {
  clearPending(id);
  tabs.delete(id);
});

// ---- signing in to a VPN on its own web page ---------------------------------------------------------------
// A company's VPN often signs people in on a web page (its own, Google's, Microsoft's). Ferrix opens it here,
// in the person's browser, through an address on this computer: http://127.0.0.1:PORT/ferrix-vpn/TOKEN. The
// token is all that's taken from it. Ferrix's security service says whether such a sign-in is waiting, on which
// site (the VPN's own) and which of its cookies or headers finish it; only those are looked at, only in that
// tab, and they go nowhere but back to that service. Google's or Microsoft's own pages are never looked at.
const VPN_ADDRESS = /^http:\/\/127\.0\.0\.1:\d{1,5}\/ferrix-vpn\/([0-9a-f]{32})$/;
const VPN_MS = 15 * 60 * 1000;       // a sign-in page is waited on this long
const signIns = new Map();           // tab id → {token, watch (null until it's known), headers, at, said}
let signInsHeard = false;

function wanted(name, patterns) {
  name = name.toLowerCase();
  return Array.isArray(patterns) && patterns.some((p) => {
    p = String(p).toLowerCase();
    return p.endsWith("*") ? name.startsWith(p.slice(0, -1)) : name === p;
  });
}

function ofGateway(s, address) {
  const u = parseUrl(address);
  return !!u && !!s.watch && u.protocol === "https:" && u.hostname.toLowerCase() === s.watch.host;
}

// (heard once the browser has kept the page's cookies: the answer to a redirect, or the page's first bytes)
function signInHeaders(d) {
  const s = signIns.get(d.tabId);
  if (!s || d.type !== "main_frame") return;
  // (what to look for may still be on its way: then kept until it's known, or forgotten)
  s.headers.push({ url: d.url, list: (d.responseHeaders || []).map((h) => [String(h.name).toLowerCase(), String(h.value || "")]) });
  if (s.headers.length > 12) s.headers.shift();
  if (s.watch) lookAtSignIn(d.tabId, d.url, false);
}

function signInsChanged() {
  for (const [id, s] of signIns) if (Date.now() - s.at > VPN_MS) signIns.delete(id);
  const want = signIns.size > 0;
  if (want === signInsHeard) return;
  signInsHeard = want;
  for (const heard of [api.webRequest.onBeforeRedirect, api.webRequest.onResponseStarted]) {
    if (want) heard.addListener(signInHeaders, { urls: ["https://*/*"], types: ["main_frame"] }, ["responseHeaders"]);
    else heard.removeListener(signInHeaders);
  }
}

/** The browser's cookie jar this tab uses (a private window, or one of Firefox's containers, has its own). */
async function jarOf(tabId) {
  try {
    const tab = await api.tabs.get(tabId);
    if (tab && tab.cookieStoreId) return tab.cookieStoreId;
    for (const jar of await api.cookies.getAllCookieStores()) if (jar.tabIds.includes(tabId)) return jar.id;
  } catch (e) { /* the usual one */ }
  return undefined;
}

/** Only the words the VPN named, from its page's own comments (GlobalProtect says them there too). */
function signInWords(names) {
  const page = document.documentElement ? document.documentElement.outerHTML.slice(0, 200000) : "";
  return names.map((n) => (page.match(new RegExp("<" + n + ">[^<]{1,8192}</" + n + ">")) || [""])[0]).join("");
}

/** The VPN's cookies this tab's browser holds now: {name: value}. */
async function cookiesOf(tabId, address, names) {
  const storeId = await jarOf(tabId), got = {};
  const list = await call(() => api.cookies.getAll(storeId ? { url: address, storeId } : { url: address })).catch(() => []);
  for (const c of list) if (wanted(c.name, names)) got[c.name] = c.value;
  return got;
}

async function lookAtSignIn(tabId, address, loaded) {
  const s = signIns.get(tabId);
  if (!s || !ofGateway(s, address)) return;
  // (old: the cookies that were there before this sign-in and haven't changed; the VPN knows whether they still count)
  const found = { url: address, cookies: {}, headers: {}, page: "", loaded, old: [] };
  for (const h of s.headers) if (ofGateway(s, h.url)) for (const [n, v] of h.list) if (wanted(n, s.watch.headers)) found.headers[n] = v;
  s.headers = s.headers.filter((h) => h.url === address);
  if ((s.watch.cookies || []).length) {
    found.cookies = await cookiesOf(tabId, address, s.watch.cookies);
    found.old = Object.keys(found.cookies).filter((n) => s.before[n] === found.cookies[n]);
  }
  const names = (s.watch.headers || []).filter((n) => /^[a-z-]{1,64}$/.test(n));
  if (loaded && names.length) {
    const read = globalThis.browser
      ? call(() => api.tabs.executeScript(tabId, { code: `(${signInWords})(${JSON.stringify(names)})`, runAt: "document_end" }))
      : call(() => api.scripting.executeScript({ target: { tabId }, func: signInWords, args: [names] })).then((r) => r.map((x) => x.result));
    found.page = String(((await read.catch(() => [])) || [])[0] || "").slice(0, 32768);
  }
  if (!Object.keys(found.cookies).length && !Object.keys(found.headers).length && !found.page) return;
  const said = JSON.stringify(found);
  if (said === s.said || signIns.get(tabId) !== s) return;
  s.said = said;
  bridge("vpnResult", { token: s.token, result: found }).catch(() => {});
}

api.webNavigation.onBeforeNavigate.addListener((d) => {
  const m = d.frameId === 0 && VPN_ADDRESS.exec(d.url);
  if (!m) return;
  // (the page on this computer loads itself again until Ferrix knows it's watched: one look is enough)
  const now = signIns.get(d.tabId);
  if (now && now.token === m[1]) return;
  const s = { token: m[1], watch: null, headers: [], at: Date.now(), said: "", before: {} };
  signIns.set(d.tabId, s);
  signInsChanged();
  bridge("vpnWatch", { token: s.token }).then(async (r) => {
    if (typeof r.host !== "string" || !r.host) throw new BridgeError("notFound");
    const watch = { host: r.host.toLowerCase(), cookies: r.cookies, headers: r.headers };
    if ((watch.cookies || []).length) s.before = await cookiesOf(d.tabId, `https://${watch.host}/`, watch.cookies);
    s.watch = watch;
    return api.tabs.get(d.tabId).then((tab) => { if (tab && tab.url) return lookAtSignIn(d.tabId, tab.url, true); });
  }).catch(() => {
    if (signIns.get(d.tabId) === s && !s.watch) signIns.delete(d.tabId);
    signInsChanged();
  });
});
api.webNavigation.onCompleted.addListener((d) => { if (d.frameId === 0 && signIns.has(d.tabId)) lookAtSignIn(d.tabId, d.url, true); });
api.tabs.onRemoved.addListener((id) => { if (signIns.delete(id)) signInsChanged(); });

// ---- the browsers' differences ----------------------------------------------------------------------------
/** A message listener's answer: Firefox takes the promise; Chrome-type browsers take it through sendResponse. */
function answer(promise, sendResponse) {
  if (globalThis.browser) return promise;
  promise.then(sendResponse, () => sendResponse({ ok: false, error: "failed" }));
  return true;
}

/** A browser call as a promise, also when it throws at once (Chrome does for arguments it won't take). */
function call(fn) {
  try { return Promise.resolve(fn()); } catch (e) { return Promise.reject(e); }
}

/** A canvas: a page's in Firefox's background page, an OffscreenCanvas in a service worker. */
function canvasOf(size) {
  if (typeof document !== "undefined") {
    const c = document.createElement("canvas");
    c.width = c.height = size;
    return c;
  }
  return new OffscreenCanvas(size, size);
}

// ---- a Firefox opened just this once (src/once) -------------------------------------------------------------
// Nothing is filled or saved there. What its window's chip says ("share-files.example asks for a password")
// comes from here: whether the page in front has a password field a person can see, looked at now and then.
const ONCE_LOOK = "!!(typeof FerrixForms !== 'undefined' && Array.from(document.querySelectorAll('input[type=password]')).some((e) => " +
  "{ const r = e.getBoundingClientRect(); return r.width >= 4 && r.height >= 4 && getComputedStyle(e).visibility === 'visible'; }))";
let onceTimer = null;
let onceSaid = "";
function watchOnce() {
  if (onceTimer) return;
  onceTimer = setInterval(async () => {
    try {
      const [tab] = await api.tabs.query({ active: true, lastFocusedWindow: true });
      const u = tab && tab.url ? new URL(tab.url) : null;
      if (!u || (u.protocol !== "https:" && u.protocol !== "http:")) return;
      const found = await api.tabs.executeScript(tab.id, { code: ONCE_LOOK, allFrames: true }).catch(() => []);
      const password = (found || []).some((x) => x === true);
      const said = u.origin + (password ? "|password" : "");
      if (said === onceSaid) return;
      await bridge("page", { origin: u.origin, password });
      onceSaid = said;
    } catch (e) { /* the next look may do better */ }
  }, 1500);
}

// ---- the toolbar button -----------------------------------------------------------------------------------
function drawIcon(size, pending) {
  const tk = FerrixLook.tokens(look);
  const canvas = canvasOf(size);
  const g = canvas.getContext("2d");
  if (pending) {
    // The key on the accent, as when the board's add-on button has a password to save.
    g.fillStyle = tk.mono ? "#000000" : tk.accent;
    const r = tk.ir ? size * 0.22 : 0;
    g.beginPath();
    g.roundRect ? g.roundRect(0, 0, size, size, r) : g.rect(0, 0, size, size);
    g.fill();
  }
  g.save();
  const inset = pending ? size * 0.1 : 0;
  const s = (size - 2 * inset) / 24;
  g.translate(inset, inset);
  g.scale(s, s);
  g.lineWidth = 2;
  g.lineCap = "round";
  g.lineJoin = "round";
  g.strokeStyle = pending ? "#FFFFFF" : tk.chromeText;
  g.stroke(new Path2D(KEY_PATH));
  g.restore();
  return g.getImageData(0, 0, size, size);
}

function setIcon(tabId, pending) {
  try {
    if (tabId === undefined) {
      call(() => action.setIcon({ imageData: { 16: drawIcon(16, false), 32: drawIcon(32, false) } })).catch(() => {});
    } else if (pending) {
      call(() => action.setIcon({ tabId, imageData: { 16: drawIcon(16, true), 32: drawIcon(32, true) } })).catch(() => {});
      call(() => action.setTitle({ tabId, title: "Ferrix Passwords: save this password?" })).catch(() => {});
    } else {
      // Back to the window's icon (which follows the theme); if this browser
      // won't clear a tab's icon, draw the plain one for the tab instead.
      call(() => action.setIcon({ tabId, imageData: null })).catch(() =>
        call(() => action.setIcon({ tabId, imageData: { 16: drawIcon(16, false), 32: drawIcon(32, false) } })).catch(() => {}));
      call(() => action.setTitle({ tabId, title: null })).catch(() =>
        call(() => action.setTitle({ tabId, title: "Ferrix Passwords" })).catch(() => {}));
    }
  } catch (e) { /* the tab is gone, or no canvas */ }
}

function setLook(l) {
  look = FerrixLook.clean(l);
  setIcon(undefined, false);
  for (const [id, t] of tabs) if (t.pending) setIcon(id, true);
}

action.onClicked.addListener((tab) => {
  const t = tabs.get(tab.id);
  if (t && t.pending) showSave(tab.id, t.pending);
  else bridge("openPasswords").catch(() => {});
});

// ---- start: the theme for the toolbar icon (this also starts the bridge) -------------------------------------
/** Also how a Chrome-type browser's extension asks again after the person turned the helper off. */
function hello() {
  return bridge("hello").then((r) => {
    helperIs("on");
    setLook(r.look);
    if (r.once === true) watchOnce();
  }, () => { if (helper !== "off") helperIs("lost"); });
}

setIcon(undefined, false);
hello();
