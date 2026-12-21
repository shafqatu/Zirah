// Zirah Downloads in a Chrome-type browser (Chrome, Edge, Brave or Chromium
// from the Zirah Store): the extension's service worker. It runs the same
// background as Firefox's add-on (background.js), then what only these
// browsers need:
//
//  - The panel's "Keep in …" names this browser.
//  - While the person has the helper turned off for this browser (Control
//    Panel), the toolbar button is greyed and nothing is handed over.
//    Whenever no bridge is connected it asks again once a minute, so turning
//    it on or off takes effect within a minute without restarting the
//    browser. While a bridge is connected the minute's alarm does nothing.
//
// The bridge is reached through zirah-browser-shim in the browser's sandbox
// and zirah-browser-host outside it (src/browser-helpers/README.md).
"use strict";

const ZIRAH_ALARM = "zirah-helper";

// The browser's name, from its own brands (navigator.userAgentData): the
// four Zirah's helpers work in, or "the browser"
globalThis.zirahBrowserName = (() => {
  const data = typeof navigator === "object" && navigator.userAgentData;
  const brands = data && Array.isArray(data.brands) ? data.brands.map((b) => b && b.brand) : [];
  for (const name of ["Microsoft Edge", "Google Chrome", "Brave", "Chromium"]) if (brands.includes(name)) return name;
  return "the browser";
})();

// background.js calls this when the bridge answers ("on"), when the person
// turned the helper off for this browser ("off"), or when it can't be
// reached ("lost": Zirah's side is missing; nothing changes then)
globalThis.zirahHelperState = (state) => {
  if (state === "on") {
    chrome.action.enable().catch(() => {});
    chrome.action.setTitle({ title: "Zirah Downloads" }).catch(() => {});
  } else if (state === "off") {
    chrome.action.disable().catch(() => {});
    chrome.action.setTitle({ title: "Zirah Downloads is turned off for this browser" }).catch(() => {});
  }
};

importScripts("look.js", "checksum.js", "background.js");

// Once a minute (kept across service worker restarts; made only when missing,
// so a restart doesn't push it back)
chrome.alarms.get(ZIRAH_ALARM).then((a) => a || chrome.alarms.create(ZIRAH_ALARM, { periodInMinutes: 1 })).catch(() => {});
chrome.alarms.onAlarm.addListener((alarm) => {
  if (alarm.name === ZIRAH_ALARM && !port) hello();
});
