# Zirah Downloads for Firefox

Firefox hands big downloads over to Zirah Downloads, which fetches them,
checks them against a checksum from the page and carries on after a restart.
Everything else stays in Firefox as usual. Nothing leaves the computer: the
bridge has no network code; Downloads does the fetching.

```
downloads.onCreated ─▶ background page ──native port──▶ zirah-downloads-bridge ──session bus──▶ Zirah Downloads
                       (downloads@zirah)                 (/usr/libexec/zirah)                    (org.zirah.Downloads)
```

| Piece | Installed to | Job |
|---|---|---|
| `extension/` → `zirah-downloads.xpi` | `/usr/share/zirah/firefox/` | the add-on `downloads@zirah`, force-installed by `policies.json` (not in private windows) |
| `bridge/` → `zirah-downloads-bridge` | `/usr/libexec/zirah/` | Firefox's native-messaging host; calls Downloads on the session bus |
| `bridge/org.zirah.downloads.json.in` | `/usr/lib/mozilla/native-messaging-hosts/org.zirah.downloads.json` | tells Firefox where the bridge is, and that only `downloads@zirah` may start it |

Shared with `../passwords-firefox`: the theme reader (`bridge/look.cpp`) and
the theme table (`extension/look.js`, copied into the .xpi at build time), so
the panel looks like the Passwords panels.

## What is handed over

| Download | Where it goes |
|---|---|
| from a private window | Firefox, always |
| not http or https (`blob:`, `data:`, `file:`, `ftp:` …), or an address with a user name or password in it | Firefox |
| size known and **bigger than** Downloads' limit (20 MB unless the person changed it), handing over on | **Downloads** |
| size unknown when it starts | Firefox looks again for up to 3 s; known and big by then → Downloads (it starts from byte 0), else Firefox |
| the limit or smaller, or handing over off in Downloads, or Downloads can't be reached | Firefox |
| started by this add-on ("Keep in Firefox", or a restart after a failure) | Firefox |

The switch and the limit are Downloads' own (`FirefoxSettings()`), asked when
a download's size is known and kept for 30 s.

Whatever Firefox keeps is **marked** once it's finished (`downloads.onChanged`):
the bridge writes where it came from on the file itself, as extended
attributes (`../once/CONTRACT.md`), so Files shows a globe and the address, and
Zirah can ask before a program from the internet is opened. A page's own
script may have made the file (`blob:`): then only the page's site is known.
Private windows' downloads aren't marked: the add-on isn't there.

Handing over: while Firefox's copy carries on, the bridge sends Downloads the
address (and the final one after redirects, if different), the file name,
size, type, referrer, the page it came from, Firefox's user agent, the cookies
Firefox would send to those addresses (from the download's own cookie store,
so containers work), and a checksum found on the page. Only once Downloads has
accepted it is Firefox's copy cancelled (once) and erased from its list; if it
finished in Firefox meanwhile, Downloads is told to let go (`TakeBack`). If
the bridge is missing, Downloads is slow to start, declines or anything fails,
nothing was stopped: Firefox finishes its own copy, and nothing is started
again or left behind. (Until 3 Dec 2026 Firefox's copy was cancelled first
and started again after a failure: on a slow computer, Downloads taking 27 s
to start lost the hand-over, and the empty file Firefox reserves the name
with stayed, so the file came out as `name(1)`.) Downloads also takes over an
empty file of the same name that Firefox left when it stopped its copy.

Afterwards a panel in the page (top right, under the toolbar, in the Zirah
theme) says "Sent to Zirah Downloads", the file name, "3.1 GB · from
downloads.example.com", one line on why, and offers **Keep in Firefox**
(Downloads drops it with `TakeBack`, Firefox downloads it) and **Open
Downloads** (`Show()`). It closes after 12 s (not while the pointer is on
it) or on Escape. The toolbar button (the Downloads glyph, a ring of eight
pieces round a down arrow) lights up on the accent for those 12 s, which is
the only sign when the panel can't be shown (a download with no page, or a
page that takes no scripts); pressing it opens Downloads.

**The checksum** (`extension/checksum.js`, run in the page's tab): near the
link to the file (its table row, list item or paragraph, or the block right
after it) a 64-hex (SHA-256) or 128-hex (SHA-512) token; else a
`<hex>  <name>` line in a `pre`/`code` block (sha256sum, SHA256SUMS) or
`SHA256 (<name>) = <hex>` anywhere. Two different candidates, or a block that
also links to other downloads, count as none: a wrong checksum would make
Downloads call a good file damaged. The tab is the one showing the referrer
(or, when the referrer is just `https://site/`, a tab of that site), never a
private one.

## Why Manifest V2

As for Passwords: a persistent background page keeps one native port and one
bridge process for the whole session. The first call to Downloads may wait up
to 100 s while it starts (one call waits 25 s, about D-Bus's own limit for
starting a program; then the bridge waits for Downloads to appear on the bus
and asks again); an MV3 event page could be suspended under it.
The bridge starts with Firefox (`hello`, for the theme of the toolbar
button); Downloads is only started by D-Bus when a download needs its settings.

## The message protocol (version 1)

Firefox's framing on the bridge's stdin and stdout: a 32-bit length in the
machine's byte order, then that many bytes of UTF-8 JSON. Requests from the
add-on are at most **256 KiB** (longer ones are skipped unread and answered
with `tooLarge`, id 0); replies are well under Firefox's 1 MiB limit. At
most **16** requests wait for an answer at once (more: `busy`).

Request: `{"v": 1, "id": <whole number 1 … 2^53−1>, "type": "<type>", …fields}`
Reply: `{"v": 1, "id": <same>, "ok": true, …result}` or
`{"v": 1, "id": <same, or 0 when unreadable>, "ok": false, "error": "<code>"}`.
Replies can come in any order. Unknown keys, wrong types and missing fields
are `badRequest` (nothing reaches Downloads); a different `v` is `badVersion`.

| type | fields | reply | D-Bus |
|---|---|---|---|
| `hello` | – | `protocol`, `version`, `look` | none (doesn't start Downloads) |
| `settings` | – | `enabled` (bool), `minBytes` (number) | `FirefoxSettings()` |
| `handOver` | `url`, `filename`, `size`; optional `finalUrl`, `mime`, `referrer`, `page`, `userAgent`, `cookies`, `checksum` | `status`: `"accepted"` with `download` (Downloads' id), or `"declined"` | `HandOver(a{sv}) → (ss)` |
| `takeBack` | `download` | `taken` (bool) | `TakeBack(s) → b` |
| `show` | – | – | `Show()` |
| `mark` | `path`; optional `url`, `page` | `marked` (bool) | none (the bridge marks the file itself) |

Event from the bridge: `{"v": 1, "event": "theme", "look": {theme, accent, uiFont, textSize, reduceMotion}}`
when `~/.config/zirah/shell.json` changes.

Field rules:

* `url` (required; optional in `mark`), `finalUrl`, `referrer`, `page`: `http://` or `https://`
  (lower case, as the browser writes them), printable ASCII without spaces, a
  host, no user name or password, at most 16384 characters; the optional ones
  may be `""`.
* `filename`: one name, 1–255 UTF-8 bytes, no `/`, not `.` or `..`, no control
  characters, no text-direction characters (U+202A–202E, U+2066–2069,
  U+200E/F, U+061C); the add-on replaces those with `_`.
* `path` (mark): a whole path to a file, at most 4096 UTF-8 bytes, no control
  characters. The bridge opens it without following a link and marks it only
  when it's a regular file of the person's own with no other name (hard
  link), written in the last 5 minutes, whose real place is inside their home
  and in no hidden folder; anything else answers `marked: false`, as does a
  disk that can't keep attributes. The addresses are written without what's
  after the `?` (signed links carry keys there), and who saved it is the
  browser the bridge was started for ("Firefox", "Microsoft Edge"…), not
  something a message can say.
* `size`: a whole number from −1 (unknown) to 2^53−1.
* `mime`: at most 255 printable ASCII characters. `userAgent`: at most 1024.
* `checksum`: `""`, `sha256:` + 64 or `sha512:` + 128 lower-case hex digits.
* `cookies`: at most 200 objects with exactly `name` (≤ 4096, no `;` `=` or
  control characters, may be empty), `value` (≤ 4096, no `;` or control
  characters), `domain` (`.`? then letters, digits, `. _ : [ ] -`, ≤ 255),
  `path` (starts with `/`, ≤ 1024, no `;` or controls), `secure`, `httpOnly`,
  `hostOnly` (bools) and `expires` (whole Unix seconds, 0 for a session
  cookie). The add-on also keeps the total under 64 KiB and leaves out
  cookies it can't send as they are.
* `download` (takeBack): 1–256 printable ASCII characters without spaces.

Error codes: `badRequest`, `badVersion`, `unknownType`, `tooLarge`, `busy`,
`unavailable` (Downloads isn't on the bus, couldn't be started, or didn't
answer within 100 s), `failed` (Downloads answered an error, `"error"`, or
something malformed).

**What Downloads gets** (`HandOver`'s `a{sv}`): every key, always — `url`,
`finalUrl`, `filename`, `mime`, `referrer`, `page`, `userAgent`, `checksum`
as `s` (`""` when not known), `size` as `x` (−1 unknown), `cookies` as
`aa{sv}` (each `name`, `value`, `domain`, `path` `s`; `secure`, `httpOnly`,
`hostOnly` `b`; `expires` `x`), `checksumSource` `s`: `"page"` when
`checksum` isn't empty, else `""`, and `deadline` `x`: when the bridge stops
waiting for this call (ms since the epoch, a little before its timeout).
Downloads declines a hand-over it gets after that, since Firefox kept its own
copy.

Between the panel and the background page: `keep {token}` and `open`; the
background sends the panel `downloadsPanel {token, look, name, size, from,
limit}`. No addresses or cookies go into the page.

## Security reasoning

**Who may hand over.** Downloads takes a hand-over only from
`/usr/libexec/zirah/zirah-downloads-bridge` whose parent is Firefox
(`/usr/lib/firefox-esr/firefox-esr`). So the bridge makes the D-Bus calls
itself (no helper in between), stays dumpable (another process of the same
user can't read `/proc/PID/exe` of one that isn't), refuses to run unless its
own parent is Firefox (it accepts `… (deleted)` after Firefox was updated
while running; Downloads may want to as well), runs only for the add-on id
Firefox passes, and exits when the add-on disconnects. Only the test build
(`zirah-downloads-bridge-test`, never installed) can be told another parent.

**What the page sees.** Nothing of the hand-over but the panel: a closed
shadow root, styles only through the CSSOM (no `<style>`, so a page's CSP
can't block or report them), text only through `textContent`, events stopped
at the host, the top layer. "Keep in Firefox" carries a random token that the
background accepts once, only from that tab's top frame ("Open Downloads"
only opens the app). Only trusted clicks
count, and not in the first 400 ms. The checksum search runs in the page's
script world but only reads; its answer is checked against the exact
`sha256:`/`sha512:` shape before use.

**Cookies.** Read by the background page from Firefox (the download's cookie
store; with first-party isolation, the page's own site's), sent to the
bridge, passed to Downloads and nowhere else. The bridge logs nothing
(Firefox shows a host's stderr in its console), makes no core files, and
wipes the bytes of every message once handled.

**Marking files.** A message can only put a "came from the internet" note on a
file just written in the home folder, which at worst makes Zirah ask before
opening it. Nothing can be taken off a file or written into it, and nothing is
read from it.

**Private windows.** Their downloads are never touched, their tabs never
read, and the add-on isn't allowed in them (`private_browsing: false`).

### Limits, honestly

* JavaScript strings and Qt's JSON and D-Bus containers can't be wiped: cookie
  values live in the background page and the bridge until collected.
* Downloads fetches the file again from the start, with the cookies and
  referrer but not the original request's body: a download that came from a
  form (POST) or a one-time link may fail in Downloads; "Keep in Firefox"
  then starts a fresh GET in Firefox, which can't send a Referer either.
* A cookie Firefox holds in a partition is found only when there are no
  unpartitioned ones (a download from another site's frame); other
  arrangements of partitioned cookies aren't covered.
* Other programs of the same user aren't kept out: one could put its own
  `~/.mozilla/native-messaging-hosts/org.zirah.downloads.json` in front of
  the system one; Downloads' check of the caller's program stops that one
  from handing anything over.
* A page can cover or remove the panel (it owns the DOM around the host).

## In Chrome, Edge, Brave and Chromium

The same `extension/` files also make a Manifest V3 extension for the
Chrome-type browsers from the Zirah Store: `manifest.chrome.json` and
`chrome-background.js` (a service worker that loads `background.js`).
`background.js` uses `browser.*` in Firefox and `chrome.*` there; the Firefox
add-on is unchanged. In those browsers the bridge runs with `--browser <id>
<origin>` on a socket, started by `zirah-browser-host`, and tells Downloads which
browser it speaks for. See `../browser-helpers/README.md`. When the shared
files change, raise `manifest.chrome.json`'s version (Chrome updates only to a
higher one). The Firefox add-on's version (`manifest.json`) too: Firefox
installs the .xpi again only when its version isn't the one it has. `mark`
came with 1.1 (1.1.0 there); an older bridge answers it with `unknownType`,
and the file just isn't marked. Chrome-type browsers write
`user.xdg.origin.url` themselves; `mark` adds the rest.

## Building and testing

```
cmake -S src -B /var/tmp/ferrix-dev-dlff -G Ninja -DZIRAH_ONLY="downloads-firefox"
src/downloads-firefox/tests/run-bridge-tests.sh /var/tmp/ferrix-dev-dlff
node src/downloads-firefox/tests/background-test.mjs
```

* `tests/bridge_test.py` (via `run-bridge-tests.sh`, on Linux): the test
  bridge against `zirah-downloads-fake` (a stand-in Downloads, built from
  `tests/fake-downloads.cpp`) on the test's own session bus, where it is
  D-Bus-activated by the first call. Every message type and its D-Bus call
  with types, the caller as Downloads sees it (the bridge's own pid and
  program, Firefox's as parent), declined/error/odd answers, malformed and
  oversized messages, split and joined frames, `busy`, a slow and a missing
  Downloads, theme events, nothing on stderr, no core files, and that the
  installed bridge refuses to run under anything but Firefox and has no test
  hooks.
* `tests/background-test.mjs` (node, any system): the add-on's rules with a
  stand-in browser and bridge, and the checksum finder on every case in
  `tests/checksum-test.html`.
* `tests/checksum-test.html`, `tests/panel-test.html`: open in a browser to
  run the checksum cases, and to see the panel in each theme.

What these can't show is Firefox itself: the add-on has not been loaded in
Firefox by these tests.
