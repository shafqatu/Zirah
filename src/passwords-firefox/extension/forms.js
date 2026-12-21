// Finding sign-in and sign-up forms. Nothing here runs by itself: content.js
// asks about the field the person just clicked or typed in, so fields added
// later (single-page apps, the second step of a two-step sign-in) are found
// the same way as fields that were there from the start, and nothing is
// scanned or filled when a page loads.
//
//   ZirahForms.analyze(field) → null or {
//     kind:     "login" | "signup" | "change" | "username" (the first step of a two-step sign-in)
//     scope:    the <form>, or the element around a form without one
//     username: the user name or email field, or null
//     current:  the password field to fill (login, change), or null
//     fresh:    new-password fields (sign-up: password and repeat; change: new and repeat)
//   }
"use strict";

var ZirahForms = (() => {
  const passwordish = new WeakSet();   // fields that were type=password (a "show password" button makes them text)
  const TEXT_TYPES = new Set(["text", "email", "tel"]);
  const USER_HINT = /user|e-?mail|login|logon|account|ident|handle|phone|mobile|member|benutzer|courriel|utilisateur|usuario|correo/i;
  // Never a user name, whatever else the field says...
  const NOT_USER = /search|query|captcha|coupon|promo|voucher|one.?time|otp\b|verification|2fa|totp/i;
  // ...and not one unless something says it is ("Email address" is).
  const OTHER_FIELD = /zip|postal|post.?code|city|street|address|code\b|first.?name|last.?name|full.?name/i;
  const CURRENT_HINT = /current|old|existing|previous|actuel|aktuell|alt/i;
  const SIGNUP = /sign.?up|register|registration|create.?(an?.?|your.?)?account|new.?account|join|enrol|get.?started|regist|inscri/i;
  const SIGNIN = /sign.?in|log.?in|login|log.?on|anmelden|connexion|iniciar/i;
  const NEXT = /\b(next|continue|weiter|suivant|siguiente|avanti)\b/i;
  const NOT_SIGNIN = /subscribe|newsletter|search|coupon|contact|feedback|comment/i;

  function isInput(el) { return !!el && el.localName === "input"; }
  function isPassword(el) {
    if (!isInput(el)) return false;
    if (el.type === "password") { passwordish.add(el); return true; }
    return el.type === "text" && passwordish.has(el);
  }
  function isText(el) { return isInput(el) && TEXT_TYPES.has(el.type) && !isPassword(el); }

  function visible(el) {
    if (!el || !el.isConnected) return false;
    const r = el.getBoundingClientRect();
    if (r.width < 4 || r.height < 4) return false;
    const cs = el.ownerDocument.defaultView.getComputedStyle(el);
    if (!cs || cs.display === "none" || cs.visibility !== "visible") return false;
    return parseFloat(cs.opacity) >= 0.05;
  }
  function usable(el) { return !el.disabled && !el.readOnly && visible(el); }

  function words(el) {
    const parts = [el.name, el.id, el.getAttribute("autocomplete"), el.getAttribute("placeholder"), el.getAttribute("aria-label")];
    try { for (const l of el.labels || []) parts.push(l.textContent); } catch (e) { /* no labels */ }
    return parts.filter(Boolean).join(" ").slice(0, 400);
  }
  function autocomplete(el) { return (el.getAttribute("autocomplete") || "").toLowerCase().split(/\s+/); }

  /** How much a text field looks like a user name or email field. */
  function userScore(el) {
    const ac = autocomplete(el);
    const w = words(el);
    if (ac.includes("one-time-code") || (NOT_USER.test(w) && !ac.includes("username"))) return -10;
    let s = 0;
    if (ac.includes("username")) s += 10;
    else if (ac.includes("email")) s += 8;
    if (el.type === "email") s += 6;
    if (USER_HINT.test(w)) s += 4;
    if (s === 0 && OTHER_FIELD.test(w)) return -10;
    return s;
  }

  function inputsIn(scope) {
    const list = scope.localName === "form" ? Array.from(scope.elements) : Array.from(scope.querySelectorAll("input"));
    return list.filter(isInput);
  }

  function hasPasswordField(node) {
    for (const el of node.querySelectorAll("input")) if (isPassword(el)) return true;
    return false;
  }

  /**
   * The form a field belongs to: its <form>, or for fields without one, the
   * nearest element around it that also holds a password field (or, for a
   * lone user name field, a button), never the whole page.
   */
  function scopeOf(field) {
    if (field.form) return field.form;
    // From a text field: up to the element that also holds a password field.
    // From a password field: up to the one that also holds a text field (its
    // user name), not as far.
    const fromPassword = isPassword(field);
    let node = field.parentElement, fallback = null;
    for (let depth = 0; node && depth < (fromPassword ? 5 : 8); depth++, node = node.parentElement) {
      if (node.localName === "body" || node.localName === "html") break;
      if (fromPassword ? hasOtherText(node, field) : hasPasswordField(node)) return node;
      if (!fallback && node.querySelector("button, input[type=submit], [role=button]")) fallback = node;
    }
    return fallback || field.parentElement || field;
  }

  function hasOtherText(node, field) {
    for (const el of node.querySelectorAll("input")) if (el !== field && isText(el) && visible(el)) return true;
    return false;
  }

  function buttonText(scope) {
    const out = [];
    for (const b of scope.querySelectorAll("button, input[type=submit], input[type=button], [role=button]")) {
      out.push(b.localName === "input" ? b.value : b.textContent);
      if (out.length >= 4) break;
    }
    return out.join(" ").replace(/\s+/g, " ").slice(0, 300);
  }

  function looksLikeSignup(scope) {
    const buttons = buttonText(scope);
    if (SIGNIN.test(buttons)) return false;
    const where = [scope.id, scope.getAttribute("name"), scope.getAttribute("action"), scope.getAttribute("class"),
                   scope.getAttribute("aria-label"), buttons, scope.ownerDocument.location.pathname].filter(Boolean).join(" ");
    return SIGNUP.test(where);
  }

  /** A lone user name field is the first step of a sign-in only when something says so. */
  function looksLikeUserStep(scope, field) {
    const buttons = buttonText(scope);
    const where = [scope.id, scope.getAttribute("name"), scope.getAttribute("action"), scope.getAttribute("class"),
                   scope.getAttribute("aria-label")].filter(Boolean).join(" ");
    if (NOT_SIGNIN.test(buttons) || NOT_SIGNIN.test(where)) return false;
    if (autocomplete(field).includes("username")) return true;
    return SIGNIN.test(buttons) || NEXT.test(buttons) || SIGNIN.test(where);
  }

  function before(a, b) { return !!(a.compareDocumentPosition(b) & 4); }   // a comes before b

  /** The user name field for a password field: the best-looking text field before it. */
  function usernameFor(texts, password) {
    const candidates = texts.filter((t) => before(t, password));
    let best = null, bestScore = 0;
    candidates.forEach((t) => {
      const s = userScore(t);
      if (s >= bestScore && s > 0) { best = t; bestScore = s; }
    });
    if (best) return best;
    const last = candidates[candidates.length - 1];
    return last && userScore(last) >= 0 ? last : null;
  }

  function analyze(field) {
    if (!isInput(field) || !usable(field)) return null;
    if (!isPassword(field) && !isText(field)) return null;
    const scope = scopeOf(field);
    const inputs = inputsIn(scope).filter(usable);
    if (!inputs.includes(field)) inputs.push(field);
    const passwords = inputs.filter(isPassword);
    const texts = inputs.filter(isText);

    if (passwords.length === 0) {
      // The first step of a two-step sign-in: one user name or email field.
      if (isText(field) && userScore(field) >= 4 && texts.length <= 2 && !looksLikeSignup(scope) && looksLikeUserStep(scope, field))
        return { kind: "username", scope, username: field, current: null, fresh: [] };
      return null;
    }

    let current = null, fresh = [];
    const cur = passwords.filter((p) => autocomplete(p).includes("current-password"));
    const nw = passwords.filter((p) => autocomplete(p).includes("new-password"));
    if (cur.length) { current = cur[0]; fresh = passwords.filter((p) => p !== current).slice(0, 2); }
    else if (nw.length) fresh = passwords.slice(0, 2);
    else if (passwords.length >= 3) { current = passwords[0]; fresh = passwords.slice(1, 3); }
    else if (passwords.length === 2) {
      if (CURRENT_HINT.test(words(passwords[0]))) { current = passwords[0]; fresh = [passwords[1]]; }
      else fresh = passwords;
    } else if (looksLikeSignup(scope)) fresh = passwords;
    else current = passwords[0];

    const first = current || fresh[0];
    const username = usernameFor(texts, first);
    const kind = fresh.length ? (current ? "change" : "signup") : "login";
    return { kind, scope, username, current, fresh };
  }

  return { analyze, isPassword, isText, isInput, visible, scopeOf };
})();
