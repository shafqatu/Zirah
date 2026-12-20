// The background page's rules, in node, with a stand-in browser API and a
// stand-in bridge (no Firefox, no keyring):
//   node tests/background-test.mjs
// Checks that sites come from the sender (never the message), that only
// logins offered to a frame can be filled there, the http and cross-site
// confirmations, and the save flow (panel data without the password, the
// token, update, never, strong passwords kept at sign-up, navigation).
import { readFileSync } from "node:fs";
import { webcrypto } from "node:crypto";
import vm from "node:vm";

const dir = new URL("../extension/", import.meta.url);
let checks = 0, failures = 0;
function check(cond, what, detail) {
  checks++;
  if (!cond) { failures++; console.log("FAIL " + what + (detail !== undefined ? "\n     " + JSON.stringify(detail) : "")); }
}
const tick = () => new Promise((r) => setTimeout(r, 5));

// ---- the stand-in bridge --------------------------------------------------------------------------------
const bridgeLog = [];
const saved = { "https://fieldnote.example": [{ id: "alex1", username: "alex@example.com", password: "kXu4vb-qafpe7-nymcoS" }] };
const saveStates = {};   // "origin|user|password" → state
function bridgeAnswer(m) {
  bridgeLog.push(m);
  const host = m.origin ? new URL(m.origin).hostname.replace(/^www\./, "") : "";
  const site = host.endsWith("fieldnote.example") ? saved["https://fieldnote.example"] : [];
  switch (m.type) {
    case "hello": return { look: { theme: "Gel" } };
    case "logins": return { logins: site.map((l) => ({ id: l.id, username: l.username, title: "Fieldnote", site: "fieldnote.example", match: "exact", lastUsed: 0 })) };
    case "fill": { const l = site.find((x) => x.id === m.login); return l ? { username: l.username, password: l.password } : { ok: false, error: "notForSite" }; }
    case "checkSave": return { state: saveStates[`${m.origin}|${m.username}|${m.password}`] || "new", login: "alex1" };
    case "generate": return { password: "kofmuz-vyqwep-bin2Ta" };
    case "unlock": return { allowed: true };
    case "vpnWatch": return m.token === "a".repeat(32) ? { host: "vpn.example.com", cookies: ["acSaml*"], headers: ["prelogin-cookie"] } : { ok: false, error: "notFound" };
    case "passkeys": return host.endsWith("fieldnote.example") ? { passkeys: [{ id: "cred-1", username: "alex@example.com", title: "Fieldnote", lastUsed: 0 }, { id: "bad id!" }] } : { passkeys: [] };
    case "passkeyCreate": return { credential: { credentialId: "cred-2", clientDataJSON: "e30", attestationObject: "oA", authenticatorData: "AA", publicKey: "MA", alg: -7, privateKey: "never" } };
    case "passkeyGet": return m.challenge === "bad" ? { credential: { credentialId: "<script>", clientDataJSON: "e30", authenticatorData: "AA", signature: "MA" } }
                                                    : { credential: { credentialId: "cred-1", clientDataJSON: "e30", authenticatorData: "AA", signature: "MA", userHandle: "dQ" } };
    default: return {};
  }
}

// ---- the stand-in browser -------------------------------------------------------------------------------
const listeners = { message: [], committed: [], history: [], removed: [], clicked: [], before: [], completed: [], headers: [] };
let jar = [], pageHtml = "", tabUrl = "";
const tabMessages = [], icons = [];
let port = null, disconnectNext = false;
const browser = {
  runtime: {
    id: "passwords@ferrix",
    connectNative(name) {
      const onMsg = [], onDisc = [];
      port = {
        name,
        onMessage: { addListener: (f) => onMsg.push(f) },
        onDisconnect: { addListener: (f) => onDisc.push(f) },
        postMessage(m) {
          const copy = JSON.parse(JSON.stringify(m));
          if (disconnectNext) { disconnectNext = false; setTimeout(() => onDisc.forEach((f) => f(port)), 1); return; }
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
  tabs: { sendMessage: async (tabId, m, o) => { tabMessages.push({ tabId, m, frameId: o && o.frameId }); }, onRemoved: { addListener: (f) => listeners.removed.push(f) },
          get: async (id) => ({ id, url: tabUrl, cookieStoreId: "firefox-default" }), executeScript: async (id, o) => [vm.runInNewContext(o.code, { document: { documentElement: { outerHTML: pageHtml } }, RegExp })] },
  cookies: { getAll: async (q) => (jar.asked = q, jar.slice()), getAllCookieStores: async () => [] },
  webRequest: Object.fromEntries(["onBeforeRedirect", "onResponseStarted"].map((e) => [e, { addListener: (f) => { if (!listeners.headers.includes(f)) listeners.headers.push(f); }, removeListener: (f) => { listeners.headers = listeners.headers.filter((x) => x !== f); } }])),
  webNavigation: { onBeforeNavigate: { addListener: (f) => listeners.before.push(f) }, onCompleted: { addListener: (f) => listeners.completed.push(f) },
                   onCommitted: { addListener: (f) => listeners.committed.push(f) }, onHistoryStateUpdated: { addListener: (f) => listeners.history.push(f) } },
  browserAction: {
    setIcon: async (d) => { icons.push(d); }, setTitle: async () => {},
    onClicked: { addListener: (f) => listeners.clicked.push(f) }
  }
};
const canvas = () => ({ width: 0, height: 0, getContext: () => ({ beginPath() {}, roundRect() {}, rect() {}, fill() {}, save() {}, restore() {},
  translate() {}, scale() {}, stroke() {}, getImageData: (x, y, w, h) => ({ width: w, height: h }) }) });
const context = vm.createContext({ browser, document: { createElement: canvas }, Path2D: class {}, crypto: webcrypto, URL, setTimeout, clearTimeout, console });
for (const f of ["look.js", "background.js"]) vm.runInContext(readFileSync(new URL(f, dir), "utf8"), context, { filename: f });

function sender(url, { tab = 7, frameId = 0, top = url, id = "passwords@ferrix", active = true } = {}) {
  return { id, url, frameId, tab: { id: tab, url: top, active } };
}
async function ask(m, s) {
  const r = listeners.message[0](m, s);
  return r === undefined ? undefined : await r;
}
await tick();
await tick();

// ---- start ---------------------------------------------------------------------------------------------------
check(bridgeLog[0] && bridgeLog[0].type === "hello" && bridgeLog[0].v === 1, "hello at start", bridgeLog[0]);
check(icons.length >= 2, "the toolbar icon is drawn (and again with the theme)", icons.length);

// ---- sites come from the sender ---------------------------------------------------------------------------
const top = sender("https://www.fieldnote.example/sign-in?next=/");
bridgeLog.length = 0;
let r = await ask({ type: "logins", origin: "https://evil.example" }, top);
check(r.ok && r.logins.length === 1 && r.site === "fieldnote.example" && r.insecure === false && r.crossSite === null, "logins for the sender's site", r);
check(bridgeLog[0].origin === "https://www.fieldnote.example", "the bridge gets the frame's origin, not the message's", bridgeLog[0]);
check(r.look && r.look.theme === "Gel", "the theme comes with the list", r.look);

r = await ask({ type: "fill", login: "nope" }, top);
check(!r.ok && r.error === "notForSite", "a login that wasn't offered", r);
r = await ask({ type: "fill", login: "alex1" }, sender("https://www.fieldnote.example/", { frameId: 4 }));
check(!r.ok && r.error === "notForSite", "a login offered to another frame", r);
bridgeLog.length = 0;
r = await ask({ type: "fill", login: "alex1" }, top);
check(r.ok && r.password === "kXu4vb-qafpe7-nymcoS" && r.username === "alex@example.com", "fill an offered login", r);
check(bridgeLog[0].type === "fill" && bridgeLog[0].origin === "https://www.fieldnote.example", "fill asks for the frame's origin", bridgeLog[0]);
r = await ask({ type: "fill", login: "alex1" }, sender("https://evil.example/"));
check(!r.ok && r.error === "notForSite", "the same tab, now another site: nothing offered there", r);

// ---- http, frames, odd senders ----------------------------------------------------------------------------
const plain = sender("http://fieldnote.example/login", { tab: 8 });
r = await ask({ type: "logins" }, plain);
check(r.ok && r.insecure === true, "http is marked insecure", r);
r = await ask({ type: "fill", login: "alex1" }, plain);
check(!r.ok && r.error === "needsConfirm", "http: no fill without the person's yes", r);
r = await ask({ type: "fill", login: "alex1", confirmed: true }, plain);
check(r.ok && r.password, "http: fill after the yes", r);
r = await ask({ type: "logins" }, sender("http://localhost:8080/", { tab: 8 }));
check(r.ok && r.insecure === false, "http://localhost counts as secure", r);

const framed = sender("https://login.fieldnote.example/", { tab: 9, frameId: 3, top: "https://shop.example/checkout" });
bridgeLog.length = 0;
r = await ask({ type: "logins" }, framed);
check(r.ok && r.crossSite === "shop.example" && r.site === "login.fieldnote.example", "a sign-in frame inside another site", r);
check(bridgeLog[0].origin === "https://login.fieldnote.example", "a frame's logins are its own site's, never the page's", bridgeLog[0]);
r = await ask({ type: "fill", login: "alex1" }, framed);
check(!r.ok && r.error === "needsConfirm", "cross-site frame: ask first", r);
const sameSite = sender("https://accounts.fieldnote.example/", { tab: 9, frameId: 5, top: "https://www.fieldnote.example/" });
r = await ask({ type: "logins" }, sameSite);
check(r.ok && r.crossSite === null, "a frame of the same site needs no question", r);
const evilFrame = sender("https://ads.example/", { tab: 9, frameId: 6, top: "https://www.fieldnote.example/" });
r = await ask({ type: "logins" }, evilFrame);
check(r.ok && r.logins.length === 0, "an ad frame on fieldnote gets no fieldnote logins", r);

for (const [what, s] of [["about:blank", sender("about:blank")], ["data:", sender("data:text/html,x")], ["file:", sender("file:///etc/passwd")],
                         ["another add-on", sender("https://fieldnote.example/", { id: "evil@example" })],
                         ["no tab", { id: "passwords@ferrix", url: "https://fieldnote.example/", frameId: 0 }]]) {
  r = await ask({ type: "logins" }, s);
  check(r && !r.ok && r.error === "notHere", "refused: " + what, r);
}
check(listeners.message[0]({ type: "dumpAll" }, top) === undefined, "an unknown message gets no answer");
check(listeners.message[0](null, top) === undefined, "a non-object gets no answer");

// ---- saving ------------------------------------------------------------------------------------------------------
const signin = sender("https://fieldnote.example/sign-in", { tab: 11 });
tabMessages.length = 0;
bridgeLog.length = 0;
await ask({ type: "submitted", username: "alex@example.com", password: "typed-Pass-1", kind: "login" }, signin);
await tick();
check(bridgeLog.some((m) => m.type === "checkSave" && m.origin === "https://fieldnote.example" && m.password === "typed-Pass-1"), "a sign-in is checked", bridgeLog);
const shown = tabMessages.find((t) => t.m.type === "showSave");
check(shown && shown.tabId === 11 && shown.frameId === 0, "the save panel goes to the tab's top frame", tabMessages);
check(shown && !JSON.stringify(shown.m).includes("typed-Pass-1"), "the panel never gets the password", shown);
check(shown && shown.m.save.site === "fieldnote.example" && shown.m.save.username === "alex@example.com" && shown.m.save.update === false && /^[0-9a-f]{32}$/.test(shown.m.save.token), "panel data", shown && shown.m);
check(icons.some((i) => i.tabId === 11 && i.imageData), "the toolbar button shows a save is waiting");
r = await ask({ type: "pendingSave" }, sender("https://fieldnote.example/welcome", { tab: 11 }));
check(r.ok && r.save && r.save.token === shown.m.save.token, "the next page shows it again", r);
r = await ask({ type: "pendingSave" }, sender("https://fieldnote.example/account", { tab: 11 }));
check(r.ok && !r.save, "…but not on every page after", r);
r = await ask({ type: "saveAnswer", token: "0".repeat(32), answer: "save" }, signin);
check(!r.ok && r.error === "stale", "a wrong token does nothing", r);
r = await ask({ type: "saveAnswer", token: shown.m.save.token, answer: "save" }, sender("https://fieldnote.example/", { tab: 11, frameId: 2 }));
check(!r.ok, "only the top frame answers", r);
bridgeLog.length = 0;
r = await ask({ type: "saveAnswer", token: shown.m.save.token, answer: "save" }, signin);
check(r.ok && bridgeLog[0] && bridgeLog[0].type === "save" && bridgeLog[0].password === "typed-Pass-1" && bridgeLog[0].origin === "https://fieldnote.example", "Save saves", bridgeLog);
r = await ask({ type: "saveAnswer", token: shown.m.save.token, answer: "save" }, signin);
check(!r.ok && r.error === "stale", "an answer counts once", r);
tabMessages.length = 0;
await ask({ type: "submitted", username: "alex@example.com", password: "typed-Pass-1", kind: "login" }, signin);
await tick();
check(!tabMessages.some((t) => t.m.type === "showSave"), "the same sign-in isn't offered twice", tabMessages);

// same → marked used, no panel
saveStates["https://fieldnote.example|alex@example.com|kXu4vb-qafpe7-nymcoS"] = "same";
tabMessages.length = 0;
bridgeLog.length = 0;
await ask({ type: "submitted", username: "alex@example.com", password: "kXu4vb-qafpe7-nymcoS", kind: "login" }, sender("https://fieldnote.example/", { tab: 12 }));
await tick();
check(bridgeLog.some((m) => m.type === "markUsed" && m.login === "alex1") && !tabMessages.length, "a saved password typed in: marked used, nothing asked", bridgeLog);

// update → "Update password", answered with update
saveStates["https://fieldnote.example|alex@example.com|changed-Pass-2"] = "update";
tabMessages.length = 0;
await ask({ type: "submitted", username: "alex@example.com", password: "changed-Pass-2", kind: "login" }, sender("https://fieldnote.example/", { tab: 13 }));
await tick();
const upd = tabMessages.find((t) => t.m.type === "showSave");
check(upd && upd.m.save.update === true, "a changed password: Update password", upd);
bridgeLog.length = 0;
await ask({ type: "saveAnswer", token: upd.m.save.token, answer: "save" }, sender("https://fieldnote.example/", { tab: 13 }));
check(bridgeLog[0] && bridgeLog[0].type === "update", "Update password updates", bridgeLog);

// never
saveStates["https://forum.example|alex|f-Pass-3"] = "never";
tabMessages.length = 0;
await ask({ type: "submitted", username: "alex", password: "f-Pass-3", kind: "login" }, sender("https://forum.example/", { tab: 14 }));
await tick();
check(!tabMessages.length, "never for this site: nothing asked", tabMessages);
await ask({ type: "submitted", username: "bea", password: "f-Pass-4", kind: "login" }, sender("https://forum.example/", { tab: 14 }));
await tick();
const nv = tabMessages.find((t) => t.m.type === "showSave");
bridgeLog.length = 0;
await ask({ type: "saveAnswer", token: nv.m.save.token, answer: "never" }, sender("https://forum.example/", { tab: 14 }));
check(bridgeLog[0] && bridgeLog[0].type === "neverSave" && bridgeLog[0].origin === "https://forum.example", "Never for this site", bridgeLog);

// a strong password used at sign-up is kept without asking
const join = sender("https://fieldnote.example/join", { tab: 15 });
r = await ask({ type: "generate", maxLength: 64 }, join);
check(r.ok && r.password === "kofmuz-vyqwep-bin2Ta", "generate", r);
tabMessages.length = 0;
bridgeLog.length = 0;
await ask({ type: "submitted", username: "new@example.com", password: "kofmuz-vyqwep-bin2Ta", kind: "signup" }, join);
await tick();
check(bridgeLog.some((m) => m.type === "save" && m.username === "new@example.com") && !tabMessages.length, "the strong password is kept at sign-up, no panel", { bridgeLog, tabMessages });
r = await ask({ type: "generate", maxLength: 2 }, join);
check(r.ok && !("maxLength" in bridgeLog[bridgeLog.length - 1]), "an odd maxLength isn't passed on", bridgeLog[bridgeLog.length - 1]);

// navigation after typing is a sign-in; a reload isn't
const nav = sender("https://fieldnote.example/sign-in", { tab: 16 });
tabMessages.length = 0;
await ask({ type: "candidate", username: "alex@example.com", password: "nav-Pass-5", kind: "login" }, nav);
listeners.committed[0]({ tabId: 16, frameId: 0, transitionType: "reload" });
await tick();
check(!tabMessages.length, "a reload isn't a sign-in", tabMessages);
await ask({ type: "candidate", username: "alex@example.com", password: "nav-Pass-5", kind: "login" }, nav);
listeners.committed[0]({ tabId: 16, frameId: 0, transitionType: "link" });
await tick();
check(tabMessages.some((t) => t.m.type === "showSave" && t.tabId === 16), "leaving the page after typing: offered", tabMessages);
await ask({ type: "candidate", username: "x", password: "spa-Pass-6", kind: "login" }, sender("https://fieldnote.example/app", { tab: 17 }));
listeners.history[0]({ tabId: 17, frameId: 0 });
await tick();
check(tabMessages.some((t) => t.m.type === "showSave" && t.tabId === 17), "a single-page app's navigation counts too", tabMessages);
r = await ask({ type: "candidate", username: "x", password: "p".repeat(2000), kind: "login" }, nav);
check(r.ok, "an oversized candidate is ignored quietly", r);

// two steps: the user name from the first step
const step = sender("https://fieldnote.example/identifier", { tab: 18 });
await ask({ type: "logins" }, step);
r = await ask({ type: "picked", login: "alex1" }, step);
check(r.ok && r.username === "alex@example.com", "picked: the user name, no secret", r);
r = await ask({ type: "logins" }, sender("https://fieldnote.example/password", { tab: 18 }));
check(r.preferred === "alex1", "the next step lists the picked login first", r);
bridgeLog.length = 0;
await ask({ type: "submitted", username: "", password: "step-Pass-7", kind: "login" }, sender("https://fieldnote.example/password", { tab: 18 }));
await tick();
check(bridgeLog.some((m) => m.type === "checkSave" && m.username === "alex@example.com"), "a password-only step uses the first step's user name", bridgeLog);
await ask({ type: "seen", username: "typed@example.com" }, sender("https://fieldnote.example/identifier", { tab: 19 }));
bridgeLog.length = 0;
await ask({ type: "submitted", username: "", password: "step-Pass-8", kind: "login" }, sender("https://fieldnote.example/password", { tab: 19 }));
await tick();
check(bridgeLog.some((m) => m.type === "checkSave" && m.username === "typed@example.com"), "…or the one typed there", bridgeLog);

// the toolbar button brings the panel back
tabMessages.length = 0;
listeners.clicked[0]({ id: 16 });
check(tabMessages.some((t) => t.m.type === "showSave" && t.tabId === 16), "the toolbar button shows a waiting save again", tabMessages);

// closing a tab forgets it
listeners.removed[0](16);
r = await ask({ type: "pendingSave" }, sender("https://fieldnote.example/", { tab: 16 }));
check(r.ok && !r.save, "a closed tab's save is forgotten", r);

// the theme follows the bridge
const before = icons.length;
port.push({ v: 1, event: "theme", look: { theme: "Mono" } });
r = await ask({ type: "theme" }, top);
check(r.look.theme === "Mono" && icons.length > before, "a theme event restyles", r.look);
port.push({ v: 1, event: "theme", look: { theme: "<b>", accent: "url(x)" } });
r = await ask({ type: "theme" }, top);
check(r.look.theme === "Frosted" && r.look.accent === "", "odd theme values are dropped", r.look);

// ---- passkeys --------------------------------------------------------------------------------------------
const pkTop = sender("https://fieldnote.example/account/security", { tab: 20 });
const NEW = { rpId: "fieldnote.example", rpName: "Fieldnote Roastery", userId: "YWxleA", userName: "alex@example.com", challenge: "Y2hhbGxlbmdl", algs: [-7], token: "abcdefgh1234" };
bridgeLog.length = 0;
r = await ask({ type: "passkeyCreate", origin: "https://evil.example", request: { ...NEW, origin: "https://evil.example" } }, pkTop);
check(r.ok && r.credential.credentialId === "cred-2" && r.credential.alg === -7, "passkey: created", r);
check(!("privateKey" in r.credential), "passkey: only the known fields reach the page", r.credential);
const sent = bridgeLog.find((m) => m.type === "passkeyCreate");
check(sent && sent.origin === "https://fieldnote.example" && !sent.crossOrigin && sent.rpId === "fieldnote.example" && sent.token === "abcdefgh1234",
      "passkey: the bridge gets Firefox's origin for the frame, never the page's", sent);
r = await ask({ type: "passkeyCreate", request: NEW }, sender("https://fieldnote.example/", { tab: 21, active: false }));
check(!r.ok && r.error === "notFocused", "passkey: a tab in the background can't put up a sheet", r);
r = await ask({ type: "passkeyCreate", request: NEW }, sender("http://fieldnote.example/", { tab: 21 }));
check(!r.ok && r.error === "notHere", "passkey: http goes to Firefox's own code", r);
r = await ask({ type: "passkeyGet", request: { challenge: "Y2hhbGxlbmdl" } }, sender("https://login.other.example/", { tab: 20, frameId: 3, top: "https://fieldnote.example/" }));
check(!r.ok && r.error === "notHere", "passkey: a frame from another site goes to Firefox's own code", r);
bridgeLog.length = 0;
r = await ask({ type: "passkeyGet", request: { challenge: "Y2hhbGxlbmdl", mediation: "modal" } },
              sender("https://login.fieldnote.example/", { tab: 20, frameId: 3, top: "https://fieldnote.example/" }));
const sentGet = bridgeLog.find((m) => m.type === "passkeyGet");
check(r.ok && sentGet && sentGet.crossOrigin === true && sentGet.topOrigin === "https://fieldnote.example" && sentGet.origin === "https://login.fieldnote.example",
      "passkey: a frame of the same site says it is in another origin's page", sentGet);
r = await ask({ type: "passkeyCreate", request: { ...NEW, challenge: "not base64url!" } }, pkTop);
check(!r.ok && r.error === "badRequest", "passkey: a malformed challenge", r);
r = await ask({ type: "passkeyGet", request: { challenge: "bad" } }, pkTop);
check(!r.ok && r.error === "failed", "passkey: an answer that isn't base64url never reaches the page", r);
// A pick from the fill list: only one this frame was shown, lately
r = await ask({ type: "passkeyGet", request: { challenge: "Y2hhbGxlbmdl", mediation: "conditional", picked: "cred-1" } }, pkTop);
check(!r.ok && r.error === "notForSite", "passkey: a pick nobody was shown", r);
r = await ask({ type: "logins", passkeys: true, rpId: "fieldnote.example" }, pkTop);
check(r.ok && r.passkeys.length === 1 && r.passkeys[0].id === "cred-1", "passkey: the fill list gets the site's passkeys (checked)", r.passkeys);
r = await ask({ type: "passkeyGet", request: { challenge: "Y2hhbGxlbmdl", mediation: "conditional", picked: "cred-1" } },
              sender("https://fieldnote.example/", { tab: 20, frameId: 5 }));
check(!r.ok && r.error === "notForSite", "passkey: a pick offered to another frame", r);
r = await ask({ type: "passkeyGet", request: { challenge: "Y2hhbGxlbmdl", mediation: "conditional", picked: "cred-1" } },
              sender("https://fieldnote.example/", { tab: 20, active: false }));
check(r.ok && r.credential.userHandle === "dQ", "passkey: the offered pick signs (a click, so no focus check)", r);
r = await ask({ type: "logins" }, pkTop);
check(r.ok && r.passkeys.length === 0, "passkey: no passkeys without a request waiting in the page", r.passkeys);
listeners.committed.forEach((f) => f({ tabId: 20, frameId: 0, transitionType: "link" }));
r = await ask({ type: "passkeyGet", request: { challenge: "Y2hhbGxlbmdl", mediation: "conditional", picked: "cred-1" } }, pkTop);
check(!r.ok && r.error === "notForSite", "passkey: a new page forgets what was offered", r);
bridgeLog.length = 0;
r = await ask({ type: "passkeyCancel", token: "abcdefgh1234" }, pkTop);
await tick();
check(r.ok && bridgeLog.some((m) => m.type === "passkeyCancel" && m.token === "abcdefgh1234"), "passkey: cancel goes to the keyring", bridgeLog);

// signing in to a VPN on its own web page
{
  const start = (tabId, url, frameId = 0) => listeners.before.forEach((f) => f({ tabId, frameId, url }));
  const done = (tabId, url) => { tabUrl = url; listeners.completed.forEach((f) => f({ tabId, frameId: 0, url })); };
  const results = () => bridgeLog.filter((m) => m.type === "vpnResult");
  bridgeLog.length = 0;
  check(listeners.headers.length === 0, "vpn: no page's headers are looked at without a sign-in");
  start(30, "http://127.0.0.1:4000/ferrix-vpn/" + "b".repeat(32));
  await tick(); await tick();
  check(listeners.headers.length === 0 && bridgeLog.length === 1, "vpn: a sign-in nobody is waiting for watches nothing", bridgeLog);
  bridgeLog.length = 0;
  start(30, "http://127.0.0.1:4000/ferrix-vpn/" + "a".repeat(32), 3);
  start(30, "https://evil.example/ferrix-vpn/" + "a".repeat(32));
  await tick();
  check(bridgeLog.length === 0, "vpn: only the tab's own address on this computer counts", bridgeLog);
  tabUrl = "http://127.0.0.1:4000/";
  jar = [{ name: "acSamlv2Token", value: "LEFT" }];
  start(30, "http://127.0.0.1:4000/ferrix-vpn/" + "a".repeat(32));
  await tick(); await tick(); await tick();
  start(30, "http://127.0.0.1:4000/ferrix-vpn/" + "a".repeat(32));
  await tick();
  check(bridgeLog.filter((m) => m.type === "vpnWatch").length === 1, "vpn: its page loading itself again asks nothing twice", bridgeLog);
  check(listeners.headers.length === 1, "vpn: a waiting sign-in is watched");
  jar = [{ name: "SID", value: "google" }, { name: "acSamlv2Token", value: "wrong site" }];
  listeners.headers.forEach((f) => f({ tabId: 30, type: "main_frame", url: "https://accounts.google.com/x", responseHeaders: [{ name: "prelogin-cookie", value: "no" }] }));
  done(30, "https://accounts.google.com/x");
  done(31, "https://vpn.example.com/done");
  await tick();
  check(results().length === 0, "vpn: the company's identity pages and other tabs aren't looked at", results());
  jar = [{ name: "acSamlv2Token", value: "LEFT" }];
  done(30, "https://vpn.example.com/first");
  await tick(); await tick();
  check(results().length === 1 && results()[0].result.old.join() === "acSamlv2Token" && results()[0].result.loaded === true, "vpn: an earlier sign-in's cookie is said to be old", results());
  bridgeLog.length = 0;
  jar = [{ name: "webvpnlogin", value: "1" }, { name: "acSamlv2Token", value: "TOKEN" }];
  done(30, "https://vpn.example.com/+CSCOE+/saml_ac_login.html");
  await tick();
  check(results().length === 1 && results()[0].token === "a".repeat(32) && results()[0].result.cookies.acSamlv2Token === "TOKEN" && !("webvpnlogin" in results()[0].result.cookies),
        "vpn: only the cookie that finishes it goes back", results());
  check(results()[0].result.old.length === 0, "vpn: and it's new");
  check(jar.asked.storeId === "firefox-default" && jar.asked.url.startsWith("https://vpn.example.com/"), "vpn: from this tab's own cookies", jar.asked);
  done(30, "https://vpn.example.com/+CSCOE+/saml_ac_login.html");
  await tick();
  check(results().length === 1, "vpn: the same answer isn't said twice");
  jar = [];
  listeners.headers.forEach((f) => f({ tabId: 30, type: "main_frame", url: "https://vpn.example.com/acs", responseHeaders: [{ name: "Prelogin-Cookie", value: "PC" }, { name: "Server", value: "x" }] }));
  await tick();
  check(results().length === 2 && JSON.stringify(results()[1].result.headers) === '{"prelogin-cookie":"PC"}', "vpn: GlobalProtect's header", results()[1]);
  pageHtml = "<html><!-- <prelogin-cookie>IN-PAGE</prelogin-cookie> --><p>secret words</p></html>";
  done(30, "https://vpn.example.com/acs2");
  await tick();
  check(results().length === 3 && results()[2].result.page === "<prelogin-cookie>IN-PAGE</prelogin-cookie>", "vpn: and its comment, nothing else of the page", results()[2]);
  listeners.removed.forEach((f) => f(30));
  check(listeners.headers.length === 0, "vpn: closing the tab ends the watching");
}

// the bridge going away
disconnectNext = true;
r = await ask({ type: "logins" }, top);
check(!r.ok && r.error === "unavailable", "the bridge gone: unavailable, nothing hangs", r);

// a Firefox opened just this once: the page in front is looked at, and said once per change
{
  const said = [], looks = [];
  let url = "https://share-files.example/login?x=1", field = true;
  const none = { addListener() {} };
  const onceBrowser = {
    runtime: { id: "passwords@ferrix", onMessage: none, connectNative() {
      const onMsg = [];
      return { onMessage: { addListener: (f) => onMsg.push(f) }, onDisconnect: none, postMessage(m) {
        said.push(m);
        setTimeout(() => onMsg.forEach((f) => f({ v: 1, id: m.id, ok: true, ...(m.type === "hello" ? { once: true, look: { theme: "Gel" } } : {}) })), 0);
      } };
    } },
    tabs: { onRemoved: none, sendMessage: async () => {}, query: async () => [{ id: 1, url }], executeScript: async (id, o) => { looks.push(o); return [false, field]; } },
    webNavigation: { onBeforeNavigate: none, onCompleted: none, onCommitted: none, onHistoryStateUpdated: none },
    browserAction: { setIcon: async () => {}, setTitle: async () => {}, onClicked: none }
  };
  let look = null;
  const c2 = vm.createContext({ browser: onceBrowser, document: { createElement: canvas }, Path2D: class {}, crypto: webcrypto, URL, setTimeout, clearTimeout, setInterval: (f) => { look = f; return 1; }, console });
  for (const f of ["look.js", "background.js"]) vm.runInContext(readFileSync(new URL(f, dir), "utf8"), c2, { filename: f });
  await tick(); await tick();
  check(typeof look === "function", "once: the page in front is watched");
  const pages = () => said.filter((m) => m.type === "page").map((m) => `${m.origin} ${m.password}`);
  await look(); await look();
  check(pages().join() === "https://share-files.example true", "once: a password field is said, once", pages());
  field = false; await look();
  url = "about:blank"; await look();
  check(pages().length === 2 && pages()[1] === "https://share-files.example false", "once: and when it's gone", pages());
  check(looks.length && looks.every((o) => o.allFrames === true), "once: frames are looked at too");
}

console.log(`${checks} checks, ${failures} failed`);
process.exit(failures ? 1 : 0);
