"use strict";
// Zirah Nearby Share for Firefox: "Send to a Nearby Device…" on a page, a
// link and a tab (right-click) and on the toolbar. The address and the page's
// title go to Nearby Share's window (zirah-nearby-bridge, then its text
// sheet), where the person picks the device; nothing leaves this computer
// before that. Only http and https addresses; never from private windows
// (policies.json keeps the add-on out of them). The toolbar button and the
// menu items are drawn in the desktop's theme (look.js, from the Passwords
// add-on), which the bridge reads and follows, as the Downloads add-on does.

const HOST = "org.zirah.nearby";
const TITLE = "Send to a Nearby Device…";
const CALL_MS = 30000;      // a first start of Nearby Share's window can take a while
const RETRY_MS = 10000;     // after the bridge failed to start, wait this long before trying again
// Nearby Share's radar (src/nearby/Glyphs.js)
const ICON_PATH = "M10 12a2 2 0 1 0 4 0a2 2 0 1 0-4 0z M7.8 7.8a6 6 0 0 0 0 8.4 M16.2 7.8a6 6 0 0 1 0 8.4 " +
  "M4.9 4.9a10 10 0 0 0 0 14.2 M19.1 4.9a10 10 0 0 1 0 14.2";

let look = ZirahLook.clean(null);

// ---- the bridge: one port for the session (it brings the theme as it changes) ----------------------
let port = null;
let nextId = 1;
let failedAt = 0;
const waiting = new Map();   // id → {resolve, reject, timer}

function connect() {
  if (port) return true;
  if (Date.now() - failedAt < RETRY_MS) return false;
  let p;
  try {
    p = browser.runtime.connectNative(HOST);
  } catch (e) {
    failedAt = Date.now();
    return false;
  }
  port = p;
  p.onMessage.addListener(fromBridge);
  p.onDisconnect.addListener(() => {
    if (port === p) port = null;
    if (p.error) failedAt = Date.now();
    for (const [id, w] of waiting) {
      clearTimeout(w.timer);
      w.reject(new Error("Nearby Share can't be reached."));
      waiting.delete(id);
    }
  });
  return true;
}

function bridge(type, params = {}) {
  return new Promise((resolve, reject) => {
    if (!connect()) {
      reject(new Error("Nearby Share can't be reached."));
      return;
    }
    const id = nextId++;
    const timer = setTimeout(() => {
      waiting.delete(id);
      reject(new Error("Nearby Share didn't answer."));
    }, CALL_MS);
    waiting.set(id, { resolve, reject, timer });
    try {
      port.postMessage({ ...params, id, type });
    } catch (e) {
      clearTimeout(timer);
      waiting.delete(id);
      reject(new Error("Nearby Share can't be reached."));
    }
  });
}

function fromBridge(m) {
  if (!m || typeof m !== "object") return;
  if (m.event === "theme") {
    setLook(m.look);
    return;
  }
  const w = waiting.get(m.id);
  if (!w) return;
  waiting.delete(m.id);
  clearTimeout(w.timer);
  if (m.ok === true) w.resolve(m);
  else w.reject(new Error(typeof m.error === "string" ? m.error : "Nearby Share didn't answer."));
}

// ---- the button and the menu items, in the theme ------------------------------------------------------
function drawIcon(size, problem) {
  const tk = ZirahLook.tokens(look);
  const canvas = document.createElement("canvas");
  canvas.width = canvas.height = size;
  const g = canvas.getContext("2d");
  g.save();
  g.scale(size / 24, size / 24);
  g.lineWidth = 2;
  g.lineCap = "round";
  g.lineJoin = "round";
  g.strokeStyle = tk.chromeText;
  g.stroke(new Path2D(ICON_PATH));
  g.restore();
  if (problem) {
    // A dot in the corner while something went wrong (its words are the tooltip)
    g.fillStyle = tk.mono ? "#000000" : "#DC2626";
    g.beginPath();
    g.arc(size * 0.8, size * 0.2, size * 0.18, 0, 2 * Math.PI);
    g.fill();
  }
  return canvas;
}

let problemUntil = 0;
let problemTimer = null;

function setIcons() {
  const problem = Date.now() < problemUntil;
  try {
    const small = drawIcon(16, problem), big = drawIcon(32, problem);
    browser.browserAction.setIcon({
      imageData: { 16: small.getContext("2d").getImageData(0, 0, 16, 16), 32: big.getContext("2d").getImageData(0, 0, 32, 32) },
    }).catch(() => {});
    const menuIcon = { 16: drawIcon(16, false).toDataURL(), 32: drawIcon(32, false).toDataURL() };
    for (const id of ["nearby-page", "nearby-link"]) browser.menus.update(id, { icons: menuIcon }).catch(() => {});
  } catch (e) { /* no canvas */ }
}

function setLook(l) {
  look = ZirahLook.clean(l);
  setIcons();
}

/** Say what went wrong on the toolbar button for a few seconds (a dot, and the reason as its tooltip). */
function flash(message) {
  problemUntil = Date.now() + 8000;
  browser.browserAction.setTitle({ title: message });
  setIcons();
  clearTimeout(problemTimer);
  problemTimer = setTimeout(() => {
    browser.browserAction.setTitle({ title: TITLE });
    setIcons();
  }, 8050);
}

// ---- sending ---------------------------------------------------------------------------------------------------
/** True for an address worth sending: http or https, no user name or password in it. */
function sendable(address) {
  try {
    const u = new URL(address);
    return (u.protocol === "https:" || u.protocol === "http:") && u.username === "" && u.password === "" && address.length <= 8192;
  } catch (e) {
    return false;
  }
}

async function send(address, title) {
  if (!address || !sendable(address)) {
    flash("Only web pages (http or https) can be sent to a nearby device.");
    return;
  }
  try {
    await bridge("send", { url: address, title: title || "" });
  } catch (e) {
    flash(e.message || "Nearby Share can't be reached.");
  }
}

browser.menus.create({ id: "nearby-page", title: TITLE, contexts: ["page", "tab"] });
browser.menus.create({ id: "nearby-link", title: TITLE, contexts: ["link"] });

browser.menus.onClicked.addListener((info, tab) => {
  if (tab && tab.incognito) return;
  if (info.menuItemId === "nearby-link") {
    // The link's own words when they say more than the address
    const words = (info.linkText || "").trim();
    send(info.linkUrl, words !== info.linkUrl ? words : "");
  } else if (info.menuItemId === "nearby-page") {
    // A tab's menu has no pageUrl: the tab clicked is `tab`
    send(info.pageUrl || (tab && tab.url), tab && tab.title);
  }
});

browser.browserAction.onClicked.addListener((tab) => {
  if (tab && !tab.incognito) send(tab.url, tab.title);
});

// ---- start: the theme for the button (this starts the bridge, not Nearby Share) ------------------------------
setIcons();
bridge("hello").then((r) => setLook(r.look)).catch(() => {});
