# Nearby Share

Files, links and text to phones and computers nearby, with
[LocalSend](https://github.com/localsend/protocol)'s open protocol, so it works
with LocalSend's free apps on Android, iOS, Windows, macOS and Linux. Designed
on the canvas board "Nearby Share" (3 Dec 2026).

## Pieces

| | |
|---|---|
| `zirah-nearby --service` | the background service (user unit `zirah-nearby.service`, D-Bus `org.zirah.Nearby`): engine, door, history |
| `zirah-nearby [--page P] [FILE…]` | the window (Send, Received, Devices you know, Who can send, How it works) |
| `zirah-nearby --login` | the session's autostart: starts the service unless Nearby Share is off |
| `src/shell/nearby.{h,cpp}`, `NearbyCard.qml` | the desktop's receive cards (top right) and the Quick settings tile |
| `src/securityd` (`isNearbyDoor`, `NearbyHere`) | port 53317 opens only on trusted networks, or on another one for a while |
| `src/files` | "Send to a Nearby Device…", and "From Sam’s phone · by Nearby Share" in the status bar |

## Protocol (LocalSend v2.2)

* Discovery: UDP multicast 224.0.0.167:53317 announcements; answers by HTTPS
  `POST /api/localsend/v2/register`. "Look harder" asks every address of the
  network (≤ 1024); "By address…" asks one.
* Transfer: `prepare-upload[?pin=]` → `sessionId` and a token per file;
  `upload?sessionId&fileId&token` (Content-Length or chunked); `cancel`.
  A text is one `text/plain` file whose words are in `preview`; answered 204.
* HTTPS only. Each install has its own RSA-2048 self-signed certificate
  (`~/.local/share/zirah/nearby`); the fingerprint is the SHA-256 of it in
  upper-case hex. As in LocalSend 1.18+, our certificate is shown as the client
  certificate when sending, and a sender's certificate is asked for when
  receiving: a sender is "proven" when its certificate matches the fingerprint
  it claims (else 403). A device we send to is pinned to the key it announced.

## Who may send

`off` | `known` (proven keys kept in `~/.config/zirah/nearby.json`) |
`everyone` (10 minutes, then `known`). The code (PIN, 6 digits, new each time)
is asked of everyone but known devices while `everyone` is on, and always on a
network that isn't trusted, where `everyone` opens the door (here and in the
firewall) for its 10 minutes, as "Use here" does. Three wrong codes from an address within 10 minutes
→ 429. Known devices may be set to "Accept without asking"; programs never are.

Before anything is saved the shell's card asks (60 s, then declined). Only the
shell may answer (`Answer` checks the caller runs `/usr/bin/zirah-shell`), and
only Zirah's own programs may change settings or send (`NearbyService::trusted`).
Files go to `~/Downloads/Nearby` (folders kept, `..` refused, names made safe),
written as hidden `.name.nearby-part` until whole and checked (SHA-256 when the
sender gives one → 422 on a mismatch), then marked with `user.zirah.via=nearby`,
`user.zirah.saved-by=Nearby Share` (`../once/CONTRACT.md`), `user.zirah.from`, `user.zirah.downloaded`, `user.zirah.key`.

## Tests

* `tests/run-tests.sh` (build VM): the engine (test build, `ZIRAH_NEARBY_TESTING`)
  against `tests/peer.py`, a LocalSend 1.18+-like peer: discovery with keys
  checked both ways, sending files and text, declines, 401/403/409/422/429,
  chunked uploads, path escapes, origin marks, share by link (fetched and
  opened with libsodium). 46 checks.
* `tests/render.sh THEME OUTDIR PAGE…` (build VM): the window from sample data,
  headless, on USB Maker's backdrop pictures, for the design checks.
* `tests/phone.py` (build VM): a pretend phone for a running Zirah:
  `phone.py send HOST FILE… --pin CODE` sends to it, `phone.py serve` waits to
  be sent to (`NEARBY_CERT` = Zirah's certificate). It keeps its key in
  `$PHONE_HOME` (default /tmp/nearby-phone), as a phone does; another
  `PHONE_HOME` is another device.

Firefox's "Send to a Nearby Device…" is its own add-on, `../nearby-firefox`:
its bridge calls the window's `org.zirah.NearbyWindow.Compose(text, title)`,
never the service. The link shows in the window's text sheet when the bridge
started the window for it (`--compose-next`), else in a small window of its
own (`ComposeWindow.qml`, the same `ComposeForm.qml`), which comes to the front. A second start (Files, the dock) hands the window its
activation token first (`org.freedesktop.Application.Activate` on the same
name, `../common/appactivation.h`), so the window comes forward.

## Not yet

* An AppArmor profile for the service (needs a test in the image).
* LocalSend protocol 3 (only diagrams so far).
