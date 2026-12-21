// Passkeys for web pages: answers navigator.credentials.create() and .get()
// for "publicKey" requests with passkeys kept in Zirah Passwords.
//
// This one script runs in the page's own world (manifest "world": "MAIN"),
// because only there can it stand in for navigator.credentials. It holds
// nothing secret and decides nothing: it turns the page's request into plain
// JSON, passes it to the add-on's content script (passkeys.js, in the
// add-on's own world) and turns the answer back into the objects the page
// expects. Where a request comes from is decided by the add-on's background
// page from Firefox's own record of the frame, never by anything here, and
// what is signed is built by the keyring. A page that meddles with this
// script can only spoil its own sign-in.
//
// Anything Zirah doesn't answer goes to Firefox's own WebAuthn, unchanged:
// security keys, forms from another site, requests the keyring refuses, and
// "Other ways… › Use a security key".
"use strict";

(() => {
  // The page's world only: in the add-on's world `browser` is there (and
  // standing in for navigator.credentials there would change nothing).
  if (typeof browser !== "undefined" && browser && browser.runtime && browser.runtime.id) return;
  const Container = window.CredentialsContainer;
  const PKC = window.PublicKeyCredential;
  if (!Container || !PKC || !navigator.credentials || window.isSecureContext !== true) return;

  const REQUEST = "zirah-passkey-request", REPLY = "zirah-passkey-reply";
  const nativeCreate = Container.prototype.create;
  const nativeGet = Container.prototype.get;
  const nativeCapabilities = typeof PKC.getClientCapabilities === "function" ? PKC.getClientCapabilities : null;
  const AttestationResponse = window.AuthenticatorAttestationResponse;
  const AssertionResponse = window.AuthenticatorAssertionResponse;

  // ---- bytes -------------------------------------------------------------------------------------------
  function bytesOf(source, what) {
    if (source instanceof ArrayBuffer) return new Uint8Array(source.slice(0));
    if (ArrayBuffer.isView(source)) return new Uint8Array(source.buffer.slice(source.byteOffset, source.byteOffset + source.byteLength));
    throw new TypeError(`${what} must be an ArrayBuffer or a view of one`);
  }
  function b64u(source, what) {
    const b = bytesOf(source, what);
    let s = "";
    for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode.apply(null, b.subarray(i, i + 0x8000));
    return btoa(s).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
  }
  function buffer(text) {
    const s = atob(String(text).replace(/-/g, "+").replace(/_/g, "/") + "===".slice((String(text).length + 3) % 4));
    const b = new Uint8Array(s.length);
    for (let i = 0; i < s.length; ++i) b[i] = s.charCodeAt(i);
    return b.buffer;
  }
  // Names go on the keyring's sheet: plain text, of a sensible length.
  function text(v) { return String(v == null ? "" : v).replace(/[\u0000-\u001f\u007f]/g, " ").trim().slice(0, 256); }
  function token() {
    const b = new Uint8Array(12);
    crypto.getRandomValues(b);
    return Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
  }

  // ---- talking to the add-on --------------------------------------------------------------------------
  const waiting = new Map();   // token → {resolve, reject}
  document.addEventListener(REPLY, (e) => {
    let m;
    try { m = typeof e.detail === "string" ? JSON.parse(e.detail) : null; } catch (x) { return; }
    const w = m && waiting.get(m.id);
    if (!w) return;
    waiting.delete(m.id);
    if (m.ok === true) w.resolve(m.credential);
    else w.reject(m.error || "failed");
  });

  function send(message) {
    document.dispatchEvent(new CustomEvent(REQUEST, { detail: JSON.stringify(message) }));
  }

  /** The add-on's answer: the credential, or an error code (rejected with the code). */
  function ask(kind, request, signal) {
    return new Promise((resolve, reject) => {
      const id = token();
      if (signal && signal.aborted) {
        reject({ abort: signal.reason });
        return;
      }
      waiting.set(id, { resolve, reject });
      if (signal) {
        signal.addEventListener("abort", () => {
          if (!waiting.has(id)) return;
          waiting.delete(id);
          send({ id, kind: "cancel" });
          reject({ abort: signal.reason });
        }, { once: true });
      }
      send({ id, kind, request });
    });
  }

  // What the page gets when Zirah answers no (the same errors Firefox gives).
  function domError(code) {
    if (code === "exists") return new DOMException("The authenticator already has a credential for this account.", "InvalidStateError");
    return new DOMException("The operation either timed out or was not allowed.", "NotAllowedError");
  }
  // Codes after which Firefox's own WebAuthn takes the request, as if Zirah weren't there.
  const HAND_BACK = new Set(["useBrowser", "notSupported", "notFound", "badSite", "notHere", "unavailable", "badRequest", "invalid"]);

  async function focused() {
    // Firefox's own code wants the page focused; the keyring's sheet had the keyboard a moment ago.
    if (document.hasFocus()) return;
    await new Promise((resolve) => {
      const done = () => { window.removeEventListener("focus", done, true); resolve(); };
      window.addEventListener("focus", done, true);
      setTimeout(done, 4000);
    });
  }

  function failed(code, signal, handBack) {
    if (code && typeof code === "object" && "abort" in code)
      return Promise.reject(code.abort !== undefined ? code.abort : new DOMException("The operation was aborted.", "AbortError"));
    if (HAND_BACK.has(code)) return focused().then(handBack);
    return Promise.reject(domError(code));
  }

  // ---- what the page gets back ------------------------------------------------------------------------
  function json(o) {
    const out = {};
    for (const [k, v] of Object.entries(o)) if (v !== undefined) out[k] = v;
    return out;
  }

  function registration(c, wantsCredProps) {
    const extensions = wantsCredProps ? { credProps: { rk: true } } : {};
    const response = {
      clientDataJSON: buffer(c.clientDataJSON),
      attestationObject: buffer(c.attestationObject),
      getAuthenticatorData: () => buffer(c.authenticatorData),
      getPublicKey: () => buffer(c.publicKey),
      getPublicKeyAlgorithm: () => c.alg,
      getTransports: () => ["internal"]
    };
    if (AttestationResponse) Object.setPrototypeOf(response, AttestationResponse.prototype);
    const credential = {
      id: c.credentialId,
      rawId: buffer(c.credentialId),
      type: "public-key",
      authenticatorAttachment: "platform",
      response,
      getClientExtensionResults: () => JSON.parse(JSON.stringify(extensions)),
      toJSON: () => json({
        id: c.credentialId, rawId: c.credentialId, type: "public-key", authenticatorAttachment: "platform",
        clientExtensionResults: extensions,
        response: {
          clientDataJSON: c.clientDataJSON, attestationObject: c.attestationObject, authenticatorData: c.authenticatorData,
          publicKey: c.publicKey, publicKeyAlgorithm: c.alg, transports: ["internal"]
        }
      })
    };
    Object.setPrototypeOf(credential, PKC.prototype);
    return credential;
  }

  function assertion(c) {
    const response = {
      clientDataJSON: buffer(c.clientDataJSON),
      authenticatorData: buffer(c.authenticatorData),
      signature: buffer(c.signature),
      userHandle: c.userHandle ? buffer(c.userHandle) : null
    };
    if (AssertionResponse) Object.setPrototypeOf(response, AssertionResponse.prototype);
    const credential = {
      id: c.credentialId,
      rawId: buffer(c.credentialId),
      type: "public-key",
      authenticatorAttachment: "platform",
      response,
      getClientExtensionResults: () => ({}),
      toJSON: () => json({
        id: c.credentialId, rawId: c.credentialId, type: "public-key", authenticatorAttachment: "platform",
        clientExtensionResults: {},
        response: { clientDataJSON: c.clientDataJSON, authenticatorData: c.authenticatorData, signature: c.signature,
                    userHandle: c.userHandle || undefined }
      })
    };
    Object.setPrototypeOf(credential, PKC.prototype);
    return credential;
  }

  // ---- the stand-ins ------------------------------------------------------------------------------------
  function create(options) {
    const pk = options && typeof options === "object" ? options.publicKey : undefined;
    // Passwords and federated credentials, or no passkey asked for: Firefox's own.
    if (!pk || typeof pk !== "object") return nativeCreate.apply(this, arguments);
    const self = this, args = arguments;
    const handBack = () => nativeCreate.apply(self, args);
    const sel = pk.authenticatorSelection || {};
    // The site wants a security key: Firefox asks the key.
    if (sel.authenticatorAttachment === "cross-platform") return handBack();
    let request;
    try {
      if (!pk.user || !pk.rp) throw new TypeError("publicKey.rp and publicKey.user are required");
      request = {
        rpId: pk.rp.id === undefined ? undefined : String(pk.rp.id),
        rpName: text(pk.rp.name),
        userId: b64u(pk.user.id, "user.id"),
        userName: text(pk.user.name),
        userDisplayName: text(pk.user.displayName),
        challenge: b64u(pk.challenge, "challenge"),
        algs: Array.isArray(pk.pubKeyCredParams)
          ? pk.pubKeyCredParams.filter((p) => p && p.type === "public-key").map((p) => Number(p.alg)).filter(Number.isInteger).slice(0, 32)
          : undefined,
        exclude: Array.isArray(pk.excludeCredentials)
          ? pk.excludeCredentials.filter((c) => c && c.type === "public-key").slice(0, 64).map((c) => b64u(c.id, "excludeCredentials id"))
          : undefined
      };
    } catch (e) {
      // Malformed for us: Firefox gives the page the right error.
      return handBack();
    }
    const wantsCredProps = !!(pk.extensions && pk.extensions.credProps);
    return ask("create", request, options.signal).then((c) => registration(c, wantsCredProps), (code) => failed(code, options.signal, handBack));
  }

  function get(options) {
    const pk = options && typeof options === "object" ? options.publicKey : undefined;
    if (!pk || typeof pk !== "object") return nativeGet.apply(this, arguments);
    const self = this, args = arguments;
    const handBack = () => nativeGet.apply(self, args);
    // "silent" never shows anything: there is nothing Zirah could answer without a question.
    if (options.mediation === "silent") return handBack();
    let request;
    try {
      request = {
        rpId: pk.rpId === undefined ? undefined : String(pk.rpId),
        challenge: b64u(pk.challenge, "challenge"),
        allow: Array.isArray(pk.allowCredentials)
          ? pk.allowCredentials.filter((c) => c && c.type === "public-key").slice(0, 64).map((c) => b64u(c.id, "allowCredentials id"))
          : undefined,
        mediation: options.mediation === "conditional" ? "conditional" : "modal"
      };
    } catch (e) {
      return handBack();
    }
    return ask("get", request, options.signal).then(assertion, (code) => failed(code, options.signal, handBack));
  }

  function method(owner, name, fn) {
    Object.defineProperty(owner, name, { value: fn, writable: true, configurable: true, enumerable: false });
  }
  method(Container.prototype, "create", function create_(options) { return create.apply(this, arguments); });
  method(Container.prototype, "get", function get_(options) { return get.apply(this, arguments); });
  // Sites offer "Create a passkey" and the user-name field's passkey list only when these say yes.
  method(PKC, "isUserVerifyingPlatformAuthenticatorAvailable", function isUserVerifyingPlatformAuthenticatorAvailable() {
    return Promise.resolve(true);
  });
  method(PKC, "isConditionalMediationAvailable", function isConditionalMediationAvailable() { return Promise.resolve(true); });
  if (nativeCapabilities) {
    method(PKC, "getClientCapabilities", function getClientCapabilities() {
      return Promise.resolve(nativeCapabilities.call(PKC)).catch(() => ({})).then((c) => Object.assign({}, c, {
        conditionalGet: true, passkeyPlatformAuthenticator: true, userVerifyingPlatformAuthenticator: true, hybridTransport: false
      }));
    });
  }
})();
