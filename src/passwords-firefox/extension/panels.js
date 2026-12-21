// The add-on's three panels, drawn in the page in a closed shadow root:
//
//   fillList  under a user name or password field: the logins saved for the
//             site, "Open Passwords…" (and the confirmation for http pages
//             and forms from another site)
//   strong    on a new-password field: "Use a strong password"
//   save      at the top right after signing in: "Save this password…?" /
//             "Update password"
//
// Why it's built this way:
//  - Closed shadow root: page scripts can't reach in (host.shadowRoot is
//    null to them), and page style sheets don't apply inside.
//  - Styles only through the CSSOM (element.style), never <style> elements
//    or style attributes, which a page's Content-Security-Policy may block
//    (and report to the site). The host's own inline styles are !important,
//    so page rules can't hide or restyle it from outside.
//  - Text only through textContent: user names and titles never become markup.
//  - Nothing selectable (user-select: none), so a page can't read a shown
//    password through getSelection(); our events stop at the host, and a
//    press on a panel doesn't take the focus from the page's field.
//  - Only trusted clicks count, and not in the first moments after a panel
//    appears (a click meant for the page mustn't land on "Use it").
//  - Shown in the top layer (a manual popover) where the browser has one, so
//    page z-indexes and transforms don't cover or move it.
"use strict";

var ZirahPanels = (() => {
  const SVG = "http://www.w3.org/2000/svg";
  const ICONS = {
    key: "M15 7a4 4 0 1 1-3.9 4.9L4 19v2h3v-2h2v-2h2l1.1-1.1A4 4 0 0 1 15 7z M16 9h.01",
    passkey: "M8 14a4 4 0 1 1 3.5-6h9.5v3h-2v3h-3v-3h-4.5A4 4 0 0 1 8 14z M6.5 10h.01",
    lock: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3",
    warn: "M12 4l9 16H3z M12 10v4 M12 17h.01"
  };
  const SETTLE_MS = 400;   // clicks this soon after a panel appears don't count
  let host = null, root = null;
  let anchored = null;     // the fill list or the strong-password offer
  let savePanel = null;

  // ---- building blocks ------------------------------------------------------------------------------------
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
  function icon(name, size, color) {
    const s = document.createElementNS(SVG, "svg");
    for (const [k, v] of [["width", size], ["height", size], ["viewBox", "0 0 24 24"], ["fill", "none"], ["stroke", color],
                          ["stroke-width", "2"], ["stroke-linecap", "round"], ["stroke-linejoin", "round"], ["aria-hidden", "true"]])
      s.setAttribute(k, String(v));
    const p = document.createElementNS(SVG, "path");
    p.setAttribute("d", ICONS[name]);
    s.append(p);
    css(s, { "flex-shrink": "0", display: "block" });
    return s;
  }
  function px(n, tk) { return Math.round(n * tk.scale) + "px"; }

  function stop(e) {
    e.stopPropagation();
    // Keep the focus in the page's field (the list is driven from there).
    if (e.type === "mousedown" || e.type === "pointerdown") e.preventDefault();
  }

  function ensureHost(parent) {
    if (!host) {
      host = document.createElement("div");
      root = host.attachShadow({ mode: "closed" });
      for (const type of ["pointerdown", "pointerup", "mousedown", "mouseup", "click", "dblclick", "auxclick", "contextmenu",
                          "keydown", "keyup", "keypress", "focusin", "focusout", "input", "wheel", "touchstart", "touchend"])
        host.addEventListener(type, stop);
      for (const [k, v] of [["all", "initial"], ["display", "block"], ["position", "fixed"], ["top", "0"], ["left", "0"],
                            ["width", "0"], ["height", "0"], ["overflow", "visible"], ["z-index", "2147483647"],
                            ["visibility", "visible"], ["opacity", "1"], ["transform", "none"], ["filter", "none"],
                            ["pointer-events", "auto"], ["contain", "none"]])
        host.style.setProperty(k, v, "important");
    }
    if (host.parentNode !== parent) parent.append(host);
  }

  /** A panel element in our shadow root, in the top layer where possible. */
  function mount(panel, parent) {
    ensureHost(parent);
    root.append(panel);
    if (typeof panel.showPopover === "function") {
      panel.setAttribute("popover", "manual");
      try { panel.showPopover(); } catch (e) { /* not connected yet: shown in place */ }
    }
  }
  function unmount(panel) {
    if (!panel) return;
    try { if (panel.matches(":popover-open")) panel.hidePopover(); } catch (e) { /* no popovers */ }
    panel.remove();
  }

  function surface(tk, width, extra) {
    return css(el("div"), {
      position: "fixed", inset: "auto", margin: "0", width: width + "px", "max-width": "calc(100vw - 16px)",
      "box-sizing": "border-box", display: "flex", "flex-direction": "column", overflow: "hidden",
      "border-radius": tk.popRadius + "px", background: tk.popBg, border: tk.popBorder, "box-shadow": tk.popShadow,
      color: tk.text, "font-family": tk.font, "font-size": px(13, tk), "font-weight": "400", "line-height": "1.35",
      "text-align": "left", "letter-spacing": "normal", "text-transform": "none", "white-space": "normal",
      "user-select": "none", "-moz-user-select": "none", cursor: "default", "pointer-events": "auto",
      opacity: tk.motion ? "0" : "1", transition: tk.motion ? "opacity 110ms ease-out" : "none", ...(extra || {})
    });
  }
  function fadeIn(panel, tk) {
    if (tk.motion) requestAnimationFrame(() => { panel.style.setProperty("opacity", "1"); });
  }

  function button(label, kind, tk, onPress) {
    const primary = kind === "primary", plain = kind === "plain";
    const b = el("button", {
      all: "initial", "box-sizing": "border-box", height: px(28, tk), padding: plain ? "0 10px" : "0 12px",
      display: "inline-flex", "align-items": "center", "justify-content": "center", "flex-shrink": "0",
      border: plain ? "none" : primary ? tk.pBorder : tk.sBorder,
      "border-radius": tk.pRadius + "px",
      background: plain ? "transparent" : primary ? tk.pBg : tk.sBg,
      "box-shadow": plain ? "none" : primary ? tk.pShadow : tk.sShadow,
      color: plain ? tk.muted : primary ? tk.pText : tk.sText,
      "font-family": tk.font, "font-size": px(12, tk), "font-weight": primary ? "500" : "400",
      "white-space": "nowrap", cursor: "default", "user-select": "none"
    }, label);
    b.type = "button";
    b.addEventListener("pointerenter", () => b.style.setProperty("filter", "brightness(0.95)"));
    b.addEventListener("pointerleave", () => b.style.setProperty("filter", "none"));
    b.addEventListener("click", onPress);
    return b;
  }

  /** Call fn for a trusted click once the panel has settled. */
  function guarded(shownAt, fn) {
    return (e) => {
      if (!e.isTrusted || performance.now() - shownAt < SETTLE_MS) return;
      fn(e);
    };
  }

  function place(panel, anchor) {
    if (!anchor.isConnected) return false;
    const r = anchor.getBoundingClientRect();
    const vw = document.documentElement.clientWidth || innerWidth, vh = document.documentElement.clientHeight || innerHeight;
    if (r.bottom < 0 || r.top > vh || r.right < 0 || r.left > vw) return false;   // scrolled away
    const w = panel.offsetWidth, h = panel.offsetHeight;
    const left = Math.max(8, Math.min(r.left, vw - w - 8));
    let top = r.bottom + 4;
    if (top + h > vh - 8 && r.top - 4 - h >= 8) top = r.top - 4 - h;
    css(panel, { left: left + "px", top: top + "px" });
    return true;
  }

  function parentFor(anchor) {
    // Inside an open modal <dialog> everything else is inert: draw in the dialog.
    const dialog = anchor && anchor.closest && anchor.closest("dialog[open]");
    return dialog || document.documentElement;
  }

  function note(lastUsed, login, site) {
    const parts = [];
    if (login.site && login.site !== site && login.site !== "www." + site) parts.push(login.site);
    if (lastUsed > 0) {
      const then = new Date(lastUsed * 1000), now = new Date();
      const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) -
                               new Date(then.getFullYear(), then.getMonth(), then.getDate())) / 86400000);
      if (days <= 0) parts.push("Used today");
      else if (days === 1) parts.push("Used yesterday");
      else if (days < 7) parts.push(`Used ${days} days ago`);
      else parts.push("Used " + then.toLocaleDateString(undefined, { day: "numeric", month: "long" }));
    } else if (login.title && login.title !== site && login.title !== login.site) parts.push(login.title);
    else parts.push("Saved in Passwords");
    return parts.join(" · ");
  }

  // ---- the fill list --------------------------------------------------------------------------------------
  /**
   * o: { anchor, look, site, logins: [{id, username, title, site, lastUsed}], preferred,
   *      insecure, crossSite (the page's site when the form is from another), locked,
   *      passkeys: [{id, username, lastUsed}] (when the page waits for one as you type),
   *      onPick(login, confirmed), onPasskey(passkey), onOpen(), onUnlock(), onClose() }
   */
  function fillList(o) {
    closeAnchored();
    const tk = ZirahLook.tokens(o.look);
    const shownAt = performance.now();
    const panel = surface(tk, 324);
    panel.setAttribute("role", "listbox");
    panel.setAttribute("aria-label", "Passwords for " + o.site);
    const header = el("div", { display: "flex", "align-items": "center", gap: "8px", padding: "8px 12px",
                               "font-size": px(11, tk), "font-weight": "600", color: tk.muted },
                      icon("key", 14, tk.muted), el("span", { overflow: "hidden", "text-overflow": "ellipsis", "white-space": "nowrap" },
                                                    "ZIRAH PASSWORDS · " + o.site.toUpperCase()));
    const body = el("div", { display: "flex", "flex-direction": "column" });
    const footer = el("div", { padding: "8px 12px", "border-top": "1px solid " + tk.line, "font-size": px(12, tk), color: tk.muted },
                      "Open Passwords…");
    footer.setAttribute("role", "option");
    panel.append(header, body, footer);

    let items = [];     // [{node, activate, paint(selected)}]
    let sel = -1;
    let confirming = null;
    const logins = o.logins.slice();
    const allKeys = Array.isArray(o.passkeys) ? o.passkeys.slice() : [];
    const keys = allKeys.slice();
    if (o.preferred) {
      const i = logins.findIndex((l) => l.id === o.preferred);
      if (i > 0) logins.unshift(logins.splice(i, 1)[0]);
    }

    function select(i) {
      sel = i;
      items.forEach((it, k) => it.paint(k === sel));
    }
    function row(tileNode, title, sub, activate) {
      const node = el("div", { display: "flex", "align-items": "center", gap: "10px", padding: "8px 12px" },
                      tileNode,
                      el("div", { display: "flex", "flex-direction": "column", "min-width": "0" },
                         el("span", { "font-weight": "600", overflow: "hidden", "text-overflow": "ellipsis", "white-space": "nowrap" }, title),
                         el("span", { "font-size": px(12, tk), opacity: "0.8", overflow: "hidden", "text-overflow": "ellipsis",
                                      "white-space": "nowrap" }, sub)));
      node.setAttribute("role", "option");
      return node;
    }
    function letterTile(name) {
      const t = ZirahLook.tile(name, tk);
      const letter = (String(name).trim()[0] || "?").toUpperCase();
      return el("span", { width: "28px", height: "28px", "flex-shrink": "0", "box-sizing": "border-box", "border-radius": tk.ir + "px",
                          background: t.bg, border: t.border, color: t.ink, display: "flex", "align-items": "center",
                          "justify-content": "center", "font-weight": "700" }, letter);
    }
    // A passkey's tile: the key on indigo, as in Passwords' Passkeys group
    function keyTile() {
      const bg = tk.mono ? "#FFFFFF" : tk.dark ? "rgba(79,70,229,0.32)" : "#E0E7FF";
      const ink = tk.mono ? "#000000" : tk.dark ? "#C7D2FE" : "#3730A3";
      return el("span", { width: "28px", height: "28px", "flex-shrink": "0", "box-sizing": "border-box", "border-radius": tk.ir + "px",
                          background: bg, border: tk.mono ? "1px solid #000000" : "none", display: "flex",
                          "align-items": "center", "justify-content": "center" },
                icon("passkey", 16, ink));
    }
    function iconTile(name, color) {
      const bg = tk.mono ? "#FFFFFF" : color;
      return el("span", { width: "28px", height: "28px", "flex-shrink": "0", "box-sizing": "border-box", "border-radius": tk.ir + "px",
                          background: bg, border: tk.mono ? "1px solid #000000" : "none", display: "flex",
                          "align-items": "center", "justify-content": "center" },
                icon(name, 16, tk.mono ? "#000000" : "#FFFFFF"));
    }
    function item(node, activate) {
      const it = {
        node, activate,
        paint(on) {
          node.setAttribute("aria-selected", on ? "true" : "false");
          css(node, { background: on ? tk.selBg : "transparent", color: on ? tk.selText : tk.text });
        }
      };
      const index = items.length;
      node.addEventListener("pointerenter", () => select(index));
      node.addEventListener("click", guarded(shownAt, () => activate()));
      items.push(it);
      it.paint(false);
      return it;
    }

    function showRows() {
      body.replaceChildren();
      items = [];
      confirming = null;
      if (o.insecure || o.crossSite) {
        const text = o.insecure ? "Not a secure page (http)" : "A form from " + o.site + " inside " + o.crossSite;
        body.append(el("div", { display: "flex", "align-items": "center", gap: "6px", padding: "0 12px 6px",
                                "font-size": px(11, tk), color: tk.warn }, icon("warn", 12, tk.warn), text));
      }
      if (o.locked) {
        const node = row(iconTile("lock", tk.accent), "Passwords is locked", "Type your login password to fill", null);
        body.append(node);
        item(node, () => o.onUnlock());
      } else {
        for (const key of keys) {
          const used = key.lastUsed > 0 ? note(key.lastUsed, { site: o.site }, o.site) : "Not used yet";
          const node = row(keyTile(), key.username || "(no user name)", "Passkey · " + used.charAt(0).toLowerCase() + used.slice(1));
          body.append(node);
          item(node, () => o.onPasskey(key));
        }
        for (const login of logins) {
          const n = note(login.lastUsed, login, o.site);
          const node = row(letterTile(login.title || login.site || o.site), login.username || "(no user name)",
                           keys.length ? "Password · " + n.charAt(0).toLowerCase() + n.slice(1) : n);
          body.append(node);
          item(node, () => pick(login));
        }
      }
      item(footer, () => o.onOpen());
      select((o.preferred || keys.length) && !o.locked ? 0 : -1);
      fit();
    }

    function pick(login) {
      if (!(o.insecure || o.crossSite)) {
        o.onPick(login, false);
        return;
      }
      // Ask first: an http page, or a sign-in form that another site's page shows.
      body.replaceChildren();
      items = [];
      confirming = login;
      const text = o.insecure
        ? o.site + " isn’t a secure page. Others on the network could see a password filled here."
        : "This sign-in form is from " + o.site + ", shown inside a page from " + o.crossSite + ". Fill it anyway?";
      const actions = el("div", { display: "flex", gap: "8px", "justify-content": "flex-end" },
                         button("Cancel", "secondary", tk, guarded(shownAt, () => showRows())),
                         button(o.insecure ? "Fill anyway" : "Fill", "primary", tk, guarded(shownAt, () => o.onPick(login, true))));
      body.append(el("div", { display: "flex", "flex-direction": "column", gap: "8px", padding: "4px 12px 10px" },
                     el("div", { display: "flex", gap: "8px", "align-items": "flex-start", "font-size": px(12, tk), "line-height": "1.45" },
                        icon("warn", 16, tk.warn), el("span", {}, text)),
                     actions));
      footer.style.setProperty("display", "none");
      fit();
    }

    function fit() {
      footer.style.setProperty("display", confirming ? "none" : "block");
      if (!place(panel, o.anchor)) close();
    }

    let closed = false;
    function close() {
      if (closed) return;
      closed = true;
      unmount(panel);
      if (anchored === api) anchored = null;
      if (o.onClose) o.onClose();
    }
    /** Keys typed in the page's field while the list is open; true when used. */
    function key(e) {
      if (e.key === "Escape") { close(); return true; }
      if (confirming) return false;
      if (e.key === "ArrowDown") { select((sel + 1) % items.length); return true; }
      if (e.key === "ArrowUp") { select(sel <= 0 ? items.length - 1 : sel - 1); return true; }
      if (e.key === "Enter" && sel >= 0) { items[sel].activate(); return true; }
      if (e.key === "Tab") close();
      return false;
    }
    /** Keep only the logins whose user name starts with what's typed. */
    function filter(text) {
      if (o.locked || confirming) return;
      const t = String(text || "").toLowerCase();
      const shown = o.logins.filter((l) => (l.username || "").toLowerCase().startsWith(t));
      const shownKeys = allKeys.filter((k) => (k.username || "").toLowerCase().startsWith(t));
      if (!shown.length && !shownKeys.length) { close(); return; }
      logins.splice(0, logins.length, ...shown);
      keys.splice(0, keys.length, ...shownKeys);
      showRows();
    }

    const api = { kind: "fill", anchor: o.anchor, close, key, filter, reposition: () => { if (!place(panel, o.anchor)) close(); } };
    mount(panel, parentFor(o.anchor));
    showRows();
    if (closed) return null;   // the field scrolled away meanwhile
    fadeIn(panel, tk);
    anchored = api;
    return api;
  }

  // ---- "Use a strong password" ----------------------------------------------------------------------------
  /** o: { anchor, look, password, change, onUse(), onOwn(), onClose() } */
  function strong(o) {
    closeAnchored();
    const tk = ZirahLook.tokens(o.look);
    const shownAt = performance.now();
    const panel = surface(tk, 324, { padding: "12px", gap: "8px" });
    panel.setAttribute("role", "dialog");
    panel.setAttribute("aria-label", "Use a strong password");
    const text = o.change
      ? "Made on this computer. When you change your password, Passwords offers to keep the new one."
      : "Made on this computer and kept in Passwords when you sign up, so you never have to remember it.";
    panel.append(
      el("span", { "font-weight": "600" }, "Use a strong password"),
      el("span", { "font-family": tk.monoFont, "font-size": px(14, tk), padding: "6px 8px", "border-radius": tk.ir + "px",
                   background: tk.codeBg, "word-break": "break-all" }, o.password),
      el("span", { "font-size": px(12, tk), color: tk.muted, "line-height": "1.45" }, text),
      el("div", { display: "flex", gap: "8px", "justify-content": "flex-end" },
         // The action first: closing tells the caller to forget the password.
         button("Type my own", "secondary", tk, guarded(shownAt, () => { o.onOwn(); close(); })),
         button("Use it", "primary", tk, guarded(shownAt, () => { o.onUse(); close(); }))));

    let closed = false;
    function close() {
      if (closed) return;
      closed = true;
      unmount(panel);
      if (anchored === api) anchored = null;
      if (o.onClose) o.onClose();
    }
    function key(e) {
      if (e.key === "Escape") { close(); return true; }
      if (e.key === "Tab") close();
      return false;
    }
    const api = { kind: "strong", anchor: o.anchor, close, key, filter() { close(); },
                  reposition: () => { if (!place(panel, o.anchor)) close(); } };
    mount(panel, parentFor(o.anchor));
    if (!place(panel, o.anchor)) { close(); return null; }
    fadeIn(panel, tk);
    anchored = api;
    return api;
  }

  // ---- "Save this password?" ------------------------------------------------------------------------------
  /** o: { look, site, username, update, onAnswer("save" | "never" | "notNow"), onClose() } */
  function save(o) {
    closeSave();
    const tk = ZirahLook.tokens(o.look);
    const shownAt = performance.now();
    // "Update password" needs a little more room than "Save" for one row of buttons.
    const panel = surface(tk, o.update ? 372 : 340, { padding: "14px", gap: "10px" });
    css(panel, { right: "14px", top: "6px", left: "auto" });
    panel.setAttribute("role", "dialog");
    panel.setAttribute("aria-label", o.update ? "Update password" : "Save password");
    const line = (label, value) => el("div", { display: "flex", "justify-content": "space-between", gap: "12px" },
                                      el("span", { color: tk.muted, "flex-shrink": "0" }, label),
                                      el("span", { overflow: "hidden", "text-overflow": "ellipsis", "white-space": "nowrap" }, value));
    const answer = (a) => guarded(shownAt, () => { close(); o.onAnswer(a); });
    panel.append(
      el("span", { "font-weight": "600" }, o.update ? "Update the password in Passwords?" : "Save this password in Passwords?"),
      el("div", { display: "flex", "flex-direction": "column", gap: "4px", "font-size": px(12, tk) },
         line("Website", o.site), line("User name", o.username || "—"), line("Password", "••••••••••")),
      el("span", { "font-size": px(11, tk), color: tk.muted }, "Kept on this computer only, encrypted with your login password."),
      el("div", { display: "flex", gap: "8px", "justify-content": "flex-end", "flex-wrap": "wrap" },
         button("Never for this site", "plain", tk, answer("never")),
         button("Not now", "secondary", tk, answer("notNow")),
         button(o.update ? "Update password" : "Save", "primary", tk, answer("save"))));

    let closed = false;
    function close() {
      if (closed) return;
      closed = true;
      unmount(panel);
      if (savePanel === api) savePanel = null;
      if (o.onClose) o.onClose();
    }
    const api = { kind: "save", close };
    mount(panel, document.documentElement);
    fadeIn(panel, tk);
    savePanel = api;
    return api;
  }

  // ---- helpers for content.js ------------------------------------------------------------------------------
  function closeAnchored() { if (anchored) anchored.close(); }
  function closeSave() { if (savePanel) savePanel.close(); }
  /** Whether an event happened on our panels (the host is what page-level listeners see). */
  function isOurs(target) { return !!host && target === host; }

  return {
    fillList, strong, save, closeAnchored, closeSave, isOurs,
    get anchored() { return anchored; },
    get saving() { return savePanel; }
  };
})();
