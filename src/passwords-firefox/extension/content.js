// The add-on in each page and frame: offers saved logins and strong
// passwords where the person is about to type them, fills only what they
// pick, and notices a sign-in so Passwords can offer to keep a new password.
//
// Rules (see README.md for why):
//  - Nothing happens when a page loads: panels open when the person clicks a
//    field, tabs into it, or presses the down arrow in it. Only trusted
//    (person-made) events count.
//  - The page never tells us where it is: the background takes the site from
//    the browser's own record of this frame's URL.
//  - Stored passwords reach this script only in answer to a pick, and go
//    straight into the field.
//  - Only passwords the person typed (or a strong one they chose to use) are
//    offered for saving.
"use strict";

(() => {
  // Sandboxed and opaque documents have nothing to fill; neither do non-web pages.
  if (window.origin === "null" || !/^https?:$/.test(location.protocol)) return;
  const api = globalThis.browser || globalThis.chrome;
  const isTop = window === window.top;

  const typed = new WeakSet();       // password fields the person typed in
  const generated = new WeakSet();   // fields we put a strong password in
  const declined = new WeakSet();    // new-password fields not to offer a strong password on again
  const filled = new WeakMap();      // password field → the password we filled (unchanged means nothing to save)
  let showing = 0;                   // the newest request to show a panel; older answers are dropped
  let quietUntil = 0;                // our own focus() calls while filling don't open panels
  let lastTyped = null;              // the last password field the person typed in (or put our strong password in)
  let lastUser = null;               // the last user name field typed in (two-step sign-ins)
  let watch = null;                  // a sign-in being watched for its form going away
  let asking = null;                 // the field we're fetching a panel for (focus and click both ask)

  function send(message) {
    try { return Promise.resolve(api.runtime.sendMessage(message)).catch(() => null); } catch (e) { return Promise.resolve(null); }
  }
  function targetOf(e) {
    const path = typeof e.composedPath === "function" ? e.composedPath() : [];
    return path[0] || e.target;
  }
  function hasFocus(field) {
    try { return field.isConnected && field.matches(":focus") && document.hasFocus(); } catch (e) { return false; }
  }
  function activated() {
    const ua = navigator.userActivation;
    return !ua || ua.isActive;
  }

  // ---- filling --------------------------------------------------------------------------------------------
  function setValue(field, value) {
    quietUntil = performance.now() + 600;
    field.focus();
    // Through the browser's own setter, past any override the page put on the
    // element (React keeps one to track values), then the events frameworks
    // listen for: React, Vue and Angular all take the new value from these.
    const native = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, "value");
    if (native && native.set) native.set.call(field, value);
    else field.value = value;
    field.dispatchEvent(new InputEvent("input", { bubbles: true, composed: true, inputType: "insertReplacementText" }));
    field.dispatchEvent(new Event("change", { bubbles: true }));
  }

  async function pick(field, form, login, confirmed) {
    ZirahPanels.closeAnchored();
    if (form.kind === "username") {
      // The first step of a two-step sign-in: just the user name (no secret, no prompt).
      const r = await send({ type: "picked", login: login.id, confirmed });
      if (r && r.ok && field.isConnected) setValue(field, r.username);
      return;
    }
    // The keyring may ask for the login password now (its own prompt).
    const r = await send({ type: "fill", login: login.id, confirmed });
    if (!r || !r.ok || typeof r.password !== "string") return;
    // The page may have changed while the keyring asked.
    const anchor = form.current && form.current.isConnected ? form.current : field;
    const now = ZirahForms.analyze(anchor) || form;
    if (now.username && now.username.isConnected && r.username) setValue(now.username, r.username);
    const target = now.current && now.current.isConnected ? now.current : null;
    if (target) {
      setValue(target, r.password);
      filled.set(target, r.password);
    }
    r.password = "";
  }

  // ---- offering -------------------------------------------------------------------------------------------
  async function offer(field) {
    if (performance.now() < quietUntil || asking === field) return;
    const form = ZirahForms.analyze(field);
    if (!form) return;
    if (form.fresh.includes(field)) {
      if (!declined.has(field)) offerStrong(field, form);
      return;
    }
    const fillable = form.kind === "username" ? field === form.username
      : form.kind === "login" ? field === form.current || field === form.username
      : form.kind === "change" ? field === form.current : false;
    if (fillable) offerLogins(field, form);
  }

  async function offerLogins(field, form) {
    const token = ++showing;
    asking = field;
    // A passkey request as-you-type (navigator.credentials.get with mediation
    // "conditional") is waiting in the page: its passkeys go first in the list.
    const waitingKey = typeof ZirahPasskeys !== "undefined" ? ZirahPasskeys.conditional() : null;
    const r = await send(waitingKey ? { type: "logins", passkeys: true, rpId: waitingKey.rpId } : { type: "logins" });
    if (asking === field) asking = null;
    if (token !== showing || !r || !r.ok || !hasFocus(field)) return;
    const passkeys = waitingKey && Array.isArray(r.passkeys) ? r.passkeys : [];
    if (!r.locked && !(r.logins && r.logins.length) && !passkeys.length) return;   // nothing saved here: stay out of the way
    ZirahPanels.fillList({
      anchor: field, look: r.look, site: r.site, logins: r.logins || [], preferred: r.preferred,
      insecure: r.insecure, crossSite: r.crossSite, locked: r.locked, passkeys,
      // Picking a passkey answers the page's request; nothing is typed into the page.
      onPasskey: (key) => {
        ZirahPanels.closeAnchored();
        ZirahPasskeys.usePicked(key.id);
      },
      onPick: (login, confirmed) => pick(field, form, login, confirmed),
      onOpen: () => {
        ZirahPanels.closeAnchored();
        send({ type: "openPasswords" });
      },
      onUnlock: async () => {
        ZirahPanels.closeAnchored();
        const u = await send({ type: "unlock" });
        if (u && u.ok && u.allowed && field.isConnected) {
          quietUntil = performance.now() + 600;
          field.focus();
          offerLogins(field, ZirahForms.analyze(field) || form);
        }
      }
    });
  }

  async function offerStrong(field, form) {
    const token = ++showing;
    const max = field.maxLength >= 4 && field.maxLength <= 128 ? field.maxLength : undefined;
    asking = field;
    const r = await send({ type: "generate", maxLength: max });
    if (asking === field) asking = null;
    if (token !== showing || !r || !r.ok || typeof r.password !== "string" || !hasFocus(field)) return;
    let password = r.password;
    r.password = "";
    ZirahPanels.strong({
      anchor: field, look: r.look, password, change: form.kind === "change",
      onUse: () => {
        if (!password) return;
        const now = ZirahForms.analyze(field) || form;
        for (const f of now.fresh) {
          setValue(f, password);
          generated.add(f);
          declined.add(f);
        }
        if (now.fresh.length) lastTyped = now.fresh[0];
        password = "";
      },
      onOwn: () => {
        for (const f of form.fresh) declined.add(f);
        password = "";
      },
      onClose: () => { password = ""; }
    });
  }

  // ---- noticing a sign-in ---------------------------------------------------------------------------------
  /** What a form would sign in with: {username, password, kind}, or null if there's nothing to offer saving. */
  function collect(field) {
    const form = field && ZirahForms.analyze(field);
    if (!form || form.kind === "username") return null;
    let source, kind;
    if (form.fresh.length) {
      source = form.fresh[0];
      const repeat = form.fresh[1];
      if (repeat && repeat.value && repeat.value !== source.value) return null;   // the repeat doesn't match yet
      kind = form.current ? "change" : "signup";
    } else {
      source = form.current;
      kind = "login";
    }
    const password = source ? source.value : "";
    if (!password || password.length > 1024) return null;
    if (!typed.has(source) && !generated.has(source)) return null;
    if (filled.get(source) === password) return null;   // the saved one, as we filled it
    const username = form.username && form.username.value ? form.username.value.trim().slice(0, 512) : "";
    return { username, password, kind };
  }

  function userStep(field) {
    const form = field && field.isConnected && ZirahForms.analyze(field);
    if (form && form.kind === "username" && field.value.trim()) send({ type: "seen", username: field.value.trim().slice(0, 512) });
  }

  /** Enter in a field, or a press on a button: maybe a sign-in. */
  function maybeSigningIn() {
    if (lastUser && lastUser.isConnected) userStep(lastUser);
    if (!lastTyped || !lastTyped.isConnected) return;
    const c = collect(lastTyped);
    if (!c) return;
    send({ type: "candidate", ...c });
    // A sign-in that neither submits a form nor leaves the page (a script
    // sends it): the form going away within a few seconds says it worked.
    const field = lastTyped;
    if (watch) clearInterval(watch.timer);
    const started = performance.now();
    watch = {
      timer: setInterval(() => {
        if (!field.isConnected || !ZirahForms.visible(field)) {
          clearInterval(watch.timer);
          watch = null;
          submitted(c);
        } else if (performance.now() - started > 8000) {
          clearInterval(watch.timer);
          watch = null;
        }
      }, 300)
    };
  }

  function submitted(c) {
    if (!c) return;
    lastTyped = null;
    send({ type: "submitted", ...c });
  }

  // ---- events ---------------------------------------------------------------------------------------------
  document.addEventListener("focusin", (e) => {
    if (!e.isTrusted) return;
    const field = targetOf(e);
    if (!ZirahForms.isInput(field)) return;
    const open = ZirahPanels.anchored;
    if (open && open.anchor !== field) ZirahPanels.closeAnchored();
    // Tabbing in counts; focus a page moves by itself doesn't.
    if (activated()) offer(field);
  }, true);

  document.addEventListener("click", (e) => {
    if (!e.isTrusted || ZirahPanels.isOurs(e.target)) return;
    const t = targetOf(e);
    ZirahPanels.closeSave();
    if (ZirahForms.isInput(t) && (ZirahForms.isText(t) || ZirahForms.isPassword(t))) {
      const open = ZirahPanels.anchored;
      if (!open || open.anchor !== t) offer(t);
      return;
    }
    ZirahPanels.closeAnchored();
    if (t && t.closest && t.closest("button, input[type=submit], input[type=button], input[type=image], [role=button], a")) maybeSigningIn();
  }, true);

  document.addEventListener("keydown", (e) => {
    if (!e.isTrusted) return;
    const t = targetOf(e);
    const open = ZirahPanels.anchored;
    if (open && open.anchor === t && open.key(e)) {
      e.preventDefault();
      e.stopImmediatePropagation();
      return;
    }
    if (!ZirahForms.isInput(t)) return;
    if (e.key === "ArrowDown" && !open && !e.altKey && !e.ctrlKey && !e.metaKey) offer(t);
    if (e.key === "Enter") maybeSigningIn();
  }, true);

  document.addEventListener("input", (e) => {
    const t = targetOf(e);
    if (!e.isTrusted || !ZirahForms.isInput(t)) return;
    if (ZirahForms.isPassword(t)) {
      typed.add(t);
      lastTyped = t;
    } else if (ZirahForms.isText(t)) lastUser = t;
    const open = ZirahPanels.anchored;
    if (open && open.anchor === t) {
      if (open.kind === "fill" && !ZirahForms.isPassword(t)) open.filter(t.value);
      else open.close();
    }
  }, true);

  document.addEventListener("change", (e) => {
    const t = targetOf(e);
    if (!ZirahForms.isPassword(t) || !typed.has(t)) return;
    const c = collect(t);
    if (c) send({ type: "candidate", ...c });
  }, true);

  // A form submitted (by the person or by the page's script with requestSubmit).
  document.addEventListener("submit", (e) => {
    const form = targetOf(e);
    if (!form || form.localName !== "form") return;
    const field = lastTyped && lastTyped.isConnected && form.contains(lastTyped) ? lastTyped : null;
    if (lastUser && form.contains(lastUser)) userStep(lastUser);
    if (field) submitted(collect(field));
  }, true);

  // Leaving the page right after typing a password: the background decides
  // (it has also seen the navigation).
  window.addEventListener("pagehide", () => {
    if (lastTyped && lastTyped.isConnected) submitted(collect(lastTyped));
  }, true);

  let frame = 0;
  function reposition() {
    if (frame || !ZirahPanels.anchored) return;
    frame = requestAnimationFrame(() => {
      frame = 0;
      const open = ZirahPanels.anchored;
      if (open) open.reposition();
    });
  }
  window.addEventListener("scroll", reposition, true);
  window.addEventListener("resize", reposition, true);
  window.addEventListener("blur", () => ZirahPanels.closeAnchored());

  // ---- "Other ways… › Use the password" (the keyring's passkey sheet) -------------------------------------
  // The person chose the site's password instead of a passkey: open the fill
  // list under the page's sign-in field, as a click there would.
  function waitForFocus() {
    if (document.hasFocus()) return Promise.resolve();
    return new Promise((resolve) => {
      const done = () => { window.removeEventListener("focus", done, true); resolve(); };
      window.addEventListener("focus", done, true);
      setTimeout(done, 4000);
    });
  }
  globalThis.ZirahFill = {
    async offerHere() {
      await waitForFocus();
      for (const field of document.querySelectorAll("input")) {
        if (!ZirahForms.visible(field) || !(ZirahForms.isPassword(field) || ZirahForms.isText(field))) continue;
        const form = ZirahForms.analyze(field);
        if (!form || !(form.kind === "login" || form.kind === "username")) continue;
        if (field !== form.username && field !== form.current) continue;
        quietUntil = performance.now() + 600;
        field.focus();
        offerLogins(field, form);
        return;
      }
    }
  };

  // ---- "Save this password?" (top frame only) -------------------------------------------------------------
  if (isTop) {
    const showSave = (s) => {
      if (!s || typeof s.token !== "string") return;
      ZirahPanels.save({
        look: s.look, site: String(s.site || ""), username: String(s.username || ""), update: s.update === true,
        onAnswer: (answer) => send({ type: "saveAnswer", token: s.token, answer })
      });
    };
    api.runtime.onMessage.addListener((m) => {
      if (m && m.type === "showSave") showSave(m.save);
    });
    send({ type: "pendingSave" }).then((r) => { if (r && r.ok && r.save) showSave(r.save); });
  }
})();
