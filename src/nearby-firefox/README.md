# Zirah Nearby Share for Firefox

"Send to a Nearby Device…" in Firefox: on a page, a link or a tab (right-click)
and as a toolbar button. It opens Nearby Share's text sheet with the address
ready and the page's title above it; the person picks the phone or computer
there and presses Send. Nothing leaves the computer before that.

```
menu / toolbar ─▶ background page ──native port──▶ zirah-nearby-bridge ──session bus──▶ Nearby Share's window
                  (nearby@zirah)                    (/usr/libexec/zirah)                  (org.zirah.NearbyWindow, Compose)
```

| Piece | Installed to | Job |
|---|---|---|
| `extension/` → `zirah-nearby.xpi` | `/usr/share/zirah/firefox/` | the add-on `nearby@zirah`, force-installed by `policies.json` (not in private windows) |
| `bridge/` → `zirah-nearby-bridge` | `/usr/libexec/zirah/` | Firefox's native-messaging host: one port for the session (the theme, then each send) |
| `bridge/org.zirah.nearby.json.in` | `/usr/lib/mozilla/native-messaging-hosts/org.zirah.nearby.json` | where the bridge is, and that only `nearby@zirah` may start it |

- **What goes:** only `http` and `https` addresses without a user name or
  password, at most 8 KB; the title on one line, at most 300 characters. The
  add-on needs only `menus`, `activeTab` and `nativeMessaging`: it sees a
  page's address only when the person clicks one of its items.
- **The bridge** runs only as Firefox's child (`/proc/PPID/exe`) for
  `nearby@zirah`, and only fills the window (`Compose(text, title)` on
  `org.zirah.NearbyWindow`); when the window isn't open it starts it as the
  launcher does (`--compose-next`: the window's own sheet takes the link) and
  waits up to 20 s for it. It never calls the Nearby Share service
  (`org.zirah.Nearby`), whose caller check still takes only Zirah's own
  programs (the window, the shell, Control Panel, Files).
- **The protocol:** `{"type":"hello","id":N}` → `{"id":N,"ok":true,"look":{…}}`;
  `{"type":"send","id":N,"url":…,"title":…}` → `{"id":N,"ok":true}` or
  `{"id":N,"ok":false,"error":…}`; and `{"event":"theme","look":{…}}` when the
  desktop's theme changes. Firefox's framing, as the Downloads bridge has it.
- **The look:** the toolbar button and the menu items are Nearby Share's radar
  drawn in the theme's toolbar ink (the Passwords add-on's `look.js` and
  `look.cpp`, as the Downloads add-on uses them), so grey in Mono; a red dot
  (black in Mono) for 8 s when something went wrong.
- **How a link travels:** as a LocalSend text message holding only the
  address, so LocalSend on the phone offers to open it; the title stays on
  this computer (a message with the title in it would arrive as plain text).
- **Errors** show on the toolbar button for 8 s (the dot, and the reason as
  its tooltip).
- **Coming forward:** Firefox gives its native-messaging hosts no activation
  token (src/common/activation.h), so a Nearby Share window that is already
  open can't come in front of Firefox. The link then opens in a small window
  of its own (`ComposeWindow.qml`, made anew each time), which does, as every
  new window does; a window started for the link shows it in its own sheet.

Tests: `tests/run-bridge-tests.sh BUILD_DIR` (the bridge's checks against a
stand-in window on a private bus: refusals, addresses, the theme and its
changes, starting the window); `../nearby/tests/render.sh THEME OUT link-window
link-sheet` draws the two ways the link is shown.
