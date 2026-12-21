# Zirah Passwords for Firefox

Firefox fills, saves and makes passwords from the Zirah keyring, the way
Safari does with macOS Passwords. Firefox's own password manager is turned
off. Nothing leaves the computer: the bridge has no network code, and there
are no breach lookups.

```
web page ─ content script ──runtime.sendMessage──▶ background page ──native port──▶ zirah-passwords-bridge ──D-Bus──▶ zirah-keyring
           (look, forms, panels)                  (passwords@zirah)                 (/usr/libexec/zirah)                 (and its prompt)
```

| Piece | Installed to | Job |
|---|---|---|
| `extension/` → `zirah-passwords.xpi` | `/usr/share/zirah/firefox/` | the add-on `passwords@zirah`, force-installed by `policies.json` |
| `bridge/` → `zirah-passwords-bridge` | `/usr/libexec/zirah/` | Firefox's native-messaging host; talks to the keyring through `zirah-keyring-client` |
| `bridge/org.zirah.passwords.json.in` | `/usr/lib/mozilla/native-messaging-hosts/org.zirah.passwords.json` | tells Firefox where the bridge is, and that only `passwords@zirah` may start it |

It also answers websites' passkey requests (`navigator.credentials.create()`
and `.get()` for `publicKey`), with passkeys the keyring makes, keeps and
signs with; see [Passkeys](#passkeys).

The add-on draws three things in the page, in the current Zirah theme: the
**fill list** under a user name or password field, the **strong password**
offer on new-password fields, and the **save** panel after signing in with a
password Passwords doesn't know ("Update password" when the user name is
saved with another one). The "Ask again", "Unlock" and "App access" prompts
are the keyring's own; the bridge only causes them.

## Why Manifest V2

Firefox ESR 128 and later support both. MV2 is used because its persistent
background page keeps one native port (one bridge process, one keyring
session) for the whole browser session. An MV3 event page can be suspended
after 30 idle seconds; a fill that waits on the keyring's prompt can take up
to three minutes, and a suspended page would drop the port and the answer.
Mozilla has said MV2 stays supported in Firefox. Everything else the add-on
uses (content scripts in all frames, `nativeMessaging`, `webNavigation`) is
the same in both, so moving to MV3 later means changing the background page
into an event page that reconnects on demand.

## The message protocol (version 1)

Firefox's framing on the bridge's stdin and stdout: a 32-bit length in the
machine's byte order, then that many bytes of UTF-8 JSON. Requests from the
add-on are at most 64 KiB (longer ones are skipped unread and answered with
`tooLarge`); replies are well under Firefox's 1 MiB limit.

Request: `{"v": 1, "id": <whole number 1 … 2^53−1>, "type": "<type>", …fields}`
Reply: `{"v": 1, "id": <same>, "ok": true, …result}` or
`{"v": 1, "id": <same, or 0 when unreadable>, "ok": false, "error": "<code>"}`.
Replies can come in any order (a fill may wait on a prompt while other
requests are answered). Unknown keys, wrong types, and missing fields are
`badRequest`; a different `v` is `badVersion`.

| type | fields | reply | notes |
|---|---|---|---|
| `hello` | – | `protocol`, `version`, `keyring {available, exists, unlocked, canPrompt}`, `look` | |
| `theme` | – | `look` | |
| `logins` | `origin` | `logins: [{id, username, title, site, match, lastUsed}]` | no secrets, no prompt |
| `fill` | `origin`, `login` | `username`, `password` | the keyring's re-ask without grace; only a login the keyring lists for `origin` |
| `markUsed` | `origin`, `login` | – | same check as `fill` |
| `checkSave` | `origin`, `username`, `password` | `state` (`new`, `update`, `same`, `never`), `login` for same/update | no prompt |
| `save` | `origin`, `username`, `password`, `title`? | `result`, `login` | only when `checkSave` says `new` (else `stale`); never prompts |
| `update` | `origin`, `username`, `password` | `result`, `login` | only when `checkSave` says `update` (else `stale`); the keyring's re-ask |
| `neverSave` | `origin` | – | "Never for this site" |
| `generate` | `maxLength`? (4–128) | `password` | the keyring's strong style; letters and digits of `maxLength` when a field allows fewer than 20 |
| `unlock` | – | `allowed` | the keyring's Unlock prompt when the login keyring is locked |
| `openPasswords` | – | – | starts `/usr/bin/zirah-passwords` as a user service; `unavailable` if it isn't installed |
| `passkeys` | `origin`, `rpId`? | `passkeys: [{id, username, title, displayName, lastUsed}]` | for the fill list; no secrets, no prompt |
| `passkeyCreate` | `origin`, `crossOrigin`?, `topOrigin`?, `rpId`?, `rpName`?, `userId`, `userName`?, `userDisplayName`?, `challenge`, `algs`?, `exclude`?, `token`? | `credential: {credentialId, clientDataJSON, attestationObject, authenticatorData, publicKey, alg, userName}` | the keyring's Save sheet (always asks the login password) |
| `passkeyGet` | `origin`, `crossOrigin`?, `topOrigin`?, `rpId`?, `challenge`, `allow`?, `mediation`? (`modal`, `conditional`), `picked`?, `token`? | `credential: {credentialId, clientDataJSON, authenticatorData, signature, userHandle, userName}` | the Sign in sheet; none for a pick within the five minutes |
| `passkeyCancel` | `token` | – | closes the sheet of a request the page gave up on |

Event from the bridge: `{"v": 1, "event": "theme", "look": {theme, accent, uiFont, textSize, reduceMotion}}`
when `~/.config/zirah/shell.json` changes.

Field rules: `origin` is exactly `http(s)://host[:port]` (no user info, path,
query or fragment, at most 2048 characters); `login` is `[A-Za-z0-9_]{1,128}`;
`username` at most 512 characters without control characters; `password`
1–1024 characters without NUL; `title` at most 256.

Passkey fields: binary values are base64url without padding (`challenge`,
`userId`, `picked` at most 2048 characters; `allow` and `exclude` at most 64
ids of 1400); `rpId` at most 253 characters; names at most 256; `algs` up to
32 whole numbers; `token` is `[A-Za-z0-9]{8,64}`.

Error codes: `badRequest`, `badVersion`, `unknownType`, `tooLarge`, `busy`
(more than 64 requests waiting), `notForSite`, `stale`, `locked`,
`cancelled` (the person said no in the prompt), `notFound`, `invalid`,
`unavailable` (no keyring on the bus, or no Passwords app), `failed`; for
passkeys also `badSite` (the RP ID isn't the page's), `notSupported` (no
ES256), `exists` (an excluded credential is here), `useBrowser` and
`usePassword` (the person's choice under "Other ways…").

Between the content script and the background page the messages are
`logins`, `fill {login, confirmed}`, `picked {login, confirmed}` (first step
of a two-step sign-in: user name only), `generate {maxLength}`,
`candidate`/`submitted {username, password, kind}`, `seen {username}`,
`pendingSave`, `saveAnswer {token, answer}`, `unlock`, `openPasswords`,
`theme`; the background sends `showSave` to a tab's top frame. None carries a
site.

## Security reasoning

**Where a site comes from.** Never from the page or the content script. The
background page takes it from `sender.url`, the browser's own record of the
frame that sent the message, and the top page's from `sender.tab.url`. The
content script sends no origin at all, and any `origin` in its messages is
ignored. Content scripts don't run in `about:`, `data:`, `blob:` or opaque
(sandboxed) documents, and messages from those are refused.

**What may be filled where.** The keyring decides which logins belong to a
site (one registrable domain: `github.com`'s login fills on
`gist.github.com`, never on `github.com.evil.example`). The background lets a
frame fill only a login that was listed to *that frame*, for *that origin*,
in the last ten minutes, and the bridge checks again with the keyring before
it asks for the secret. A frame always gets its own site's logins, never the
page's: an ad frame on github.com gets nothing of GitHub's. A sign-in form in
a frame from another site, and any http page (except `localhost`), fill only
after a "Fill anyway" in the panel, checked in the background, not only in
the page.

**When.** Nothing is filled when a page loads. Panels open only on a trusted
click, a Tab into a field (with user activation), or the down arrow; focus a
page moves by itself opens nothing. Only the person's pick fills, and a click
on a panel counts only if it is trusted and comes 400 ms or more after the
panel appeared.

**Where passwords travel.** The keyring's session encryption covers the bus.
The bridge sends a stored password only in a reply to `fill` (and a new one
in a reply to `generate`); those replies are written by hand into a buffer
that is wiped, never through a `QJsonObject`. Request bytes are wiped once
handled. A password typed at sign-in goes to the background page and stays
there until the person answers the save panel (at most three minutes); the
panel itself gets only the site, the user name and a token, never the
password, and its answer is the token and "save", "never" or "notNow". The
bridge logs nothing (Firefox shows a host's stderr in its console), makes no
core files, and has no network code.

**The panels.** A closed shadow root, so page scripts can't read the user
names or a shown password, and page styles don't apply. Styles are set only
through the CSSOM (`element.style`), never `<style>` elements or style
attributes, which a page's Content-Security-Policy could block and report to
the site. The host element's own styles are `!important` inline styles; it is
shown in the top layer (a manual popover) so z-index and transforms don't
hide it, and inside an open modal `<dialog>` so it isn't inert. Nothing in a
panel is selectable, and events on it stop at the host, so the page doesn't
see which row was pressed. Text goes in through `textContent` only.

**Who asks.** Firefox starts the bridge directly, and the bridge stays
dumpable, so the keyring names the caller from `/proc/PID/exe` and its parent:
"Firefox ESR wants to fill your password for fieldnote.example", with the
bridge's path in the prompt's details. Its five minutes of grace are the
bridge's (by executable), not every program's. Two fills in a row show one
prompt: the bridge asks the keyring one prompt at a time, so the second finds
the grace the first gave. The bridge exits when the add-on disconnects, and
only runs for the add-on id Firefox passes as its second argument.

**Theme values.** `shell.json` is read by the bridge (pages can't read files);
only known theme names, `#RRGGBB` accents, plain font family names and the
known text sizes get through, and the add-on checks them again before they
reach CSS.

### Limits, honestly

* JavaScript strings and Qt's JSON objects can't be wiped: a password in the
  background page or in a parsed request lives until it is collected. The
  keyring's own note about QString copies applies to the bridge too.
* A content script runs in the web page's process. A page that exploits the
  browser could read what the content script holds: the password it was just
  given to fill, or a typed one. That is true of every password manager add-on.
* Other programs running as the same user aren't kept out: one could put its
  own `~/.mozilla/native-messaging-hosts/org.zirah.passwords.json` in front
  of the system one (Firefox looks there first) and see typed passwords, or
  change the Firefox profile. The keyring's prompts still name the program
  that asks for stored passwords.
* A page can remove or cover the panels (it owns the DOM around the host), and
  inside a closed shadow root keyboard users reach the save panel's buttons by
  Tab only after the page's own fields.
* The "same site" test that decides whether a frame needs a confirmation is
  host-based (one host inside the other). It errs towards asking.

## Passkeys

```
page ── navigator.credentials ── passkeys-page.js ─CustomEvent─ passkeys.js ─runtime.sendMessage─ background ─ bridge ─ keyring
        (the page's world)        (stands in for it)            (add-on's world)                  (site from Firefox)        (Save / Sign in sheets, key, signature)
```

**What answers.** `passkeys-page.js` runs in the page's own world (manifest
`"world": "MAIN"`, Firefox 128 and later, MV2 included) at `document_start`,
in every frame, and replaces `CredentialsContainer.prototype.create` and
`.get` (and says yes to `isUserVerifyingPlatformAuthenticatorAvailable()` and
`isConditionalMediationAvailable()`). It holds nothing secret and decides
nothing: it turns the request into JSON (challenge, rpId, user, algorithms,
credential lists) and turns the answer into a `PublicKeyCredential` with the
real prototypes, `toJSON()`, `getPublicKey()` and the rest. `passkeys.js`
(the add-on's own world) copies only the known fields on to the background.
Requests without `publicKey`, `mediation: "silent"` and `cross-platform`
requests go straight to Firefox's own code.

**Where a request comes from.** As for passwords: the background takes the
origin from `sender.url` (the frame) and the top page's from
`sender.tab.url`; the page's word for it is never read. Only secure pages
(https, or localhost) and frames of the tab page's own site get an answer,
and only a tab in front may put up a sheet; everything else goes to
Firefox's own WebAuthn. The keyring checks the RP ID against that origin
again (the host or a domain it is under, never a public suffix, never an IP
address) and builds the client data itself from it, so what is signed always
names the page Firefox showed.

**The key.** Made by the keyring (P-256, ES256), kept as PKCS#8 in a secret
field of the item, sealed like every secret; no message ever carries it. The
answer is "none" attestation with a zero AAGUID, user present and verified,
a signature counter that is always 0 (as Apple's and Google's passkeys have
it: a copy moved with the locked export is never taken for a clone), a
discoverable credential (`credProps.rk` is true).

**The sheets.** The keyring's own prompt process draws them (Save, Sign in,
Other ways), so the login password is never typed into a page. Saving always
asks for it. Signing in follows the passwords' rule: the login password, then
not again for five minutes for Firefox; the Sign in sheet still shows to pick
the account, except when the person picked the passkey in the fill list,
which is the yes. "Other ways…" offers a security key (Firefox's own code
takes the request, unchanged), a phone ("Not yet": Firefox on Linux can't
sign in with a phone's QR code) and the site's password (the fill list opens
under its field).

**As you type.** A `get()` with `mediation: "conditional"` waits in
`passkeys.js`. When the person opens the fill list under a user name field,
the site's passkeys come first, marked with a key; only a trusted click on
one of them, offered to that frame for its own site in the last ten minutes,
answers the page.

Limits: as for passwords, a page that exploits the browser could read what
passes through the page's world (the challenge and the answer, never the
key). The stand-ins are ordinary functions a page can see and replace, which
only spoils that page's own sign-in. Phones (hybrid/caBLE) don't work, and
only ES256 keys are made (sites that take only RSA go to Firefox's code).

## In Chrome, Edge, Brave and Chromium

The same `extension/` files also make a Manifest V3 extension for the
Chrome-type browsers from the Zirah Store: `manifest.chrome.json` and
`chrome-background.js` (a service worker that loads `background.js`).
`background.js` uses `browser.*` in Firefox and `chrome.*` there; the Firefox
add-on is unchanged. In those browsers the bridge runs with `--browser <id>
<origin>` on a socket, started by `zirah-browser-host`, and tells the keyring which
browser it speaks for. See `../browser-helpers/README.md`. When the shared
files change, raise `manifest.chrome.json`'s version (Chrome updates only to a
higher one).

## Building and testing

In the build tree, next to the keyring (it links `zirah-keyring-client`):

```
cmake -S src -B /var/tmp/ferrix-dev-pwfx -G Ninja -DZIRAH_ONLY="keyring;passwords-firefox" -DZIRAH_KEYRING_PAM=OFF
src/passwords-firefox/tests/run-bridge-tests.sh /var/tmp/ferrix-dev-pwfx
```

* `tests/bridge_test.py` (via `run-bridge-tests.sh`): the bridge against the
  real keyring daemon on a private bus, with `zirah-keyring-tests` playing the
  prompt. Every message type, the re-ask and the grace, one prompt for two
  fills, cancel, update, never, a locked keyring, site matching, malformed,
  wrongly typed and oversized messages, split and joined frames, the exit on
  end of input, nothing on stderr, no core files, readable `/proc/PID/exe`,
  the prompt naming "Firefox" from the bridge's parent.
* `tests/background-test.mjs` (`node tests/background-test.mjs`): the
  background page's rules with a stand-in browser and bridge, passkeys
  included (sites from the sender, frames, background tabs, picks).
* `tests/site/fieldnote.py`: a made-up shop, `fieldnote.example`, over HTTPS
  with a test certificate, that registers and signs in with passkeys and
  checks every signature itself; and `otherfield.example`, which tries to use
  fieldnote.example's passkey. See the comment at its top.
* `tests/content-test.html`: form detection on many layouts (checked on load)
  and the panels by hand, in any browser; see the comment at its top.

What these can't show is Firefox itself: the add-on has not been loaded in
Firefox by these tests. See the lead's checklist for the image.
