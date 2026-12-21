// The two extensions as Chrome-type browsers run them (an MV3 service
// worker: chrome.* only, no `browser`, no page to draw in, answers through
// sendResponse), in node, with a stand-in chrome API and a stand-in bridge:
//   node src/browser-helpers/tests/chrome-extensions-test.mjs
// Checks what differs from Firefox: start-up, the pages' scripts registered
// only while the helper is on (the passkeys one in the page's world), the
// browser's own password saving off while it's on, "turned off for this
// browser" (zirah-browser-host's {"event":"off"}), asking again a minute
// later, sendResponse answers, the toolbar button drawn without a page and
// set without the arguments Chrome refuses, and a Downloads hand-over with
// scripting.executeScript and the browser named in the panel.
// Firefox's own tests (passwords-firefox/tests, downloads-firefox/tests)
// cover the shared rules.
import { readFileSync } from "node:fs";
import { webcrypto } from "node:crypto";
import vm from "node:vm";

const passwordsDir = new URL("../../passwords-firefox/extension/", import.meta.url);
const downloadsDir = new URL("../../downloads-firefox/extension/", import.meta.url);
let checks = 0, failures = 0;
function check(cond, what, detail) {
  checks++;
  if (!cond) { failures++; console.log("FAIL " + what + (detail !== undefined ? "\n     " + JSON.stringify(detail) : "")); }
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const MB = 1000 * 1000;

/** A stand-in Chrome for one extension. `answer(m)` is the bridge; returning "off" plays zirah-browser-host's switch. */
function makeChrome({ id, manifest, answer, brands = ["Google Chrome", "Chromium"] }) {
  const log = { bridge: [], connects: 0, registered: [], saving: [], alarms: [], action: [], tabMessages: [], executed: [], cancelled: [], erased: [], icons: [] };
  const on = { message: [], alarm: [], committed: [], history: [], removed: [], clicked: [], created: [], changed: [] };
  let registered = [];
  let alarm = null;
  let offset = 0;
  const lastError = { value: undefined };
  const ports = [];
  const chrome = {
    runtime: {
      id,
      getManifest: () => manifest,
      get lastError() { return lastError.value; },
      connectNative(name) {
        log.connects++;
        const onMsg = [], onDisc = [];
        let open = true;
        const port = {
          name,
          onMessage: { addListener: (f) => onMsg.push(f) },
          onDisconnect: { addListener: (f) => onDisc.push(f) },
          postMessage(m) {
            if (!open) throw new Error("Attempting to use a disconnected port object");
            const copy = JSON.parse(JSON.stringify(m));
            log.bridge.push(copy);
            setTimeout(() => {
              const a = answer(copy);
              if (a === "off") {
                // zirah-browser-host: one message, then the host exits
                onMsg.forEach((f) => f({ v: 1, event: "off" }));
                open = false;
                lastError.value = { message: "Native host has exited." };
                onDisc.forEach((f) => f(port));
                lastError.value = undefined;
                return;
              }
              onMsg.forEach((f) => f(a.ok === false ? { v: 1, id: copy.id, ...a } : { v: 1, id: copy.id, ok: true, ...a }));
            }, 1);
          },
          disconnect() { open = false; }
        };
        // zirah-browser-helpers disable: the bridge is stopped from outside
        ports.push(() => {
          if (!open) return;
          open = false;
          lastError.value = { message: "Native host has exited." };
          onDisc.forEach((f) => f(port));
          lastError.value = undefined;
        });
        return port;
      },
      onMessage: { addListener: (f) => on.message.push(f) }
    },
    scripting: {
      async getRegisteredContentScripts() { return registered.map((s) => ({ ...s })); },
      async registerContentScripts(list) { registered = registered.concat(list); log.registered.push(list.map((s) => s.id)); },
      async unregisterContentScripts() { registered = []; log.registered.push([]); },
      async executeScript(details) { log.executed.push(details); return answer({ type: "@executeScript", details }); }
    },
    privacy: { services: { passwordSavingEnabled: {
      async set(d) { log.saving.push(d.value); },
      async clear() { log.saving.push("cleared"); }
    } } },
    alarms: {
      async create(name, info) { alarm = { name, ...info }; log.alarms.push("create"); },
      async get(name) { return alarm && alarm.name === name ? { ...alarm } : undefined; },
      async clear() { const had = !!alarm; alarm = null; log.alarms.push("clear"); return had; },
      onAlarm: { addListener: (f) => on.alarm.push(f) }
    },
    action: {
      // As Chrome: arguments it won't take throw at once, not in the promise
      setIcon(d) {
        if (d.imageData === null) throw new TypeError("Error in invocation of action.setIcon");
        log.icons.push(d);
        return Promise.resolve();
      },
      setTitle(d) {
        if (typeof d.title !== "string") throw new TypeError("Error in invocation of action.setTitle");
        log.action.push("title:" + d.title + (d.tabId !== undefined ? "@" + d.tabId : ""));
        return Promise.resolve();
      },
      async enable() { log.action.push("enable"); },
      async disable() { log.action.push("disable"); },
      onClicked: { addListener: (f) => on.clicked.push(f) }
    },
    tabs: {
      async sendMessage(tabId, m, o) { log.tabMessages.push({ tabId, m, frameId: o && o.frameId }); },
      async query(q) { return answer({ type: "@tabs", q }); },
      onRemoved: { addListener: (f) => on.removed.push(f) }
      // no executeScript: MV3
    },
    webNavigation: { onCommitted: { addListener: (f) => on.committed.push(f) }, onHistoryStateUpdated: { addListener: (f) => on.history.push(f) } },
    downloads: {
      onCreated: { addListener: (f) => on.created.push(f) },
      onChanged: { addListener: (f) => on.changed.push(f) },
      async search(q) { return answer({ type: "@search", q }); },
      async cancel(i) { log.cancelled.push(i); },
      async erase(q) { log.erased.push(q.id); },
      async download() { return 999; }
    },
    cookies: { async getAll(q) { if ("firstPartyDomain" in q) throw new TypeError("no such property"); return answer({ type: "@cookies", q }); } }
  };
  class OffscreenCanvas {
    constructor(w, h) { this.width = w; this.height = h; }
    getContext() {
      return { beginPath() {}, roundRect() {}, rect() {}, fill() {}, save() {}, restore() {}, translate() {}, scale() {}, stroke() {},
               getImageData: (x, y, w, h) => ({ width: w, height: h }) };
    }
  }
  class FakeDate extends Date {
    static now() { return Date.now() + offset; }
  }
  const context = vm.createContext({
    chrome, OffscreenCanvas, Path2D: class {}, crypto: webcrypto, URL, TextEncoder, setTimeout, clearTimeout, console, Date: FakeDate,
    navigator: { userAgent: "Mozilla/5.0 (X11; Linux aarch64) Chrome/159.0.0.0 Safari/537.36", userAgentData: { brands: brands.map((brand) => ({ brand, version: "159" })) } }
  });
  context.globalThis = context;
  context.self = context;
  return {
    chrome, log, on, context,
    get registered() { return registered; },
    get alarm() { return alarm; },
    stopBridges() { ports.splice(0).forEach((stop) => stop()); },
    tick() { on.alarm.forEach((f) => f({ name: "zirah-helper" })); },
    later(ms) { offset += ms; },
    load(dir, file) {
      context.importScripts = (...files) => {
        for (const f of files) {
          const at = f === "look.js" && dir === downloadsDir ? new URL("look.js", passwordsDir) : new URL(f, dir);
          vm.runInContext(readFileSync(at, "utf8"), context, { filename: f });
        }
      };
      vm.runInContext(readFileSync(new URL(file, dir), "utf8"), context, { filename: file });
    },
    /** A message from a content script, answered as Chrome does it (true, then sendResponse). */
    ask(m, sender) {
      return new Promise((resolve) => {
        let answered = false;
        const r = on.message[0](m, sender, (x) => { answered = true; resolve(x); });
        if (r !== true && !answered) resolve({ returned: r });
      });
    }
  };
}

function sender(url, { tab = 7, frameId = 0, top = url, id = "kpasswordsextensionidaaaaaaaaaaa", active = true } = {}) {
  return { id, url, frameId, tab: { id: tab, url: top, active } };
}

// =============================================================================================================
// Zirah Passwords
// =============================================================================================================
{
  const manifest = JSON.parse(readFileSync(new URL("manifest.chrome.json", passwordsDir), "utf8"));
  check(manifest.manifest_version === 3 && manifest.background.service_worker === "chrome-background.js", "Passwords: an MV3 service worker", manifest.background);
  check(!manifest.content_scripts, "Passwords: no content scripts in the manifest (registered while on)");
  check(["nativeMessaging", "webNavigation", "scripting", "privacy", "alarms"].every((p) => manifest.permissions.includes(p)), "Passwords: its permissions", manifest.permissions);
  const firefox = JSON.parse(readFileSync(new URL("manifest.json", passwordsDir), "utf8"));
  check(manifest.version.startsWith(firefox.version + "."), "Passwords: Chrome's version follows Firefox's", [manifest.version, firefox.version]);

  let mode = "on";
  const saved = [{ id: "alex1", username: "alex@example.com", password: "kXu4vb-qafpe7-nymcoS" }];
  const answer = (m) => {
    if (m.type === "hello") return mode === "off" ? "off" : { look: { theme: "Gel" } };
    if (mode === "off") return "off";
    switch (m.type) {
      case "logins": return { logins: saved.map((l) => ({ id: l.id, username: l.username, title: "Fieldnote", site: "fieldnote.example" })) };
      case "fill": return { username: saved[0].username, password: saved[0].password };
      default: return {};
    }
  };
  const id = "kpasswordsextensionidaaaaaaaaaaa";
  const c = makeChrome({ id, manifest, answer });
  c.load(passwordsDir, "chrome-background.js");
  await sleep(20);

  check(c.log.bridge[0] && c.log.bridge[0].type === "hello", "Passwords: hello at start", c.log.bridge[0]);
  check(c.registered.length === 3, "Passwords: the pages' scripts are registered once the bridge answers", c.registered.map((s) => s.id));
  const page = c.registered.find((s) => s.js.includes("passkeys-page.js"));
  check(page && page.world === "MAIN" && page.runAt === "document_start" && page.allFrames === true, "Passwords: passkeys-page.js in the page's own world, at the start", page);
  check(c.registered.every((s) => s.id.endsWith("-" + manifest.version)), "Passwords: script ids carry the version", c.registered.map((s) => s.id));
  const forms = c.registered.find((s) => s.js.includes("content.js"));
  check(forms && forms.js.join() === "look.js,forms.js,panels.js,content.js" && forms.runAt === "document_idle", "Passwords: the forms scripts as in Firefox's manifest", forms);
  check(c.log.saving.join() === "false", "Passwords: the browser's own password saving is off while it's on", c.log.saving);
  check(c.log.action.includes("enable"), "Passwords: the toolbar button is on", c.log.action);
  check(c.log.icons.length >= 1 && c.log.icons[0].imageData[16].width === 16, "Passwords: the toolbar icon is drawn without a page (OffscreenCanvas)", c.log.icons[0]);
  check(c.alarm && c.alarm.name === "zirah-helper" && c.alarm.periodInMinutes === 1, "Passwords: a once-a-minute alarm", c.alarm);
  let connects = c.log.connects;
  const hellos = () => c.log.bridge.filter((m) => m.type === "hello").length;
  let said = hellos();
  c.tick();
  await sleep(10);
  check(c.log.connects === connects && hellos() === said, "Passwords: the alarm does nothing while a bridge is connected", [connects, c.log.connects, said, hellos()]);

  // Answers through sendResponse; the site still comes from the sender
  c.log.bridge.length = 0;
  let r = await c.ask({ type: "logins", origin: "https://evil.example" }, sender("https://www.fieldnote.example/sign-in"));
  check(r && r.ok && r.logins.length === 1 && r.site === "fieldnote.example", "Passwords: an answer through sendResponse", r);
  check(c.log.bridge[0] && c.log.bridge[0].origin === "https://www.fieldnote.example", "Passwords: the bridge gets the frame's origin", c.log.bridge[0]);
  r = await c.ask({ type: "fill", login: "alex1" }, sender("https://www.fieldnote.example/sign-in"));
  check(r && r.ok && r.password === "kXu4vb-qafpe7-nymcoS", "Passwords: fill", r);
  r = await c.ask({ type: "logins" }, sender("https://www.fieldnote.example/", { id: "anotherextensionaaaaaaaaaaaaaaaa" }));
  check(r && r.ok === false && r.error === "notHere", "Passwords: another extension's message", r);
  r = await c.ask({ type: "nothing" }, sender("https://www.fieldnote.example/"));
  check(r && r.returned === undefined, "Passwords: an unknown message isn't answered", r);

  // A password to save lights the button for the tab; clearing it again uses what Chrome takes
  c.log.action.length = 0;
  c.context.setIcon(7, true);
  c.context.setIcon(7, false);
  await sleep(5);
  check(c.log.action.includes("title:Zirah Passwords: save this password?@7") && c.log.action.includes("title:Zirah Passwords@7"),
        "Passwords: the tab's title set and put back without a null title", c.log.action);

  // Turned off for this browser: `disable` stops the bridge, and within a
  // minute, without any page asking, the alarm's hello hears "off" from
  // zirah-browser-host (which then hangs up)
  mode = "off";
  c.log.action.length = 0;
  c.stopBridges();
  await sleep(5);
  check(c.registered.length === 3, "Passwords: a stopped bridge alone changes nothing yet", c.registered.length);
  c.later(61 * 1000);
  c.tick();
  await sleep(20);
  check(c.registered.length === 0, "Passwords: off: the pages' scripts are taken off", c.registered);
  check(c.log.saving[c.log.saving.length - 1] === "cleared", "Passwords: off: the browser's own password saving is back", c.log.saving);
  check(c.alarm && c.alarm.periodInMinutes === 1, "Passwords: off: it asks again every minute", c.alarm);
  check(c.log.action.includes("disable") && c.log.action.includes("title:Zirah Passwords is turned off for this browser"), "Passwords: off: the button says so", c.log.action);
  connects = c.log.connects;
  r = await c.ask({ type: "logins" }, sender("https://www.fieldnote.example/"));
  check(r && r.ok === false && r.error === "unavailable", "Passwords: off: a page still open gets nothing", r);
  c.tick();
  await sleep(10);
  check(c.log.connects === connects, "Passwords: off: no new bridge within the minute", [connects, c.log.connects]);

  // Turned on again: the next minute's alarm finds the bridge
  mode = "on";
  c.later(61 * 1000);
  c.tick();
  await sleep(20);
  check(c.log.connects === connects + 1, "Passwords: on again: one new bridge", [connects, c.log.connects]);
  check(c.registered.length === 3, "Passwords: on again: the scripts are back", c.registered.map((s) => s.id));
  c.tick();
  await sleep(10);
  check(c.log.connects === connects + 1, "Passwords: on again: the alarm does nothing while connected", [connects, c.log.connects]);
  check(c.log.saving[c.log.saving.length - 1] === false, "Passwords: on again: the browser's own saving is off", c.log.saving);

  // A restart of the service worker (Chrome stops idle ones): registered scripts stay, nothing registered twice
  const before = c.log.registered.length;
  const again = makeChrome({ id, manifest, answer });
  // (as Chrome keeps them across a restart)
  for (const s of c.registered) await again.chrome.scripting.registerContentScripts([s]);
  again.log.registered.length = 0;
  again.load(passwordsDir, "chrome-background.js");
  await sleep(20);
  check(again.log.registered.length === 0 && again.registered.length === 3, "Passwords: a restarted worker keeps the registered scripts", again.log.registered);
  check(before === c.log.registered.length, "Passwords: (the first worker registered nothing more)");

  // An older version's scripts are replaced
  const old = makeChrome({ id, manifest, answer });
  await old.chrome.scripting.registerContentScripts([{ id: "forms-1.0.9", js: ["content.js"], matches: ["https://*/*"] }]);
  old.load(passwordsDir, "chrome-background.js");
  await sleep(20);
  check(old.registered.length === 3 && old.registered.every((s) => s.id.endsWith(manifest.version)), "Passwords: an older version's scripts are replaced", old.registered.map((s) => s.id));

  // Zirah's side missing (no host manifest): the browser says so, nothing changes, nothing registered
  const missing = makeChrome({ id, manifest, answer });
  missing.chrome.runtime.connectNative = () => { throw new Error("Specified native messaging host not found."); };
  missing.load(passwordsDir, "chrome-background.js");
  await sleep(20);
  check(missing.registered.length === 0 && missing.log.saving.length === 0, "Passwords: no bridge: no scripts, the browser's saving untouched", missing.log);
}

// =============================================================================================================
// Zirah Downloads
// =============================================================================================================
{
  const manifest = JSON.parse(readFileSync(new URL("manifest.chrome.json", downloadsDir), "utf8"));
  check(manifest.manifest_version === 3 && manifest.incognito === "not_allowed", "Downloads: MV3, never in incognito", manifest.incognito);
  check(["nativeMessaging", "downloads", "cookies", "tabs", "scripting", "alarms"].every((p) => manifest.permissions.includes(p)), "Downloads: its permissions", manifest.permissions);
  const firefox = JSON.parse(readFileSync(new URL("manifest.json", downloadsDir), "utf8"));
  check(manifest.version.startsWith(firefox.version + "."), "Downloads: Chrome's version follows Firefox's", [manifest.version, firefox.version]);

  let mode = "on";
  const big = { id: 41, url: "https://cdn.example.org/files/nu.iso", finalUrl: "https://cdn.example.org/files/nu.iso", referrer: "https://www.example.org/downloads/",
                filename: "/home/dev/Downloads/nu.iso", incognito: false, state: "in_progress", startTime: new Date().toISOString(), totalBytes: 900 * MB, fileSize: 0, mime: "application/x-iso9660-image" };
  const small = { ...big, id: 43, url: "https://cdn.example.org/files/Setup.exe?key=1", filename: "/home/dev/Downloads/Setup.exe", state: "complete", totalBytes: 2 * MB, exists: true };
  const answer = (m) => {
    switch (m.type) {
      case "hello": return mode === "off" ? "off" : { look: { theme: "Gel" } };
      case "settings": return mode === "off" ? "off" : { enabled: true, minBytes: 20 * MB };
      case "handOver": return { status: "accepted", download: "dl-1" };
      case "takeBack": return { taken: true };
      case "@search": return [m.q.id === 43 ? small : big];
      case "@tabs": return [{ id: 5, url: "https://www.example.org/downloads/", incognito: false, active: true }];
      case "@cookies": return [{ name: "session", value: "abc", domain: "cdn.example.org", path: "/", secure: true, hostOnly: true, session: true }];
      case "@executeScript": return m.details.func ? [{ result: "sha256:" + "a".repeat(64) }] : [{ result: undefined }];
      default: return {};
    }
  };
  const id = "kdownloadsextensionidaaaaaaaaaaa";
  const c = makeChrome({ id, manifest, answer, brands: ["Not=A?Brand", "Microsoft Edge", "Chromium"] });
  c.load(downloadsDir, "chrome-background.js");
  await sleep(20);
  check(c.context.zirahBrowserName === "Microsoft Edge", "Downloads: the browser named from its brands", c.context.zirahBrowserName);
  check(c.log.bridge[0] && c.log.bridge[0].type === "hello" && c.log.icons.length >= 1, "Downloads: hello and the toolbar icon at start", c.log.bridge[0]);

  c.on.created.forEach((f) => f({ ...big }));
  await sleep(60);
  const hand = c.log.bridge.find((m) => m.type === "handOver");
  check(hand && hand.url === big.url && hand.filename === "nu.iso" && hand.size === 900 * MB, "Downloads: a big download is handed over", hand);
  check(hand && hand.cookies.length === 1 && hand.cookies[0].name === "session", "Downloads: with its cookies", hand && hand.cookies);
  check(hand && hand.checksum === "sha256:" + "a".repeat(64), "Downloads: with the page's checksum (scripting.executeScript)", hand && hand.checksum);
  const sum = c.log.executed.find((d) => d.func);
  check(sum && sum.target.tabId === 5 && sum.func.name === "zirahFindChecksum" && sum.args[0].names.includes("nu.iso"), "Downloads: the checksum finder run as a function with arguments", sum && { tab: sum.target, args: sum.args });
  check(c.log.cancelled.includes(41) && c.log.erased.includes(41), "Downloads: the browser's copy stopped and taken off its list", c.log);
  const files = c.log.executed.filter((d) => d.files).map((d) => d.files.join());
  check(files.join("|") === "look.js|panel.js", "Downloads: the panel's files injected", files);
  const panel = c.log.tabMessages.find((t) => t.m.type === "downloadsPanel");
  check(panel && panel.tabId === 5 && panel.m.panel.browser === "Microsoft Edge", "Downloads: the panel names the browser", panel);

  // "Keep in Microsoft Edge", answered through sendResponse
  const r = await c.ask({ type: "keep", token: panel.m.panel.token }, { id, tab: { id: 5 }, frameId: 0, url: "https://www.example.org/downloads/" });
  check(r && r.ok === true, "Downloads: Keep in the browser, through sendResponse", r);
  check(c.log.bridge.some((m) => m.type === "takeBack" && m.download === "dl-1"), "Downloads: Keep takes it back from Downloads");

  // One the browser kept, finished: marked with where it came from
  c.on.changed.forEach((f) => f({ id: 43, state: { previous: "in_progress", current: "complete" } }));
  await sleep(30);
  const mark = c.log.bridge.find((m) => m.type === "mark");
  check(mark && mark.path === small.filename && mark.url === "https://cdn.example.org/files/Setup.exe" && mark.page === "https://www.example.org/downloads/",
        "Downloads: a finished download is marked", mark);

  // Turned off for this browser
  mode = "off";
  c.later(31 * 1000);   // Downloads' settings are asked again
  c.log.bridge.length = 0;
  c.log.cancelled.length = 0;
  c.on.created.forEach((f) => f({ ...big, id: 42, startTime: new Date(Date.now() + 31000).toISOString() }));
  await sleep(60);
  check(!c.log.bridge.some((m) => m.type === "handOver") && c.log.cancelled.length === 0, "Downloads: off: nothing handed over", c.log.bridge);
  check(c.log.action.includes("disable") && c.alarm && c.alarm.periodInMinutes === 1, "Downloads: off: the button greyed, asked again every minute", c.log.action);

  mode = "on";
  c.later(61 * 1000);
  c.tick();
  await sleep(20);
  check(c.log.action[c.log.action.length - 1] === "title:Zirah Downloads", "Downloads: on again", c.log.action);

  // Off again with no download: `disable` stops the bridge, the next minute's alarm hears "off"
  mode = "off";
  c.log.action.length = 0;
  c.stopBridges();
  c.later(61 * 1000);
  c.tick();
  await sleep(20);
  check(c.log.action.includes("disable"), "Downloads: off within a minute, with no download to find out", c.log.action);
  mode = "on";
  c.later(61 * 1000);
  c.tick();
  await sleep(20);

  // The panel itself: "Keep in …" names the browser it's given (checked by name)
  const panelJs = readFileSync(new URL("panel.js", downloadsDir), "utf8");
  check(panelJs.includes('"Keep in " + browserName') && /\/\^\[A-Za-z \]\{1,40\}\$\//.test(panelJs), "Downloads: the panel takes only a plain browser name");
}

console.log(`${checks} checks, ${failures} failed`);
process.exit(failures ? 1 : 0);
