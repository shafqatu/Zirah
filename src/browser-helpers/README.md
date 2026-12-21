# Zirah Passwords and Downloads in Chrome-type browsers

Zirah Passwords and Zirah Downloads also work in the Chrome-type browsers people
can choose from the Zirah Store: Flathub's **Google Chrome** (`com.google.Chrome`),
**Microsoft Edge** (`com.microsoft.Edge`), **Brave** (`com.brave.Browser`) and
**Chromium** (`org.chromium.Chromium`). These browsers run in Flatpak's sandbox. The
Zirah image is sealed, with a read-only `/usr`. This folder holds what joins the
two.

```
 Chrome's sandbox                                         │ the person's session (outside)
                                                          │
 extension ─connectNative─▶ zirah-browser-shim ──────────┼─▶ $XDG_RUNTIME_DIR/zirah-bridges/browser.sock
 (MV3 service worker)       (static, from /run/host/etc,  │      │ zirah-browser-helpers.socket, Accept=yes
                             relays bytes, nothing else)  │      ▼
                                                          │   zirah-browser-host  ── checks who is calling, then execs ─▶
                                                          │   zirah-passwords-bridge --browser com.google.Chrome chrome-extension://…/
                                                          │      │ SpeakFor(this socket), then the usual D-Bus calls
                                                          │      ▼
                                                          │   zirah-keyring (prompts say "Google Chrome wants to …")
```

The extensions come from the same files as the Firefox add-ons
(`src/passwords-firefox/extension`, `src/downloads-firefox/extension`). Each has a
second manifest, `manifest.chrome.json` (Manifest V3), and a small
`chrome-background.js` service worker that loads the shared `background.js`. The
Firefox add-ons are unchanged. Their own tests still pass.

| Piece | Installed to | Job |
|---|---|---|
| `zirah-passwords.crx`, `zirah-downloads.crx` | `/etc/zirah/browser-helpers/` and `/usr/share/zirah/browser-helpers/chromium/` | the extensions, packed and signed at build time by `tools/pack-crx.cpp` |
| `updates.xml` | the same two folders | the update manifest the policies point to (a `file://` address) |
| `policy.json` → `zirah-helpers.json` | `/etc/opt/chrome/policies/managed/`, `/etc/opt/edge/policies/managed/`, `/etc/brave/policies/managed/`, `…/chromium/policies/managed/` | `ExtensionSettings`: both extensions `force_installed` from that `updates.xml` |
| `data/zirah-spelling.json` | the same four folders | `SpellCheckServiceEnabled: false`: spell check with the browser's own lists only, never Google's service (spell check everywhere, 0.9.6) |
| `shim.c` → `zirah-browser-shim` | both folders | the native-messaging "host" the browser starts in its sandbox: a static relay to the socket |
| `host.c` → `zirah-browser-host` | `/usr/libexec/zirah/` | started by systemd for each connection: checks the caller, then becomes the right bridge |
| `zirah-browser-helpers.in` | `/usr/lib/zirah/zirah-browser-helpers` | `setup`, `enable`, `disable`, `status` (below), run as the person |
| `data/zirah-browser-helpers.socket`, `…@.service.in` | `/usr/lib/systemd/user/` | the socket (enabled for everyone in `mkosi.postinst.chroot`) |
| `data/zirah-browser-helpers.tmpfiles.in` | `/usr/lib/tmpfiles.d/zirah-browser-helpers.conf` | Chromium's extension point (below) |
| `browsers.h`, `peer.h` | (built in) | the four browsers, and the "who is at the other end of this socket" check that the host, the keyring and Downloads all share |

## Getting into each browser

Facts come from each browser's Flathub manifest and wrapper script
(github.com/flathub/com.google.Chrome, com.microsoft.Edge, com.brave.Browser,
org.chromium.Chromium, `master`, December 2026) and from Chromium's source.

**Chrome, Edge and Brave** run with `--filesystem=host-etc`, so the computer's
`/etc` is `/run/host/etc` inside the sandbox. Each wrapper script links the host's
policy files into the place the browser reads them from:

- Chrome (`chrome.sh`): every regular file under
  `/run/host/etc/opt/chrome/policies/{managed,recommended,enrollment}`. It uses
  `find -type f`, so a policy file that is a symlink on the host is skipped.
- Edge (`edge.sh`): `/etc/opt/edge/policies`, `*.json`.
- Brave (`brave.sh`): `/run/host/etc/brave/policies/<type>/*.json`.

None of the three has a Flatpak extension point. Zirah therefore installs real
files, not symlinks, under `/etc`. The shim, the CRX files and `updates.xml` go in
`/etc/zirah/browser-helpers`. The browser sees them at
`/run/host/etc/zirah/browser-helpers`.

**Chromium** has no `host-etc`. It has the extension point
`org.chromium.Chromium.Extension` (directory `chromium/extensions`, with
`policies/managed`, `extensions` and `native-messaging-hosts` merged from every
extension). When sandboxed, it reads its policies and system native-messaging
hosts from `/app/chromium/extensions/…`. Flatpak takes unmanaged extensions from
`/var/lib/flatpak/extension/<name>/<arch>/<version>`. That directory may be a
symlink; the files under it must not be. Zirah's files are in
`/usr/share/zirah/browser-helpers/chromium`. A tmpfiles.d line links them in as
`org.chromium.Chromium.Extension.zirah`, so Chromium sees them at
`/app/chromium/extensions/zirah`.

**Force-installing an extension that isn't in the Chrome Web Store.** In Chromium's
policy list, `ExtensionInstallForcelist` and `ExtensionSettings` accept
`update_url` values that are http, https or file addresses. The restriction to
store extensions applies only on Windows and macOS (Chromium's
`policy_templates`, `ExtensionInstallForcelist`). The extension downloader reads
both the update manifest and the CRX from `file://` addresses
(`extension_downloader.cc`). With `override_update_url: true`, the policy's
address is also used for updates, so nothing is ever fetched from the network.
The policy does not pin the button to the toolbar; people pin it themselves.

**Native messaging.** Chrome-type browsers look for user-level hosts in
`<user-data-dir>/NativeMessagingHosts`. `NativeMessagingUserLevelHosts` is on by
default. `setup` writes the two manifests into the browser's own folder
(`~/.var/app/<id>/config/<google-chrome|microsoft-edge|BraveSoftware/Brave-Browser|chromium>`).
It also writes them into each web-app profile under
`~/.var/app/<id>/data/zirah-sites/*` (each web app has its own
`--user-data-dir`). In every case `path` is the shim's path inside the sandbox.
Chromium also finds them in its extension point, which covers every profile.

**Through the sandbox.** The browser gets exactly one extra opening:
`flatpak override --user --filesystem=xdg-run/zirah-bridges:ro <id>`. That is the
folder holding the socket, read-only. Connecting to a unix socket works through a
read-only bind mount; the kernel checks write permission on the socket file, not
whether its mount is read-only. The shim connects, sends
`zirah-shim 1 chrome-extension://<id>/`, and then copies bytes both ways.
The browser gets **no** D-Bus names and **no** `org.freedesktop.Flatpak`. Nothing
lets it run programs outside its sandbox.

KeePassXC's Flatpak instructions use a similar relay (a proxy started inside the
sandbox). Zirah's differs in one way: the far end, not the relay, decides whom it
is talking to.

## Who is calling (`peer.h`)

The shim is untrusted. Anything in the sandbox could replace or imitate it. Each
connection is therefore checked from the outside, by `zirah-browser-host` before
it starts a bridge, and again by the keyring and Downloads when the bridge asks to
speak for a browser:

1. `SO_PEERCRED`: the same user. `SO_PEERPIDFD`: a pidfd, so a reused pid can't
   pass for the browser.
2. `/proc/<pid>/root/.flatpak-info`, read through the caller's own root (a
   regular file at most 16 KiB, not a symlink): `[Application] name`.
3. That name must be one of the four browsers.
4. The process's cgroup must be that app's Flatpak scope
   (`app-flatpak-<id>-<n>.scope`).
5. The pidfd must still be alive after these checks.

Only then does the host read the greeting. The greeting is at most 128 bytes,
must arrive within 5 seconds, and must carry the id of Zirah Passwords or Zirah
Downloads. Any other extension is refused.

Next the host reads `~/.config/zirah/browser-helpers/<id>`. If the person turned
that helper off for that browser, the host sends one message,
`{"v":1,"event":"off"}`, and closes. The extension then greys its button and asks
again once a minute. Otherwise it `exec`s
`/usr/libexec/zirah/zirah-{passwords,downloads}-bridge --browser <id> <origin>`
with the connection as stdin and stdout.

**The keyring naming the browser.** Before each call, the bridge passes its stdin
(the socket) to the keyring's new `SpeakFor(h)`. The keyring accepts it only when
both of these hold:

- the caller's own program is the installed `zirah-passwords-bridge`
  (`ZIRAH_KEYRING_SPEAKERS`);
- the peer passes the same checks and is a Zirah Store app in the list.

The keyring then treats that bridge as the browser:

- prompts say "Google Chrome wants to fill your password for …";
- the detail says it came from the Zirah Store, through the Zirah Passwords
  extension;
- the five-minute grace is kept separately for each browser.

When the bridge's bus name goes away, so does the link. If anything fails, the
bridge is "An unknown program": it is never shown as Chrome, and it is never
shown as Firefox. Downloads has a matching `SpeakFor`. A hand-over then says
"from Google Chrome", and only that browser can take its download back.

## `zirah-browser-helpers`

Runs as the person. Everything that needs root is already in the image.

```
zirah-browser-helpers setup <flatpak id>            # after install and at each login; writes only what differs
zirah-browser-helpers enable|disable <flatpak id> passwords|downloads
zirah-browser-helpers status <flatpak id>           # {"passwords":true,"downloads":true,"available":true}
```

`setup` does four things: writes the native-messaging manifests, adds the one
`flatpak override` (only when it is not there yet), keeps the person's on/off
choices, and starts the socket. `disable` writes `…=off`, and the running bridge
for that browser and helper stops at once. Exit status 2 means a browser the
helpers aren't made for, or a wrong command. `available` is true when three
things hold: it is one of the four browsers, it is installed, and this Zirah has
the files for it.

## Threat model

Within the same user account, programs outside any sandbox are out of scope.
They can already read the person's files and talk to the session bus.
`src/keyring/callers.h` explains this more fully.

| Who | Before (Firefox only) | After |
|---|---|---|
| **A web page** | Gets nothing unless the person fills it, and only its own logins: the background script takes the origin from the browser's `sender`, never from the page | The same. The scripts and checks are shared, and Chrome runs passkeys in the page's MAIN world as Firefox does |
| **A compromised Chrome** (its renderer, or the browser process) | (no Chrome) | Can ask for any site's login. Each fill goes through the keyring's re-ask, which names **Google Chrome**, and the five-minute grace belongs to Chrome alone. Could already read every page it shows, so it gains little. Can't run anything outside its sandbox: no D-Bus names, no Flatpak portal for commands, one read-only folder |
| **Another Flatpak app** of the same person | Couldn't reach the bridges | Still can't. It has no override, so the socket's folder isn't in its sandbox. If it had one, the host would refuse it, because its `.flatpak-info` doesn't name a browser |
| **Another extension in the browser** | Firefox only lets `passwords@zirah` start the bridge | Native messaging allows only the listed `chrome-extension://` origin. The host checks the greeting's id too. A rogue extension can claim Zirah's id only by being side-loaded with Zirah's public key, which needs the person to turn on developer mode and load it |
| **A fake shim** | n/a | Gains nothing. The checks are made on the socket's other end, not on anything the shim says except which of the two extensions it is |

Data still never leaves the computer. The bridges have no network code. The CRX
files and updates come from local files only (`override_update_url`).

### Limits, honestly

- Chrome and Edge show **"Managed by your organization"** in their menu and
  settings, because a policy is set. Brave and Chromium show the same kind of
  notice.
- Chrome-type browsers have **no policy for allowing an extension in incognito**.
  Passwords asks for `"incognito": "spanning"`, but the person must allow it in
  incognito by hand. Downloads is `not_allowed` there, so incognito downloads stay
  in the browser.
- Chrome only updates an extension to a **higher version**. Raise
  `manifest.chrome.json`'s `version` whenever the shared files change. The tests
  check that it begins with the Firefox add-on's version.
- The extension ids come from the signing keys in `ZIRAH_CRX_KEY_DIR` (by
  default `<build>/browser-helpers-keys`, created on first build). If the keys
  change, the ids change, and installed copies are replaced by new ones. Release
  builds must use one stable key: `scripts/build.sh` copies the keys kept in
  `out/browser-helper-keys/ARCH/` (the ones Zirah 0.9.2 shipped: arm64
  passwords `bonfbpiojbffgionpggjmgaoonkeeeap`, downloads
  `efmaobglbibcciliikemeddoflegfoml`; x86-64 passwords
  `dkhengipdccjgoedhbaapfjhcednjkan`, downloads `kplgcgpgaaogfnggjodoedkaolampbml`)
  into every build folder, and a release build refuses to start without them.
  They aren't in the repository: anyone holding them could make an extension
  with Zirah's ids. Keep a copy with the release keys.
- A Chrome-type browser keeps its extension's service worker alive only while a
  native port is open. Whenever no bridge is connected (off, or just turned off
  and its bridge stopped), a once-a-minute alarm wakes it to ask again. So
  turning a helper on or off takes up to a minute to show in a browser that is
  already open.
- Flathub has Microsoft Edge for x86-64 only (December 2026); Chrome, Brave and
  Chromium are there for arm64 too. Chrome and Chromium aren't in Flathub's
  "verified" subset, so they come from the `flathub-community` remote.
- The Flatpak browsers' own wrapper scripts are what read `/run/host/etc` (Chrome,
  Edge, Brave). If Flathub changes them, the policies stop arriving. When that
  happens, `status` still says available, but the extensions don't appear.

## Building and testing

`make compile APP=browser-helpers` (with the keyring and the two extension
folders). The build needs `rsvg-convert` and OpenSSL.

- `node tests/chrome-extensions-test.mjs`: both extensions in a stand-in Chrome
  (service worker, `chrome.*` callbacks, `scripting`, alarms, the off message).
- Tested for real on 17 Dec 2026 in an arm64 QEMU machine with Flathub's
  Chromium and Google Chrome 159: both extensions installed by the
  policies, the shim run from `/app/chromium/extensions/zirah` and from
  `/run/host/etc`, the read-only socket, prompts naming "Chromium" and "Google
  Chrome", a 40 MiB file handed over (and "Keep in Google Chrome"), turning
  Passwords off and on in a running browser, and a shim run outside any
  sandbox being refused. Brave and Edge weren't tried.
- `tests/run-host-tests.sh BUILD_DIR`, in a build folder configured with
  `-DZIRAH_KEYRING_TEST_HOOKS=ON`. The CRX files are checked by `openssl`, and
  the policies and manifests are checked as well. Then it runs everything end to
  end: browsers played by the shim in `bwrap` sandboxes with their own
  `.flatpak-info`, the socket's folder bound read-only, the real keyring and
  bridges, and a stand-in Downloads. Last, the script itself.
