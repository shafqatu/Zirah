# Zirah for Mac

Zirah as an app on a Mac with Apple silicon (M1 or newer, macOS 14 or
newer): the arm64 Zirah image runs in a window, on Apple's Virtualization
framework. The app downloads Zirah the first time it opens, checks both of
its signatures as USB Maker does, and is ready in about a minute. Designed on
the canvas (boards MacSetup, MacWindow, MacSettings, MacInside); the
decisions are in `docs/design.md`, "Zirah for Mac".

| Folder | What it is |
|---|---|
| `Zirah/` | The app, in Swift (AppKit, Virtualization, WebKit). No Xcode project: `scripts/build.sh` compiles it with `swiftc`. |
| `fetch/` | `zirah-mac-fetch`, the helper that downloads, checks and unpacks Zirah, built on USB Maker's engine (`usb-maker/core`). The app reads its JSON lines. |
| `ui/` | The setup, Settings and card pages, drawn with USB Maker's look kit (`usb-maker/ui`), so they wear Zirah's six looks. |
| `scripts/build.sh` | Builds `dist/Zirah.app`; `--zip` also makes `dist/Zirah-for-Mac-<version>.zip`. |
| `../src/mac/` | `zirah-mac`, the service inside Zirah that talks to the app. |
| `../src/shell/maclink.*` | The shell's side: clipboard, Finder drops, Pause, full screen, the Mac's light or dark. |

## Building

```
mac/scripts/build.sh --zip
```

Needs Xcode's command line tools and Rust. `ZIRAH_MAC_VERSION` sets the
version (0.9.0 by default); the build number is the count of commits. The
app is signed ad hoc, like USB Maker, with the virtualization and microphone
entitlements; the download page shows the Open Anyway steps. It's built for
Intel too, so an Intel Mac gets a page that says Zirah needs Apple silicon
instead of an error. CI: `.github/workflows/mac.yml` (a tag `mac-v<version>`
builds that version). Its releases, `mac-v<version>` (from 0.9.9 one of its
own, made only when its code changes, never marked latest), are made from
that build by `scripts/publish.sh mac ZIP COMMIT`, signed with Zirah's
release keys.

## What's where on the Mac

Everything is in `~/Library/Application Support/Zirah` (`ZIRAH_MAC_HOME`
moves it): `disk.img` (a sparse 64 GB disk), `efi-vars`, `machine.json` (the
machine's identity and what it was saved with), `saved.vzvmsave` (the state
Quit saves; the next open carries on from it), `settings.json`, `drops/` and
`console.log`.

Settings › About › Uninstall Zirah… deletes that folder, what macOS keeps
for `org.zirah.mac` under `~/Library` (preferences, saved window state,
caches, HTTP storage, WebKit data, logs) and the app itself, for good (not to
the Bin), then leaves without a normal quit (`Uninstall` in `Store.swift`).

## The link

The app and `zirah-mac` speak JSON lines over vsock port 700.

**Zirah calls the Mac, never the other way round.** The app listens on
port 700 and takes only connections from a port below 1024, which only root
in Zirah can bind. `zirah-mac` (root) dials the host from port 700 down to
601. The first build had the app dial into Zirah every 2 seconds; while
nothing listened yet, each try that went unanswered corrupted the guest's
memory (programs died with SIGILL and SIGSEGV, and the loader read garbage).
Taking devices out one at a time showed that vsock connects from the host
were the cause (16 Dec 2026), so the app never connects to Zirah.

| From the Mac | |
|---|---|
| `hello`, `settings` | The Mac's facts and the app's settings: scale, time zone, light or dark, language, keyboard, FileVault, shared folders, clipboard, drops. `zirah-mac` keeps them in `/run/zirah-mac/host.json`. |
| `time` | The Mac's clock, after a carry-on. |
| `clip` | A copy made on the Mac. |
| `drop` | Files dropped from Finder, waiting in the read-only share `zirah-drops`. |
| `shutdown`, `restart` | Machine › Shut Down… and Restart…. |
| `window` | Full screen or not. |
| `sync` | Before a save: write everything to the disk (`synced` answers). |
| `ping` | |

| From Zirah | |
|---|---|
| `hello` | Zirah is up, with its version and whether a desktop is showing. After a restart it's the only sign the restart is done: the framework restarts a Linux guest in place. |
| `desktop` | Someone signed in or out. |
| `clip` | A copy made in Zirah (never one marked secret). |
| `pause`, `leaveFullScreen` | From Zirah's power menu. |
| `look` | Zirah's look, which the app's pages wear too. |
| `dropped` | The dropped files are in Downloads; the app empties `drops/`. |
| `synced`, `stopping`, `pong` | |

`zirah-mac` passes what the desktop needs to the shell over
`/run/zirah-mac/session.sock`, which only the protected shell may use.

## Shared folders

The virtiofs share `mac` holds the folders chosen in Settings › Shared
folders, each read only unless set to Read and change; Zirah mounts it at
`/run/zirah-mac/folders`, and Files lists them under Mac. A change applies
at once. Nothing is shared until a folder is added.

## Finder drops

`DropCatcher` (MachineWindow.swift) lies over Zirah's screen and the card,
see-through, and lets every click through (`hitTest` gives nothing). It has
to be on top: AppKit gives a drop to the front-most view that takes drops,
hidden ones included, and the card's web view takes files, so a drop
caught lower down never arrived. `SIGUSR2`'s `{"drop": …}` skips AppKit
altogether, so test drops with a real drag from Finder too.

## Testing hooks

For testing only; none of these change what the app does without them.

| | |
|---|---|
| `ZIRAH_MAC_HOME` | Another home folder (a test machine). |
| `ZIRAH_MAC_CONSOLE` | A FIFO whose lines go to Zirah's console (a dev image logs root in there). |
| `ZIRAH_MAC_PASTEBOARD` | A named pasteboard instead of the Mac's clipboard. |
| `ZIRAH_MAC_LEAVE_OUT` | Devices left out, comma-separated: `balloon`, `vsock`, `sound`, `fs`, `link`. |
| `ZIRAH_MAC_KEEP_APP` | Uninstall Zirah… deletes everything but the app (a test build stays). |
| `SIGUSR1` | Quit, as from the menu. |
| `SIGUSR2` | Runs `test-action.json` in the home folder: `{"clip": true}` sends the clipboard, `{"drop": [paths]}` drops files. |
