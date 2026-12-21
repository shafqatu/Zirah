// Passkeys, the add-on's side in each page and frame (its own world): takes
// the requests passkeys-page.js passes up from the page, sends them to the
// background page, and passes the answers back down.
//
//  - Only these fields go on, copied one by one: rpId, rpName, the user's id
//    and names, the challenge, the algorithms, the credential lists and the
//    kind of request. Never a site: the background takes that from Firefox.
//  - A request "as you type" (mediation: "conditional") waits here until the
//    person picks a passkey in the fill list (content.js draws it under the
//    user name field). Only that pick, a trusted click on our own panel, can
//    say which passkey; nothing the page sends can.
"use strict";

var ZirahPasskeys = (() => {
  const off = { conditional: () => null, usePicked: () => {}, onConditional: null };
  if (window.origin === "null" || !/^https?:$/.test(location.protocol)) return off;
  const api = globalThis.browser || globalThis.chrome;
  const REQUEST = "zirah-passkey-request", REPLY = "zirah-passkey-reply";
  const TOKEN = /^[A-Za-z0-9]{8,64}$/;
  const B64 = /^[A-Za-z0-9_-]{1,2048}$/;

  let conditional = null;   // {id, request}: waiting for a pick in the fill list
  const open = new Set();    // ids sent to the background and not answered yet
  const self = {
    /** The request waiting for a pick in the fill list, if any: {rpId}. */
    conditional: () => (conditional ? { rpId: conditional.request.rpId || "" } : null),
    /** The person picked this passkey (credential id) in our fill list. */
    usePicked(id) {
      if (!conditional || typeof id !== "string" || !B64.test(id)) return;
      const { id: requestId, request } = conditional;
      conditional = null;
      send(requestId, "get", { ...request, picked: id });
    },
    /** content.js: a request as-you-type arrived (the field may already have the focus). */
    onConditional: null
  };

  function reply(id, message) {
    document.dispatchEvent(new CustomEvent(REPLY, { detail: JSON.stringify({ id, ...message }) }));
  }

  function str(v, max) { return typeof v === "string" && v.length <= max ? v : undefined; }
  function b64(v) { return typeof v === "string" && B64.test(v) ? v : undefined; }
  function b64List(v) {
    if (!Array.isArray(v)) return undefined;
    return v.slice(0, 64).filter((x) => typeof x === "string" && /^[A-Za-z0-9_-]{1,1400}$/.test(x));
  }

  /** The request as the background may see it: known fields only, checked. */
  function clean(kind, r, id) {
    if (!r || typeof r !== "object") return null;
    const out = { token: id, rpId: str(r.rpId, 253), challenge: b64(r.challenge) };
    if (!out.challenge) return null;
    if (kind === "create") {
      Object.assign(out, {
        rpName: str(r.rpName, 256), userId: b64(r.userId), userName: str(r.userName, 256), userDisplayName: str(r.userDisplayName, 256),
        algs: Array.isArray(r.algs) ? r.algs.filter(Number.isInteger).slice(0, 32) : undefined, exclude: b64List(r.exclude)
      });
      if (!out.userId) return null;
    } else {
      Object.assign(out, { allow: b64List(r.allow), mediation: r.mediation === "conditional" ? "conditional" : "modal" });
    }
    for (const k of Object.keys(out)) if (out[k] === undefined) delete out[k];
    return out;
  }

  async function send(id, kind, request) {
    open.add(id);
    let r;
    try {
      r = await api.runtime.sendMessage({ type: kind === "create" ? "passkeyCreate" : "passkeyGet", request });
    } catch (e) {
      r = { ok: false, error: "unavailable" };
    }
    if (!open.delete(id)) return;   // cancelled meanwhile
    if (r && r.ok && r.credential) reply(id, { ok: true, credential: r.credential });
    else {
      const error = r && typeof r.error === "string" ? r.error : "failed";
      reply(id, { ok: false, error });
      // "Other ways… › Use the password": the fill list under the page's sign-in field.
      if (error === "usePassword" && globalThis.ZirahFill) globalThis.ZirahFill.offerHere();
    }
  }

  document.addEventListener(REQUEST, (e) => {
    let m;
    try { m = typeof e.detail === "string" && e.detail.length <= 200000 ? JSON.parse(e.detail) : null; } catch (x) { return; }
    if (!m || typeof m.id !== "string" || !TOKEN.test(m.id)) return;
    if (m.kind === "cancel") {
      if (conditional && conditional.id === m.id) conditional = null;
      if (open.delete(m.id)) api.runtime.sendMessage({ type: "passkeyCancel", token: m.id }).catch(() => {});
      return;
    }
    if (m.kind !== "create" && m.kind !== "get") return;
    const request = clean(m.kind, m.request, m.id);
    if (!request) {
      reply(m.id, { ok: false, error: "badRequest" });
      return;
    }
    if (m.kind === "get" && request.mediation === "conditional") {
      // One at a time: a newer request as-you-type takes the place of the older.
      if (conditional) reply(conditional.id, { ok: false, error: "cancelled" });
      conditional = { id: m.id, request };
      if (self.onConditional) self.onConditional();
      return;
    }
    send(m.id, m.kind, request);
  }, true);

  return self;
})();
