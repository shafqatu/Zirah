// The page's side of passkeys, in node: passkeys-page.js (the page's world)
// and passkeys.js (the add-on's world) on one stand-in document, with a
// stand-in background page:
//   node tests/passkeys-test.mjs
// Checks the request that goes up (only known fields, base64url), the objects
// the page gets back (prototypes, ArrayBuffers, toJSON), requests as you type
// (only a pick answers them), aborts, errors, and that everything Zirah
// doesn't answer reaches Firefox's own code unchanged.
import { readFileSync } from "node:fs";
import { webcrypto } from "node:crypto";
import vm from "node:vm";

const dir = new URL("../extension/", import.meta.url);
let checks = 0, failures = 0;
function check(cond, what, detail) {
  checks++;
  if (!cond) { failures++; console.log("FAIL " + what + (detail !== undefined ? "\n     " + JSON.stringify(detail) : "")); }
}
const tick = () => new Promise((r) => setTimeout(r, 5));

// ---- the page's built-ins -------------------------------------------------------------------------------
class CredentialsContainer {}
const nativeCalls = [];
CredentialsContainer.prototype.create = function (o) { nativeCalls.push(["create", o]); return Promise.resolve("native-create"); };
CredentialsContainer.prototype.get = function (o) { nativeCalls.push(["get", o]); return Promise.resolve("native-get"); };
class PublicKeyCredential {}
PublicKeyCredential.isUserVerifyingPlatformAuthenticatorAvailable = () => Promise.resolve(false);
PublicKeyCredential.isConditionalMediationAvailable = () => Promise.resolve(false);
PublicKeyCredential.getClientCapabilities = () => Promise.resolve({ hybridTransport: true, relatedOrigins: true });
class AuthenticatorAttestationResponse {}
class AuthenticatorAssertionResponse {}

const document = new EventTarget();
document.hasFocus = () => true;
const window = new EventTarget();
Object.assign(window, { CredentialsContainer, PublicKeyCredential, AuthenticatorAttestationResponse, AuthenticatorAssertionResponse,
  isSecureContext: true, origin: "https://fieldnote.example" });
const navigator = { credentials: new CredentialsContainer() };

// ---- the add-on's background, standing in -------------------------------------------------------------------
const sent = [];
let answer = () => ({ ok: false, error: "failed" });
const browser = { runtime: { id: "passwords@zirah", sendMessage: async (m) => { sent.push(JSON.parse(JSON.stringify(m))); return answer(m); } } };

const common = { document, window, navigator, CustomEvent, DOMException, ArrayBuffer, Uint8Array, atob, btoa, crypto: webcrypto, setTimeout,
  clearTimeout, JSON, Promise, Object, Array, String, Number, Set, Map, Error, TypeError, console };
// The page's world: no `browser`.
const page = vm.createContext({ ...common, CredentialsContainer, PublicKeyCredential, AuthenticatorAttestationResponse, AuthenticatorAssertionResponse });
page.window = window;
vm.runInContext(readFileSync(new URL("passkeys-page.js", dir), "utf8"), page, { filename: "passkeys-page.js" });
// The add-on's world: `browser`, and the location of a secure page.
const addon = vm.createContext({ ...common, browser, location: { protocol: "https:" }, globalThis: undefined });
addon.globalThis = addon;
addon.window = window;
vm.runInContext(readFileSync(new URL("passkeys.js", dir), "utf8") + "\n;globalThis.ZirahPasskeys = ZirahPasskeys;", addon, { filename: "passkeys.js" });
const ZirahPasskeys = addon.ZirahPasskeys;

const b64u = (bytes) => Buffer.from(bytes).toString("base64url");
const bytesOf = (buf) => Buffer.from(new Uint8Array(buf));

// ---- the stand-ins are in place, and say yes ----------------------------------------------------------------
check(CredentialsContainer.prototype.create !== undefined && !nativeCalls.length, "create is replaced, nothing called yet");
check(await PublicKeyCredential.isUserVerifyingPlatformAuthenticatorAvailable() === true, "a platform authenticator: yes");
check(await PublicKeyCredential.isConditionalMediationAvailable() === true, "passkeys as you type: yes");
const caps = await PublicKeyCredential.getClientCapabilities();
check(caps.passkeyPlatformAuthenticator === true && caps.conditionalGet === true && caps.hybridTransport === false && caps.relatedOrigins === true,
      "capabilities: Firefox's, with ours on top", caps);

// ---- create ------------------------------------------------------------------------------------------------
const userId = new Uint8Array([1, 2, 3, 250]);
const challenge = new Uint8Array(32).fill(7);
const reg = { credentialId: "Y3JlZC0x", clientDataJSON: b64u(Buffer.from('{"type":"webauthn.create"}')), attestationObject: "o2NmbXQ",
              authenticatorData: "AAEC", publicKey: "MFkw", alg: -7 };
answer = () => ({ ok: true, credential: reg });
const options = { publicKey: { rp: { id: "fieldnote.example", name: "Fieldnote\nRoastery" }, user: { id: userId.buffer, name: "alex@example.com", displayName: "Alex" },
  challenge, pubKeyCredParams: [{ type: "public-key", alg: -7 }, { type: "public-key", alg: -257 }, { type: "password", alg: 1 }],
  excludeCredentials: [{ type: "public-key", id: new Uint8Array([9, 9]) }], extensions: { credProps: true } } };
let c = await navigator.credentials.create(options);
const up = sent.pop();
check(up.type === "passkeyCreate" && up.request.userId === b64u(userId) && up.request.challenge === b64u(challenge) && up.request.rpId === "fieldnote.example",
      "create: the request in base64url", up);
check(up.request.rpName === "Fieldnote Roastery" && JSON.stringify(up.request.algs) === "[-7,-257]" && up.request.exclude[0] === "CQk",
      "create: names without control characters, public-key algorithms only, the exclude list", up.request);
check(!("origin" in up.request) && /^[0-9a-f]{24}$/.test(up.request.token), "create: no origin from the page; a token for cancelling", up.request);
check(c instanceof PublicKeyCredential && c.response instanceof AuthenticatorAttestationResponse, "create: a PublicKeyCredential with the real prototypes");
check(c.id === "Y3JlZC0x" && bytesOf(c.rawId).toString() === "cred-1" && c.type === "public-key" && c.authenticatorAttachment === "platform", "create: id, rawId, type", c.id);
check(bytesOf(c.response.clientDataJSON).toString() === '{"type":"webauthn.create"}' && c.response.getPublicKeyAlgorithm() === -7
      && c.response.getTransports()[0] === "internal" && c.response.getPublicKey() instanceof ArrayBuffer, "create: the response's parts");
check(JSON.stringify(c.getClientExtensionResults()) === '{"credProps":{"rk":true}}', "create: credProps says discoverable");
const j = c.toJSON();
check(j.rawId === "Y3JlZC0x" && j.response.publicKeyAlgorithm === -7 && j.response.attestationObject === "o2NmbXQ", "create: toJSON", j);
check(!nativeCalls.length, "create: Firefox's own code wasn't asked");

// The site wants a security key; no publicKey; malformed: Firefox's own code, with the same options
nativeCalls.length = 0;
check(await navigator.credentials.create({ publicKey: { ...options.publicKey, authenticatorSelection: { authenticatorAttachment: "cross-platform" } } }) === "native-create",
      "cross-platform: Firefox's own code");
check(await navigator.credentials.create({ password: {} }) === "native-create", "no publicKey: Firefox's own code");
check(await navigator.credentials.create({ publicKey: { ...options.publicKey, challenge: "not bytes" } }) === "native-create", "malformed: Firefox gives the error");
check(nativeCalls.length === 3 && nativeCalls[0][1].publicKey.authenticatorSelection.authenticatorAttachment === "cross-platform", "the options reach Firefox unchanged");

// The answers that hand back, and the ones that don't
for (const [error, expect] of [["useBrowser", "native-create"], ["notSupported", "native-create"], ["notHere", "native-create"], ["unavailable", "native-create"],
                               ["cancelled", "NotAllowedError"], ["exists", "InvalidStateError"], ["notFocused", "NotAllowedError"], ["timeout", "NotAllowedError"]]) {
  answer = () => ({ ok: false, error });
  nativeCalls.length = 0;
  let got;
  try { got = await navigator.credentials.create(options); } catch (e) { got = e.name; }
  check(got === expect, `create, "${error}": ${expect}`, got);
}

// ---- get, modal ---------------------------------------------------------------------------------------------
const assertion = { credentialId: "Y3JlZC0x", clientDataJSON: "e30", authenticatorData: "AAEC", signature: "MEUC", userHandle: b64u(userId) };
answer = () => ({ ok: true, credential: assertion });
sent.length = 0;
c = await navigator.credentials.get({ publicKey: { challenge, rpId: "fieldnote.example", allowCredentials: [{ type: "public-key", id: new Uint8Array([1]) }] } });
check(sent[0].type === "passkeyGet" && sent[0].request.mediation === "modal" && sent[0].request.allow[0] === "AQ", "get: the request", sent[0]);
check(c instanceof PublicKeyCredential && c.response instanceof AuthenticatorAssertionResponse && bytesOf(c.response.userHandle).equals(Buffer.from(userId)),
      "get: an assertion with the user handle");
check(c.toJSON().response.signature === "MEUC" && JSON.stringify(c.getClientExtensionResults()) === "{}", "get: toJSON and extensions");
nativeCalls.length = 0;
answer = () => ({ ok: false, error: "notFound" });
check(await navigator.credentials.get({ publicKey: { challenge } }) === "native-get", "get: none here goes to Firefox (security keys)");
check(await navigator.credentials.get({ publicKey: { challenge }, mediation: "silent" }) === "native-get", "get: silent goes to Firefox");
answer = () => ({ ok: false, error: "usePassword" });
let got;
try { await navigator.credentials.get({ publicKey: { challenge } }); } catch (e) { got = e.name; }
check(got === "NotAllowedError", "get: Use the password → NotAllowedError (and the fill list)", got);

// ---- get, as you type: waits for a pick -------------------------------------------------------------------------
answer = () => ({ ok: true, credential: assertion });
sent.length = 0;
let done = null;
const first = navigator.credentials.get({ mediation: "conditional", publicKey: { challenge, rpId: "fieldnote.example" } }).catch((e) => e.name);
await tick();
check(!sent.length, "as you type: nothing asked yet", sent);
check(ZirahPasskeys.conditional() && ZirahPasskeys.conditional().rpId === "fieldnote.example", "as you type: the fill list knows a request waits");
// The page itself can't pick: an event claiming a pick is just another request
// (it takes the older one's place), and nothing is sent.
document.dispatchEvent(new CustomEvent("zirah-passkey-request", { detail: JSON.stringify({ id: "pagefake0001", kind: "get", request: { challenge: "AA", mediation: "conditional", picked: "Y3JlZC0x" } }) }));
await tick();
check(!sent.length && await first === "NotAllowedError", "as you type: a page's own 'pick' sends nothing", sent);
const pending = navigator.credentials.get({ mediation: "conditional", publicKey: { challenge, rpId: "fieldnote.example" } }).then((x) => { done = x; });
await tick();
ZirahPasskeys.usePicked("Y3JlZC0x");
await pending;
check(sent.length === 1 && sent[0].request.picked === "Y3JlZC0x" && sent[0].request.mediation === "conditional" && done instanceof PublicKeyCredential,
      "as you type: the pick answers the page", sent);

// ---- abort ---------------------------------------------------------------------------------------------------------
answer = () => new Promise(() => {});   // the sheet stays up
sent.length = 0;
const ac = new AbortController();
const aborted = navigator.credentials.get({ publicKey: { challenge }, signal: ac.signal }).catch((e) => e.name);
await tick();
ac.abort();
check(await aborted === "AbortError", "abort: AbortError");
await tick();
check(sent.some((m) => m.type === "passkeyCancel" && m.token === sent[0].request.token), "abort: the sheet is closed", sent);
const pre = new AbortController();
pre.abort();
check(await navigator.credentials.get({ publicKey: { challenge }, signal: pre.signal }).catch((e) => e.name) === "AbortError", "aborted before: AbortError");

console.log(`${checks} checks, ${failures} failed`);
process.exit(failures ? 1 : 0);
