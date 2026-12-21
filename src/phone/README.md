# Zirah Phone (the phone link)

Your phone's texts, notifications, calls ringing, battery and music on this
computer. Designed on the canvas row "Next: phone link" (boards PhoneAnswer,
PhoneMessages, PhoneDesktop, PhoneSettings, 4 Dec 2026); built 4 Dec 2026.

* **Android:** all texts (SMS, MMS, groups) read, reply, new; notifications with
  reply where the app allows; battery and signal; ring; music; files from the
  app into Downloads › Nearby; a shared clipboard, automatic both ways and never
  passwords. Over the home Wi-Fi with the free KDE Connect app, speaking **KDE
  Connect protocol 8 written by Zirah** (not KDE's kdeconnectd).
* **iPhone:** texts and iMessages that arrive while it's linked and near (read,
  reply, write to one person) over **Bluetooth MAP** (obexd, rebuilt by Zirah
  from Debian's BlueZ 5.82 source without Evolution's libraries), other apps'
  notifications (see, clear, the iPhone's own two buttons) over **ANCS**
  (Zirah's own client), names over PBAP. No app on the iPhone; no history.
* **Messages kept 30 days, encrypted, not in Backup** (the user's answers).

## Pieces: two halves and one socket

| | |
|---|---|
| `zirah-phone-engine` (`/usr/libexec`) | **sealed** (`zirah-seal` spec `phone`, AppArmor `zirah.phone-engine`): everything that reads what phones send — the KDE Connect listener, TLS and pairing, packets, texts, notification words and pictures, files, ANCS bytes, the bMessages obexd saved, vCards. Its own folders only: `~/.local/share/zirah/phone` (key, encrypted messages), `~/.config/zirah/phone.json` (settings), `$XDG_RUNTIME_DIR/zirah-phone` (the socket, icons, obex files), Downloads › Nearby, the keyring's socket. No session or system bus. |
| `zirah-phone-bridge` (`/usr/libexec`) | the service (user unit `zirah-phone.service`, D-Bus `org.zirah.Phone`, AppArmor `zirah.phone-bridge`): answers only Zirah's own programs (the desktop's cards only the shell; the lock screen only counts), starts the engine and passes it the calls, BlueZ for iPhones (devices, LE advert with ANCS's solicitation, GATT bytes), obexd on a private dbus-daemon with only its `bluetooth` and `mns` plugins, the security service for the firewall's door. **It never parses what a phone wrote**: GATT bytes and obex file names go to the engine as they are. |
| `zirah-phone` (`/usr/bin`) | the window "Phone": messages, notifications, calls, this phone, what works, linking. |
| `src/shell/phone.{h,cpp}`, `Phone*.qml` | the teal phone item in the top bar and its panel, the cards (texts with a reply box that takes the keyboard only once clicked), lock-screen counts, the shared clipboard (ClipboardWatch). |
| `src/controlpanel/PhonesPage.qml`, `phonesettings.*` | Control Panel › Phones: phones, what it shares, where it works, messages kept, how it works. |
| `src/securityd` (`isPhoneLinkDoor`, `PhoneHotspot`, `PhoneHere`) | the engine's door (TCP 1716–1764, UDP 1716) opens on trusted networks, a linked phone's own hotspot the person said yes to, or for an hour. |

Between the halves: one Unix socket (`$XDG_RUNTIME_DIR/zirah-phone/bridge.sock`),
frames of a 4-byte length and JSON (`core/frames.h` lists them). The bridge
accepts only the engine it started (SO_PEERCRED: its child's pid); the engine
only its parent. zirah-seal closes every inherited descriptor, so the engine
connects back by path.

## Protocol (KDE Connect 8)

UDP 1716 identity (deviceId, protocolVersion, tcpPort, a plain "Zirah" name),
TCP to 1716–1764, the connecting side says whom it wants (targetDeviceId,
targetProtocolVersion) and is TLS's server, both certificates self-signed with
Common Name = device id (ours EC P-256), then the full identity inside TLS
(capabilities follow what the person lets that phone share). Pairing:
`kdeconnect.pair {pair, timestamp}`; the key both screens show is the first 8
hex of SHA-256(larger public key DER, smaller, timestamp); requests older than
30 minutes are refused; a linked phone's certificate is pinned. Unknown phones
are connected to only while someone links one (Look, 10 minutes).

## What "Link an iPhone" says about this computer's Bluetooth

The bridge passes on BlueZ's `Adapter1` properties, never a guess: is there an
adapter, is it on (`Powered`), can others find it now (`Discoverable`). The
window shows "Visible as" only while it really is visible, and the time left only
when Zirah asked for the two minutes. No adapter, or no bluetoothd: "No Bluetooth
found on this computer".

**BlueZ's D-Bus API doesn't say whether an adapter has Secure Connections**, so
the page never promises notifications. It rules them out ("Only texts will work")
when `Version` is below 7 (Bluetooth 4.1, where Secure Connections began) or
`Roles` has no `peripheral` (no Bluetooth LE).

## Tests

* `scripts/dev.sh tests phone` (`zirah-phone-tests`, `tests/bluetooth.cpp`): the
  states above, from a pretend BlueZ on a private bus through the bridge's
  Bluetooth side and the engine to `Status`.
* `tests/run-tests.sh` (build VM, a `-DZIRAH_PHONE_TESTING=ON` build): the unit
  checks (`zirah-phone-unit`: ANCS, bMessages, vCards, the key, the vault,
  packets) and `test_phone.py`, the bridge and the engine on a private session bus
  against `peer.py`, a pretend Android phone (discovery both ways, TLS, pairing
  and its key, texts and MMS pictures, replies, notifications with reply and
  actions, calls, ring, clipboard both ways, files, music, pinning, the vault on
  disk, the 30-day limit, unlinking).
* `tests/render.sh THEME OUTDIR PAGE…` (build VM): the window from `sample.py`'s
  made-up data, headless.
* `tests/qemu_phone.py PORT ENGINE_ID` (on the Mac): the same pretend phone for a
  Zirah running in QEMU (a Mac port forwarded to the guest's 1716; the guest
  fetches the phone's payloads from 10.0.2.2), so the sealed engine, the
  bridge, the firewall's door, the shell's cards and the window meet it for
  real. Without Python's `cryptography` it uses the `openssl` command.
* No Bluetooth in QEMU: the iPhone half is tested only as bytes (units) and
  against the pretend BlueZ (the adapter's states). A real
  iPhone and a PC with a Secure Connections adapter are needed for MAP, ANCS,
  PBAP and pairing.
