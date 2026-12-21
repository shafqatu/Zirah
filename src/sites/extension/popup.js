// Zirah Make App: the site in the active tab becomes a web app of its own
// (zirah-site make, through the native host org.zirah.webapps).
"use strict";
const HOST = "org.zirah.webapps";
const $ = (id) => document.getElementById(id);

// A page title often ends with the site's name after a separator: keep the short part
function shortName(title, host) {
  const t = (title || "").trim();
  const parts = t.split(/\s+[|·—–-]\s+/).map((p) => p.trim()).filter(Boolean);
  const pick = parts.length > 1 ? parts[parts.length - 1] : t;
  return (pick || host).slice(0, 48);
}

function say(title, text) {
  $("ask").hidden = true;
  $("said").hidden = false;
  $("saidTitle").textContent = title;
  $("saidText").textContent = text;
}

(async () => {
  const [tab] = await browser.tabs.query({ active: true, currentWindow: true });
  let url;
  try { url = new URL(tab.url); } catch (e) { url = null; }
  if (!url || url.protocol !== "https:") {
    say("Only secure sites", "An app can be made of a site whose address starts with https://.");
    return;
  }
  $("host").textContent = url.host;
  $("name").value = shortName(tab.title, url.host);
  $("name").select();
  try {
    const state = await browser.runtime.sendNativeMessage(HOST, { type: "state", url: url.href });
    if (state && state.app) say("Already an app", url.host + " is in your apps. Open it from the dock or the launcher.");
  } catch (e) { /* the host answers when making */ }

  $("cancel").addEventListener("click", () => window.close());
  const make = async () => {
    const name = $("name").value.trim();
    if (!name) { $("name").focus(); return; }
    $("make").disabled = true;
    try {
      const r = await browser.runtime.sendNativeMessage(HOST, { type: "make", url: url.origin + url.pathname, name });
      if (r && r.ok) {
        say("Added to your apps", r.name + " is in the launcher and in Control Panel › Web Apps, with its own window and sign-in.");
        setTimeout(() => window.close(), 2500);
      } else {
        say("Couldn't make the app", (r && r.error) || "Something went wrong.");
      }
    } catch (e) {
      say("Couldn't make the app", String(e));
    }
  };
  $("make").addEventListener("click", make);
  $("name").addEventListener("keydown", (e) => { if (e.key === "Enter") make(); });
})();
