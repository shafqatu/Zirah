// The panel in the page after a hand-over, at the top right under the
// toolbar, in the current Zirah theme:
//
//   [↓]  Sent to Zirah Downloads
//        ubuntu-24.04.iso
//        3.1 GB · from downloads.example.com
//   Bigger than 20 MB, so Downloads fetches it. Any SHA-256 on this page goes
//   with it, and it carries on after a restart.
//                                     [Keep in Firefox] [Open Downloads]
//
// It goes away by itself after 12 seconds (not while the pointer is on it),
// on Escape, or when a button is pressed. The background page injects it
// (after look.js) only into the tab a download came from, and sends what to
// show; the buttons answer with the hand-over's token, never anything else.
//
// Built like passwords-firefox/extension/panels.js: a closed shadow root,
// styles only through the CSSOM (a page's Content-Security-Policy can't block
// them), text only through textContent, events stopped at the host, the top
// layer where there is one, and only trusted clicks after a short moment.
"use strict";

var ZirahDownloadPanel = globalThis.ZirahDownloadPanel || (() => {
  const SVG = "http://www.w3.org/2000/svg";
  const GLYPH = "M20.88 13.49A9 9 0 0 1 19.33 17.23M17.23 19.33A9 9 0 0 1 13.49 20.88M10.51 20.88A9 9 0 0 1 6.77 19.33" +
    "M4.67 17.23A9 9 0 0 1 3.12 13.49M3.12 10.51A9 9 0 0 1 4.67 6.77M6.77 4.67A9 9 0 0 1 10.51 3.12" +
    "M13.49 3.12A9 9 0 0 1 17.23 4.67M19.33 6.77A9 9 0 0 1 20.88 10.51 M12 7v9 M8 12.5l4 4 4-4";
  const SHOWN_MS = 12000;
  const SETTLE_MS = 400;   // clicks this soon after the panel appears don't count
  const api = globalThis.browser || globalThis.chrome;
  let host = null, root = null, open = null;

  function css(node, style) {
    for (const name of Object.keys(style)) {
      const v = style[name];
      if (v !== undefined && v !== null) node.style.setProperty(name, String(v));
    }
    return node;
  }
  function el(tag, style, ...kids) {
    const node = document.createElement(tag);
    css(node, style || {});
    for (const k of kids) if (k !== null && k !== undefined) node.append(typeof k === "string" ? document.createTextNode(k) : k);
    return node;
  }
  function glyph(size, color) {
    const s = document.createElementNS(SVG, "svg");
    for (const [k, v] of [["width", size], ["height", size], ["viewBox", "0 0 24 24"], ["fill", "none"], ["stroke", color],
                          ["stroke-width", "2"], ["stroke-linecap", "round"], ["stroke-linejoin", "round"], ["aria-hidden", "true"]])
      s.setAttribute(k, String(v));
    const p = document.createElementNS(SVG, "path");
    p.setAttribute("d", GLYPH);
    s.append(p);
    css(s, { "flex-shrink": "0", display: "block" });
    return s;
  }
  function px(n, tk) { return Math.round(n * tk.scale) + "px"; }
  function send(message) {
    try { return Promise.resolve(api.runtime.sendMessage(message)).catch(() => null); } catch (e) { return Promise.resolve(null); }
  }

  function ensureHost() {
    if (!host) {
      host = document.createElement("div");
      root = host.attachShadow({ mode: "closed" });
      for (const type of ["pointerdown", "pointerup", "mousedown", "mouseup", "click", "dblclick", "auxclick", "contextmenu",
                          "keydown", "keyup", "keypress", "focusin", "focusout", "input", "wheel", "touchstart", "touchend"])
        host.addEventListener(type, (e) => e.stopPropagation());
      for (const [k, v] of [["all", "initial"], ["display", "block"], ["position", "fixed"], ["top", "0"], ["left", "0"],
                            ["width", "0"], ["height", "0"], ["overflow", "visible"], ["z-index", "2147483647"],
                            ["visibility", "visible"], ["opacity", "1"], ["transform", "none"], ["filter", "none"],
                            ["pointer-events", "auto"], ["contain", "none"]])
        host.style.setProperty(k, v, "important");
    }
    // Inside an open modal <dialog> everything else is inert: draw in the dialog.
    let parent = document.documentElement;
    try {
      const dialog = document.querySelector("dialog:modal");
      if (dialog) parent = dialog;
    } catch (e) { /* no :modal here */ }
    if (host.parentNode !== parent) parent.append(host);
  }

  function button(label, primary, tk, onPress) {
    const b = el("button", {
      all: "initial", "box-sizing": "border-box", height: px(28, tk), padding: "0 12px",
      display: "inline-flex", "align-items": "center", "justify-content": "center", "flex-shrink": "0",
      border: primary ? tk.pBorder : tk.sBorder, "border-radius": tk.pRadius + "px",
      background: primary ? tk.pBg : tk.sBg, "box-shadow": primary ? tk.pShadow : tk.sShadow,
      color: primary ? tk.pText : tk.sText,
      "font-family": tk.font, "font-size": px(12, tk), "font-weight": primary ? "500" : "400",
      "white-space": "nowrap", cursor: "default", "user-select": "none"
    }, label);
    b.type = "button";
    b.addEventListener("pointerenter", () => b.style.setProperty("filter", "brightness(0.95)"));
    b.addEventListener("pointerleave", () => b.style.setProperty("filter", "none"));
    b.addEventListener("click", onPress);
    return b;
  }

  /** d: {token, look, name, size ("3.1 GB"), from (host), limit ("20 MB" or ""), browser (a Chrome-type browser's name)} */
  function show(d) {
    if (!d || typeof d.token !== "string") return;
    const browserName = typeof d.browser === "string" && /^[A-Za-z ]{1,40}$/.test(d.browser) ? d.browser : "Firefox";
    if (open) open.close();
    const tk = ZirahLook.tokens(d.look);
    const shownAt = performance.now();
    const name = String(d.name || "");
    const meta = [String(d.size || ""), d.from ? "from " + String(d.from) : ""].filter(Boolean).join(" · ");
    const why = (d.limit ? `Bigger than ${String(d.limit)}, so Downloads fetches it.` : "Downloads fetches it.") +
      " Any SHA‑256 on this page goes with it, and it carries on after a restart.";   // (a hyphen that doesn't break the line)

    const panel = css(el("div"), {
      position: "fixed", inset: "auto", right: "14px", top: "6px", left: "auto", margin: "0",
      width: "360px", "max-width": "calc(100vw - 16px)", "box-sizing": "border-box",
      display: "flex", "flex-direction": "column", gap: "10px", padding: "14px", overflow: "hidden",
      "border-radius": tk.popRadius + "px", background: tk.popBg, border: tk.popBorder, "box-shadow": tk.popShadow,
      color: tk.text, "font-family": tk.font, "font-size": px(13, tk), "font-weight": "400", "line-height": "1.35",
      "text-align": "left", "letter-spacing": "normal", "text-transform": "none", "white-space": "normal",
      "user-select": "none", "-moz-user-select": "none", cursor: "default", "pointer-events": "auto",
      opacity: tk.motion ? "0" : "1", transition: tk.motion ? "opacity 110ms ease-out" : "none"
    });
    panel.setAttribute("role", "dialog");
    panel.setAttribute("aria-label", "Sent to Zirah Downloads");

    const tile = el("span", {
      width: "32px", height: "32px", "flex-shrink": "0", "box-sizing": "border-box", "border-radius": tk.ir + "px",
      background: tk.mono ? "#FFFFFF" : tk.accent, border: tk.mono ? "1px solid #000000" : "none",
      display: "flex", "align-items": "center", "justify-content": "center"
    }, glyph(20, tk.mono ? "#000000" : "#FFFFFF"));
    const oneLine = { overflow: "hidden", "text-overflow": "ellipsis", "white-space": "nowrap" };
    panel.append(
      el("div", { display: "flex", gap: "10px", "align-items": "flex-start" },
         tile,
         el("div", { display: "flex", "flex-direction": "column", gap: "2px", "min-width": "0" },
            el("span", { "font-weight": "600", ...oneLine }, "Sent to Zirah Downloads"),
            el("span", { ...oneLine }, name),
            el("span", { "font-size": px(12, tk), color: tk.muted, ...oneLine }, meta))),
      el("span", { "font-size": px(12, tk), color: tk.muted, "line-height": "1.45" }, why),
      el("div", { display: "flex", gap: "8px", "justify-content": "flex-end", "flex-wrap": "wrap" },
         button("Keep in " + browserName, false, tk, pressed(() => send({ type: "keep", token: d.token }))),
         button("Open Downloads", true, tk, pressed(() => send({ type: "open" })))));

    let closed = false, timer = 0, left = SHOWN_MS, since = performance.now();
    const me = { close };
    function close() {
      if (closed) return;
      closed = true;
      clearTimeout(timer);
      window.removeEventListener("keydown", onKey, true);
      try { if (panel.matches(":popover-open")) panel.hidePopover(); } catch (e) { /* no popovers */ }
      panel.remove();
      if (open === me) open = null;
    }
    function pressed(fn) {
      return (e) => {
        if (!e.isTrusted || performance.now() - shownAt < SETTLE_MS) return;
        close();
        fn();
      };
    }
    function onKey(e) { if (e.key === "Escape" && e.isTrusted) close(); }
    // The countdown stops while the pointer is on the panel.
    panel.addEventListener("pointerenter", () => { clearTimeout(timer); left -= performance.now() - since; });
    panel.addEventListener("pointerleave", () => { since = performance.now(); timer = setTimeout(close, Math.max(left, 2000)); });
    window.addEventListener("keydown", onKey, true);
    timer = setTimeout(close, SHOWN_MS);

    ensureHost();
    root.append(panel);
    if (typeof panel.showPopover === "function") {
      panel.setAttribute("popover", "manual");
      try { panel.showPopover(); } catch (e) { /* shown in place */ }
    }
    if (tk.motion) requestAnimationFrame(() => panel.style.setProperty("opacity", "1"));
    open = me;
  }

  if (api && api.runtime && api.runtime.onMessage)
    api.runtime.onMessage.addListener((m) => { if (m && m.type === "downloadsPanel") show(m.panel); });
  return { show };
})();
