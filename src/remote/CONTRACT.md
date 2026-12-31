# Zirah Remote: how the pieces talk

Zirah Remote is Zirah's own remote desktop: an app on a Mac, a Windows PC or
another Linux (remote-app/), and a door on the Zirah. It isn't RDP or VNC,
and it speaks to nothing else. This file is what the pieces agree on. The
numbers are in `line/src/wire.rs`, `line/src/media.rs` and
`src/remotedesktop/media.h`, and those files win if this one ever disagrees.

## The pieces on the Zirah

| piece | what | walls |
|---|---|---|
| the shell (`src/shell/remotedesktop.cpp`) | decides everything about people: the six numbers on its card, Pair, the password (PAM), the question on screen, see or use, Stop | — |
| the security service (`src/securityd/remote.cpp`) | keeps what lasts: on or off, the networks, the paired apps, this Zirah's keys, the pairing window, the Security Center log; opens UDP 4741 on the chosen networks | the system service's own |
| `zirah-remote-line` (Rust, `line/`) | the door on UDP: the seal, the knock, pairing, the picture as datagrams, input back | zirah-seal spec `remote-line`: the network and nothing else (no files, no screen) |
| `zirah-remote-desktop` (C++, `src/remotedesktop/`) | the screen through the compositor's gate, H.264, exact tiles, input into the compositor; Opus both ways (sound.cpp) | its own (walls.cpp), no network |
| `zirah-remote-sound` (C++, `src/remotedesktop/soundhelper.cpp`) | for see and use: the sink "Sound on <computer>" (so this Zirah's speakers are quiet), the microphone "Microphone on <computer>" when asked; plain samples to and from the screen's program | its own (walls.cpp `For::Sound`, AppArmor `zirah-remote-sound`): PipeWire's socket and nothing else, no network, no screen, no Opus |
| `zirah-remote-files` (C++, `src/remotedesktop/fileshelper.cpp`) | for see and use: the files dropped on the app's window, each made new in Downloads › From <computer> | its own (walls.cpp `For::Files`, AppArmor `zirah-remote-files`): Landlock to that one folder (it doesn't run without), new files only, nothing read, no network |

The line and the screen's program never meet except through a socket pair
the shell makes for each person let in. It passes one end to each.

## Shell ↔ line (stdin)

The line gets a `SOCK_SEQPACKET` socket as its stdin (zirah-seal lets
nothing above fd 2 through). Each packet is one message:
its kind, a space, then JSON. If the shell closes it, the line stops.

The shell sends:

| kind | JSON |
|---|---|
| `start` (first) | `{"keys": "<identity JSON or empty>", "port": 4741, "name": "…", "look": "…", "announce": bool, "peers": [peer…]}` |
| `peers` | `{"peers": [peer…]}`: the paired list changed (Forget, may see/use) |
| `pair-open` | `{"code": "123456", "may": "use"|"see", "seconds": 300}` |
| `pair-close` | `{}` |
| `pair-answer` | `{"id", "ok"}`: the person pressed Pair or Don't pair |
| `password-result` | `{"id", "ok", "left"}` |
| `asking` | `{"id", "seconds"}`: the question is on the Zirah's screen (not sent in 0.9.12: a paired app's key skips the question) |
| `media` + SCM_RIGHTS fd | `{"id", "can": "use"|"see"}`: in; the fd is the screen's program's socket |
| `files` + SCM_RIGHTS fd | `{"id"}`: for work ("files"), the file keeper's socket (see "Clipboard pictures and dropped files") |
| `print-out` + SCM_RIGHTS fd | `{"id"}`: for work ("print", "send"), what goes to the app (see "Printing and files back") |
| `no` / `stop` | `{"id", "why"}` |
| `stop-all` | `{"why"}` |
| `off` | `{}` |

A peer is `{"ed25519": hex, "mldsa": hex, "name", "system", "may"}`.

The line sends:

| kind | JSON |
|---|---|
| `keys` | `{"keys": "<identity JSON>"}`: the first time, the keys it made; the shell hands them to the security service (`SaveRemoteKeys`), which keeps them once, 0600, in `/var/lib/zirah-security/remote/<uid>.json`, never in the person's home |
| `ready` | `{"port", "id", "print"}`: the door is open; `print` is the key's fingerprint shown in Control Panel |
| `refused` | `{"address", "why"}`: `unknown-key`, `key-changed`, `wrong-numbers`, `no-hybrid`, `other-version`, `bad-proof`, `handshake`, `gave-up` |
| `pair-ask` | `{"id", "address", "name", "system", "words": [4]}`: show "Pair with …?" with the four words |
| `paired` | peer JSON + `"id"`: save it |
| `pair-closed` | `{"why": "time"|"tries"}` |
| `hello` | `{"id", "address", "name", "system", "key"}`: a paired app is at the door |
| `password` | `{"id"}`, then a newline and the password's bytes as typed |
| `live` | `{"id", "group", "cipher"}` |
| `stats` | `{"id", "stats": {…}}`, every second while live |
| `bye` | `{"id", "why"}` |

## Shell ↔ security service (D-Bus, org.zirah.Security)

Only the shell may call these (`fromShell`: the kernel-protected program).
Control Panel never sees the keys or the six numbers.

| method | what |
|---|---|
| `RemoteDoor() → JSON` | `{"keys", "apps": [peer…]}`: what the line starts with |
| `SaveRemoteKeys(json) → bool` | the line's new keys, saved once |
| `RemotePaired(peer JSON) → JSON` | a new app, taken only while pairing is open; closes it |
| `RemotePairingClosed(why)` | time or tries |
| `RemoteDoorState(json)` | who's connected and the key's fingerprint, for Control Panel and the top bar |
| `RemoteDoorLog(text)` | a line in Security Center |

Control Panel calls `OpenRemotePairing(may)` (the administrator's
password), `CloseRemotePairing`, `ForgetRemoteApp(key)` and
`SetRemoteAppMay(key, may)` (use asks the password; see doesn't). The
status JSON's `desktop` has `apps`, `pairing {open, until, may}`, `print`
and `sessions`. When pairing opens, the shell makes the six numbers
(`QRandomGenerator::system()`), shows them on its card at the top right
with Stop pairing, and sends `pair-open` to the line.

## Line ↔ screen's program (the socket the shell made)

A stream: each message is a u32 big-endian length (of kind + body), a kind
byte, then the body.

From the screen: `0x01` HELLO JSON `{"width", "height", "encoder", "codec", "fps"}` ·
`0x02` FRAME u32 frame, u8 key, then the frame (see "The picture") ·
`0x03` TILES (the body of a tiles stream) · `0x04` SCREEN u16 w, u16 h ·
`0x05` CLIPBOARD text · for work: `0x25` LAYOUT_SET `{"layout", "variant", "ok"}` ·
`0x26` SOUND one Opus packet of 20 ms · `0x27` MIC `{"on", "why"}` ·
`0x28` CLIP u8 what, the copy · `0x29` CLIP_SET u32 n, u8 ok.

To the screen: for work: `0x0a` LAYOUT `{"layout", "variant"}` · `0x0b` TEXT
UTF-8 · `0x0c` ASK u8 (1: the lock and power menu, 2: the microphone on,
3: off) · `0x0d` SOUND u8 (1: the app plays the sound) · `0x0e` MIC (a MIC
datagram as it came, checked) · `0x0f` CLIP (a CLIP body, checked) · `0x10` CREDIT u16 (frames it may make now; it waits for
credit) · `0x11` RATE u32 kbit/s · `0x12` REFRESH · `0x13` MODE u8 (0 sharp
text, 1 smooth motion) · `0x20` KEY · `0x21` POINTER · `0x22` BUTTON ·
`0x23` WHEEL (bodies as below) · `0x24` CLIPBOARD · `0x30` GO u8 (1 see and
use, 0 see only) · `0x31` STOP.

## The seal

- QUIC (RFC 9000) on one UDP port per network (Control Panel › Sharing),
  TLS 1.3 inside it, ALPN `zirah-remote/1`, server name `zirah-remote`.
- Key exchange: **X25519MLKEM768 only** (X25519 and ML-KEM-768 together,
  draft-ietf-tls-ecdhe-mlkem), by OpenSSL 3.5. A side that offers X25519
  alone gets no connection.
- Ciphers: AES-256-GCM, then ChaCha20-Poly1305. The Zirah picks by its own
  order. AES-128-GCM is used only for QUIC's first packets, as RFC 9001
  requires. Those keys come from the packet itself and protect nothing
  secret. AES-128 is in the suite list only because rustls asks for it.
  That entry's keys can't carry anything, so a peer that offers AES-128
  alone gets no connection.
- Keys: each side has an Ed25519 key (TLS raw public keys, RFC 7250, pinned
  at pairing) and an ML-DSA-65 key. No certificates, no resumption, no 0-RTT.
- Inside the seal, each side signs `"zirah-remote proof v1" || exporter ||
  app Ed25519 || Zirah Ed25519` plus `"app"` or `"zirah"` with its ML-DSA-65
  key. The exporter is TLS's `EXPORTER-zirah-remote-1`, 32 bytes. The other
  side checks the signature against the ML-DSA key saved at pairing. So
  someone who later breaks Ed25519 still can't be either side.
- New keys every hour (QUIC key update).

## The knock

Every datagram from an app ends in a 16-byte HMAC-SHA256 tag. The Zirah
drops any datagram without a right tag before QUIC sees it, and never
answers it, so to a stranger the port looks closed. The key is
`HKDF(salt "zirah-remote knock v1", the Zirah's Ed25519 public key)`, which
only paired apps know. While pairing is open, the Zirah also takes
`HKDF(salt "zirah-remote knock pairing v1", "")`.

## Pairing

1. On the Zirah: Control Panel › Sharing › Pair an app (polkit). Six numbers
   show for 5 minutes on the shell's card at the top right (not in Control
   Panel). They work once, and 3 wrong tries spend them.
2. The app connects with the pairing knock. Its key is new, so the Zirah
   takes it only while pairing is open.
3. SPAKE2 on the six numbers (Ed25519 group, ids `zirah-remote app` /
   `zirah-remote zirah`), then confirm MACs under
   `HKDF(salt = exporter, SPAKE2 key, "zirah-remote pair confirm v1")` over
   both ML-DSA keys and both names. Wrong numbers fail here, and nobody in
   between learns them.
4. Both sides show four different words from the same MAC (a byte whose
   word is already taken is passed over). The person at the Zirah
   presses **Pair** if they match (30 seconds).
5. Both keys are saved. The pairing connection ends, and the app comes
   back with the saved keys to sign in.

## Signing in

The app sends `SIGN_IN {"password"}` on the control stream. The Zirah checks
it through PAM: 3 tries per connection, 5 across connections. Then, if
someone is at the Zirah, it asks them on screen (30 seconds) and sends
WAITING. Then GO.

## Control stream (app ↔ Zirah)

One bidirectional stream, opened by the app. Framing: u32 big-endian length,
kind, body.

App → Zirah: `0x01` HELLO · `0x10` PAIR_START · `0x12` PAIR_CONFIRM ·
`0x20` SIGN_IN · `0x30` KEY (u16 evdev code, u8 down) · `0x31` POINTER
(i32 x, i32 y, in the Zirah's screen pixels) · `0x32` BUTTON (u8 1 left,
2 middle, 3 right, 8 back, 9 forward; u8 down) · `0x33` WHEEL (i16 dx,
i16 dy, in 120ths of a notch) · `0x40` FEEDBACK · `0x41` REFRESH (the line
after a lost frame, the app after its decoder failed) ·
`0x42` MODE · `0x50` CLIPBOARD · `0x7f` BYE · for work (see "For work"):
`0x34` LAYOUT · `0x36` TEXT · `0x37` ASK · `0x3b` PRINT_GOT · `0x3c` SEND_GOT.

Zirah → app: `0x02` HELLO_BACK · `0x11` PAIR_ANSWER · `0x13` PAIR_CONFIRMED ·
`0x14` PAIR_DONE · `0x21` SIGN_IN_RESULT · `0x22` WAITING · `0x23` GO
`{"can", "width", "height", "codec", "encoder"}` · `0x24` END `{"why"}` ·
`0x60` SCREEN · `0x61` STATS · `0x50` CLIPBOARD · for work: `0x35` LAYOUT_SET ·
`0x38` MIC · `0x39` CLIP_SET · `0x3a` FILE_GOT. Of STATS the app's line keeps
only its numbers, by name (`kbps`, `sentKbps`, `gotKbps`, `rttMs`, `tripMs`,
`baseRttMs`, `queueMs`, `loss`, `spares`, `fps`): no word from the Zirah
reaches the app's page that way (the encoder comes with GO).

The app's line reads the Zirah's streams of their own (TILES, and for work
CLIP, PRINT, SEND) only as their bytes come, never making room first for
what a header says, and 96 MiB at most at once in all (`app.rs` READING);
it stops at its header one that wasn't agreed, a TILES over 32 MiB, and a
CLIP over its biggest copy.

After END the Zirah waits up to 1.5 s for the app to go, then closes the
connection with the same word as its reason (application close, code 0):
on a closed connection the app's streams fail whether it read END or not,
so the app reads the reason when a stream fails (`app.rs` `closed_why`).
A key the Zirah doesn't know (forgotten there) is refused in TLS, after the
app's side of the handshake has finished (TLS 1.3): it comes back as a
crypto close, alert 42, 46, 48 or 49, which the app takes as `not-paired`.

## The picture

Frames go as QUIC datagrams, sealed like everything else. Each datagram has
an 18-byte header (`line/src/fec.rs`), then a fragment of the frame or a
spare: the XOR of a group of fragments, so one lost fragment per group is
rebuilt with no wait.

- Spares follow the loss of the last 5 seconds (fragments lost before
  mending, a frame never seen counting as one): under 0.3% none, under 2%
  one per 10, under 5% one per 5, under 8% one per 4, otherwise one per 3.
  A spare is as long as its group's longest fragment; a frame of one
  fragment gets one (a copy) only at one per 4 or more.
- The app waits up to 80 ms for a frame's missing pieces, then gives the
  frame up and sends REFRESH.

A frame is: u16 count, that many rectangles (u16 x, y, w, h) that changed,
then H.264 in Annex B (`avc1.640033`, no B-frames, intra refresh).
The rectangles are what really changed: a compositor gives a window's whole
surface when it draws again (Firefox, Qt and others do for a caret or one
letter), so the Zirah compares each 64 × 64 piece of that with the picture
it sent before and keeps only the rows that differ. When nothing differs it
sends no frame at all. (Before 31 Dec 2026 the whole window went, and the
app dropped its exact tiles there for every key typed.)

**Exact tiles.** After the screen has been still for 0.3 s, the Zirah sends
the changed rectangles exactly, as PNG, on a unidirectional stream:
`0x70` TILES, then u32 *after* (the frame they follow), u16 count, and for
each tile u16 x, y, w, h, u32 length, then the PNG. The app skips a tile if
a frame after *after* changed that spot. Tiles are at most 256 × 64 pixels
and share the line's speed with the frames: the screen program gives them
only what the frames leave, at most a tenth of a second of the line in one
set, every 100 ms at most (`remotedesktop/stream.cpp` `bank()`), so a slow
line's queue doesn't fill. On a slow line they still come, slowly: below
600 kbit/s a set is one tile wide, so each set is small.

Frames go ahead of tiles (datagrams before streams), so a frame made after a
tile can reach the app first, and the app then skips that whole tile. When a
frame changes part of a tile wider than 64 that went in the last 3 s, the
Zirah sends all of that tile again, not only the part that changed. (Before
31 Dec 2026 the rest of it stayed blurry for good, seen on a 0.6 s
satellite trip.)

**Feedback and speed.** Every 100 ms the app sends FEEDBACK
`{"ms", "bytes", "frames", "lostFrames", "fragments", "lostFragments", "mended"}`.
Its `bytes` are the datagrams it got; the Zirah's speed control doesn't go
by them. At each report it takes what the acks showed since the report
before (`line/src/trips.rs`, inside quinn's own congestion control): the
bytes QUIC sent and had acked, frames, tiles and all, and the shortest trip
of a packet acked, never more than QUIC's smoothed round trip (which alone
kept a 0.2 s Wi-Fi bump for seconds on a line that carried little). Until
31 Dec 2026 tiles counted only once a whole stream was acked, so on a slow
line what got through came in late lumps and seemed far less than it was.
The Zirah follows the delay (`line/src/rate.rs`):

- A queue is a trip past the line's own (the shortest in 10 s) by
  more than max(25 ms, a quarter of it) plus two packets' time at the
  speed for 0.3 s, or by more than max(150 ms, four times that) at once.
  A Wi-Fi bump that comes and goes is no queue, and nor are a slow line's
  own packets (one takes 9.6 ms on 1 Mbit/s).
- For a queue it slows to 85% of what got through while the queue was
  there, and again only after max(0.5 s, the trip + 0.2 s), not while the
  queue is going down, and not while more gets through than 1.3 times the
  speed: that queue isn't one the speed made (what QUIC had before a cut,
  or someone else's traffic), and slowing more wouldn't empty it sooner.
- Not while the screen is still: below a tenth of the speed sent, a long
  trip isn't a queue of ours (a dozing Wi-Fi radio) and what got through
  says nothing about the line, so the speed holds.
- Otherwise every 250 ms (and 1 s after a cut) it goes up by 8% while what
  gets through keeps up (70% of the speed).
- Above 12% loss in 5 s (with 100 fragments or more, while sending) it
  slows by 8%, at most every 0.5 s.

A new speed reaches the encoder when it moved by 4% or more. The software
encoder takes it at once. The chip's (VA-API) has to be made again for it,
which costs a key frame: that's done only when the speed is off by more
than 1.5 times or under 0.7 times, at most every 3 s, and that key frame
carries only what changed on screen, so the exact tiles the app has stay.

Speed stays between 150 and 40,000 kbit/s and starts at 2,500. The screen's
program makes a frame only when it has credit. The line gives credit from a
token bucket at that speed, and only while QUIC's datagram queue isn't
backing up. So on a slow line it sends fewer, smaller frames, never a queue.

**When the line drops.** QUIC keeps the connection while each side hears
from the other within 20 s (both sides' idle limit, `line/src/seal.rs`; the
lower of the two counts, so the Zirah can't make it longer for an app). A
line that comes back sooner carries on by itself once QUIC tries again,
which it does less often the longer the line is gone (measured: back 1 s
after a 5 s drop, 2 s after 10 s, 5 s after 12–15 s; 18 s or more ends the
session). The Zirah ends a session whose app stopped reporting for 30 s
while its connection lives on (a hung app). Until 31 Dec 2026 that was
15 s, which ended sessions that QUIC would have kept.

## For work

Parts an app and a Zirah may add to the picture and the keys (the line's
`desk.rs`). HELLO and HELLO_BACK each carry `"desk": [names]`, what that end
does; a part is used only when both ends named it, so remote-v0.1.0 (no
"desk") works with a newer Zirah, and a newer app with an older Zirah, as
before. Nothing here goes in "see only": the line drops every one of these
messages then, and the screen's program takes none (its GO says so). The line
checks each one's shape and size and how often it comes; the shell decides
what's done with it.

Numbers kept for these: control stream `0x34`–`0x3f` and `0x51`–`0x5f`;
streams of their own (as TILES `0x70`) `0x75`–`0x7e`; line ↔ screen's program
`0x0a`–`0x0f`, `0x25`–`0x2f`, `0x38`–`0x3f`.

**layout** (W6). The Zirah types with the app computer's layout while that
person is in: app → Zirah `0x34` LAYOUT `{"layout", "variant"}` (XKB names,
letters, digits, `_` and `-`, 32 and 48 at most; 4 at once, then 2 a second),
at GO and whenever the app's computer switches (it looks every 1.5 s:
macOS's keyboard layout under the input source, Windows' KLID, a Linux's XKB
setting; a layout with no match isn't sent). The screen's program gives its
own virtual keyboard that keymap (its keys let go first) and answers
`0x35` LAYOUT_SET `{"layout", "variant", "ok"}` (ok false: the Zirah has none
of that name and kept the one it had). The Zirah's own keyboard keeps its
keymap, so its layout is back by itself once the session ends; keys still
go as places on the keyboard (Linux key codes).

**text** (W6). What an input method on the app's computer composed
(Chinese, Japanese, Korean; emoji and symbol pickers): app → Zirah `0x36`
TEXT, UTF-8 without control characters, 1024 bytes at most (the app cuts at
a letter's edge), 64 at once then 30 a second. The screen's program hands it
to the shell (`text {"text"}`), which types it through Fcitx into the text
box that has the focus, never into a password box and never while the
screen is locked, and answers `typed {}`; keys and the pointer that came
after the text wait for that (250 ms at most), so Enter after a word comes
after the word.

**power** (W6). Ctrl+Alt+Del stays with the app's computer, so the app's
bar has a button (and ⌃⌥⌫ on a Mac, Ctrl+Alt+End elsewhere): app → Zirah
`0x37` ASK `{"what": "power"}` (once a second at most). The shell opens its
lock and power menu, as the top bar's button does, unless the screen is
locked.

**⌘ from a Mac.** The app on a Mac says `"system": "macos"`. Once the
screen's program is live, the shell tells Zirah's input plugin that its
virtual keyboard is a Mac keyboard (`zirah-input/remote {"pid", "mac"}`, by
the process the shell started): ⌘ works as on a Mac keyboard plugged into
the Zirah (Ctrl for most keys, Ctrl+Shift in terminals, Alt for ⌘Tab, ⌃⌘
for Super). The plugin then lets that keyboard's keys move xkb's state as a
real keyboard's do, and the shell tells the screen's program
(`mac-keys {"on": true}`) to stop sending the modifiers itself.

**Shortcuts in full screen** (W6). While the picture fills the screen and
the app's window has the keys, the app takes this computer's own shortcuts
and sends them as keys (the tap and the hook see this computer's keys only
then: the Mac's tap is turned on, and Windows' hook made, when the keys go to
the Zirah, and off and taken away when they come back): macOS an event tap
(needs Accessibility; ⌘Tab, ⌘`,
⌘Space, ⌘H, ⌘M, ⌃⌘Q, ⇧⌘3/4/5, ⌃ and the arrows), Windows a low-level
keyboard hook (the Win key and anything with it, Alt+Tab, Alt+Esc,
Alt+Space, Alt+F4, Ctrl+Esc; never Ctrl+Alt+Del or Win+L), Linux the
window's seat grab. ⌃⌥⇧L (Ctrl+Alt+Shift+L) lets go until the picture is
clicked again; the app says so the first time.

## Sound and the microphone

Two more parts for work, **sound** and **mic** (desk.rs), only in see and
use. The app names each in its HELLO only if its webview can do it (ui/
sound.js asks WebCodecs for Opus: `webview_can`), so an app that can't play
sound, and remote-v0.1.0, get none, as before.

**The Zirah's sound** plays on the app's computer, and the Zirah's own
speakers are quiet while that person is in: the shell starts
`zirah-remote-sound` for every see-and-use connection whose app named
"sound" (remote-v0.1.0, and an app whose webview can't play it, leave the
sound here: there it would go nowhere), and its sink "Sound on <computer>"
is where everything plays meanwhile: WirePlumber's hook
`zirah/remote-sound.lua` makes it the default while it's there and sends
every program's stream to it, one that picked the speakers too (only a stream
with `node.dont-reconnect` stays). It knows the helper by its group: the
helper runs setgid `zirah-remote-sound` (958, no members, no files), connects
to PipeWire and gives the group up, and the socket keeps it
(`pipewire.sec.gid`, SO_PEERCRED). Only for the protected shell: before it
connects to anything, the helper checks that its line (fd 4, a socket pair
the shell made) is the shell's (src/capture/trust.hpp `peer_is_protected`, the
same account); started by any other program it gives the group up and ends
(`--check-sandbox` goes on without it). The sink's name comes in its
environment (`ZIRAH_REMOTE_NAME`), never its arguments, which every account
here may read. Nothing is kept, so the speakers are back when it goes. If the helper isn't there or ends, the sound plays here as
before and the app gets none. In see only the speakers keep playing and
nothing is sent.

**The app's microphone** is off until the person turns it on from the app's
bar, each time: app → Zirah `0x37` ASK `{"what": "mic", "on"}` (4 at once,
then 1 a second; an off goes once, never held back). The shell says no
while the Zirah is locked, and after Turn off at the Zirah for the rest of
that connection; otherwise the helper makes "Microphone on <computer>", the
default microphone while it's there (never the sink's monitor), and the
Zirah answers `0x38` MIC `{"on", "why"}` (why: `asked`, `here` (turned off at
the Zirah), `locked`, `error`, `see`). The Zirah's top bar shows a red
"Their mic" while any is on, and its Screen shared panel has Turn off. It
goes off when the Zirah locks (the shell looks every second while one is on)
and with the connection.

**Datagrams.** Both are Opus packets of 20 ms in QUIC datagrams (sound.rs),
never waited for: SOUND `0x75` (Zirah → app, 48 kHz stereo, 64 kbit/s, 32
under 1400 kbit/s of line and back over 1700, complexity 6, nothing after
200 ms of digital silence) and MIC `0x76` (app → Zirah, mono, 32 kbit/s,
with the webview's echo cancelling). Picture datagrams are 1 and 2. A
datagram:

| bytes | what |
|---|---|
| 0 | kind |
| 1 | flags: bit 0, the packet before is here too (the rest, after this one) |
| 2–3 | u16 length of this Opus packet (1–1275) |
| 4–7 | u32 number, from 1, one a packet |
| 8… | this packet, then the one before if bit 0 |

The Zirah sends the one before again once the line loses 1 in 100 or more;
the app always does. A receiver drops a number it had or one that's late,
mends one lost by the copy, and plays on past more (the screen's program
conceals up to 3 with Opus' own loss concealment). The line forwards MIC
datagrams only once both ends said "mic" and in see and use, 100 at once
then 60 a second, checked as sound.rs reads them; the app always reads the
Zirah's datagrams, so none pile up.

**Sound before the picture.** quinn sends datagrams before stream data and
its datagram queue in order, so a key frame's datagrams would hold the
sound back: while sound goes, the line holds the picture's datagrams itself
(sound.rs `Pacer`) and gives them to QUIC while its queue is small
(under 5 ms of the line's rate, 2400 bytes at least); the
sound goes straight in. The sound's bytes count against the picture's rate.
The app plays the sound about 60 ms behind what came (160 at most, then it
drops one to catch up).

**Where it runs.** The screen's program has no network and no PipeWire; the
helper has PipeWire and nothing else, and never sees Opus or the line.

| socket | made by | ends | carries |
|---|---|---|---|
| sound (SOCK_SEQPACKET) | the shell, at "letting in" for see and use | the screen's program's fd 5, the helper's fd 3 | a kind byte, then s16le samples at 48 kHz, 4096 frames at most: 1 the sink's (stereo, helper → screen), 2 the microphone's (mono, screen → helper) |
| the helper's line (SOCK_SEQPACKET) | the shell | the helper's fd 4 | as the shell's other lines: a kind, a space, JSON |

Shell → helper: `mic {"on": true, "name"}` · `mic {"on": false}` · `stop {}`.
Helper → shell: `ready {}` · `mic {"on", "why"?}` · `bye {"why"}`
(`pipewire`, `error`, `shell`, `screen`). Screen's program → shell:
`ask {"what": "mic", "on"}`; shell → screen's program: `mic {"on", "why"}`.
The helper holds 60 ms of the microphone before it plays it out and drops
the oldest past 200 ms; it ends when the shell's line or the sound socket
closes, and the shell ends it (2 s, then kill) when the connection goes.

## Clipboard pictures and dropped files

Two more parts for work, **pictures** and **files** (desk.rs), only in see
and use, and only when both ends named them. The text clipboard (CLIPBOARD)
needs neither and works with every app, remote-v0.1.0 too: the app sent and
took it from the start, but until Zirah 0.9.13 the Zirah's end of it wasn't
there (nothing put the app's copies on the Zirah's clipboard or sent the
Zirah's back).

**The clipboard, both ways.** Copied on the app's computer, it goes over
when the app's window comes to the front and on ⌘V/Ctrl+V; copied on the
Zirah, it goes to the app at once, and the app puts it on its computer's
clipboard while its window has the keys and the connection may see and use
(else only the newest waits, until the window has the keys again): one at a
time, 250 ms apart at least, 4 at once and then 1 a second. Text first; a picture (PNG, each side
16384 pixels at most and 64 Mi pixels in all, 16 MiB) only when there's no
plain text. With "pictures" the app sends what it copied on a stream of its
own, `0x77` CLIP (below the picture: priority −1):

| bytes | what |
|---|---|
| 0–3 | u32 n: the app's number for it (0 is the Zirah's own) |
| 4 | what: 1 text (UTF-8, 1 MiB at most), 2 PNG |
| 5… | the copy |

and the Zirah answers on the control stream `0x39` CLIP_SET `{"n", "ok"}`
once it's on its clipboard (ok false: locked, or not a copy it takes);
the app's ⌘V waits for that, 5 s at most. Without "pictures", text goes as
`0x50` CLIPBOARD (60 KiB at most); the Zirah holds the keys after it until
it's on its clipboard (500 ms at most). Copied on the Zirah: text up to 60
KiB as `0x50` CLIPBOARD to every app, longer text and pictures as `0x77` CLIP
(n 0) to apps that named "pictures". Each end's line takes 4 CLIPs at once,
then 1 a second (more are stopped at their header), and checks each
(carry.rs `read_clip`). A Mac's app puts the PNG on the pasteboard as it
came, never opening it; Windows' opens it to put it there (32 Mi pixels at
most).

On the Zirah the shell is the only program with the clipboard's
data-control (the compositor's gate): the screen's program hands copies to
it and gets the Zirah's from it on a socket of its own (its fd 6). A picture
the app copied is made again there first, behind that program's walls
(clippng.h, libpng: read, each side and the pixels checked from its first
chunk, then written anew from its pixels alone, 8-bit RGB or RGBA), so an
app here that pastes it reads a PNG the Zirah made, never the other
computer's bytes (no text, colour profile or other chunk of theirs); one it
can't read, or that would be over 16 MiB, gets CLIP_SET ok false. The shell
puts a copy there as an ordinary copy (origin "remote", so clipboard history
doesn't keep it), never while the Zirah is locked; it sends none while the
Zirah is locked, never a copy marked secret (Zirah Passwords, the keyring),
never a list of files (their names mean nothing on the other computer).

**Files dropped on the app's window** go to the Zirah's Downloads, in a
folder for the app's computer, "From <computer>" in the person's language
(made when the connection starts; taken away again at the end if nothing
came). Only files: a folder is said back, not walked; 1000 at most a drop,
16 GiB at most each, 10000 a connection. The app sends them one after
another, each on a stream of its own, `0x78` FILE (priority −2, below the
copies), paced by the trip (app.rs `Pace`: up while the trip stays near the
shortest of the last 30 s, down by 0.6 once it grows by 60 ms), so the
picture and the keys keep going meanwhile. The stream starts with a wire
message `0x78` `{"n", "name", "size"}` (a name, never a path: carry.rs
`plain_name`), then exactly `size` bytes, then its end. The Zirah answers
each on the control stream `0x3a` FILE_GOT `{"n", "ok", "why"}` (why when not
ok: `room` (it keeps 1 GiB and 2 % of the disk free), `big`, `many`,
`locked`, `off`, `short`, `error`), and stops the stream when it won't take
it (code 3; 1: too many streams open, 2: not well made). A Zirah that has
no keeper for the connection says `off`.

**Where they're written.** The line never writes a file: it relays one file
at a time to the file keeper, `zirah-remote-files`, which the shell starts
for each see-and-use connection whose app named "files":

| socket | made by | ends | carries |
|---|---|---|---|
| files (SOCK_STREAM) | the shell, at "live" | the line (`files` + SCM_RIGHTS), the keeper's fd 3 | the line's framing; each body starts with u32 n: line → keeper `0x01` FILE `{"name", "size"}` · `0x02` DATA (256 KiB at most) · `0x03` END · `0x04` DROP; keeper → line `0x05` READY · `0x06` GOT u8 ok, then why |
| the keeper's line (SOCK_SEQPACKET) | the shell | the keeper's fd 4 | a kind, a space, JSON |
| its folder | the shell (O_PATH, never through a link) | the keeper's fd 5 | — |

Keeper → shell: `may {"n", "name", "size"}` (the shell decides: `ok {"n"}`,
or `no {"n", "why": "locked"}` while the Zirah is locked) · `got {"n",
"name", "size"}` (the name it has there) · `drop {"n", "part"}` (a file that
didn't come whole: the shell takes its part away) · `bye {"why"}`; shell →
keeper `cancel {"n", "why": "locked"}` (the Zirah locked while it comes: the
keeper drops it and says GOT `locked`) · `stop {}`. Numbers only grow, in the
line and in the keeper: a file with an n not above the last one's is
dropped. The line waits 20 s for READY (or GOT, why not) before any of the
file comes, else sends DROP, and 300 s for GOT after END (the app 330 s); the
keeper drops a file that goes quiet for 120 s (`short`). It makes each file
new and hidden (`.zirah-remote-<tag>-<n>.part`, the tag a random one the
shell gives it for the connection; O_EXCL, never over one that's there),
marks where it came from at once as Nearby Share does (`user.zirah.via`
remote, `user.zirah.from`, `user.zirah.saved-by`, `user.zirah.downloaded`: a
program from it is asked about before it runs), then gives it its name
(RENAME_NOREPLACE; "name (2).ext" when that's taken). The keeper takes
nothing away itself: a file that doesn't come whole it empties and leaves to
the shell (`drop`), which removes only a name of that connection's tag
(`.zirah-remote-<tag>-….part`, no "/"), through the folder it holds open; one
it's told to end (SIGTERM, SIGHUP) empties the file that was coming first.
At the end the shell removes what parts are left, and the folder if it made
it, nothing came, it is still the same folder (device and inode) and no other
connection from that computer uses it. Parts a keeper or a shell that ended
badly left behind (killed, the power) go at the first connection with files
after the shell starts, in a thread of its own: in Downloads' own folders,
never one that's another drive mounted there, only the keeper's names
(remotechecks.h `isPartName`), only the person's own regular files, a day
after they last changed, each through its folder's descriptor. The keeper
has the computer's name in its environment (`ZIRAH_REMOTE_FROM`), never its
arguments, which every account here may read. The shell's notification says what
came, with Open folder; it re-checks the lock every second while a file
comes.

The keeper's walls: Landlock lets it make, write and rename files in its
folder and read only /usr and its own /proc (without Landlock it doesn't
run); seccomp lets it open a file for writing only as a new one (O_CREAT |
O_EXCL), rename only with RENAME_NOREPLACE, remove nothing, make no folder,
link or socket, start nothing; file size 16 GiB at most; its AppArmor
profile says the same of Downloads' folders (it reads its own parts there,
which a rename needs; Landlock still lets it read none). `zirah-remote-files
--check-sandbox` tries each of these doors and says which stayed shut.

## Printing and files back

Two more parts for work, **print** and **send** (desk.rs), only in see and
use, and only when both ends named them: the Zirah's pages printed on the
app's computer, and files sent from the Zirah's Files to that computer's
Downloads. Both go from the Zirah to the app, never the other way, and the
app never names a file or a folder on the Zirah.

**Printing.** While someone works here from another computer whose app named
"print", that person (and only they) has one more printer, "On <computer>"
(the name in the person's language; CUPS's own name `On-<computer>`, ASCII).
It goes when they leave. What's printed to it goes to the app as a PDF (256
MiB at most there: `big`), which the app keeps in its own cache folder (a
day at most, 2 GiB in all, the oldest going first) as `print-<n>.pdf`,
marked as from elsewhere as downloads are, and opens nothing until the
person says: a card "Pages from <Zirah>", the job's title under it, with
Print… and Dismiss, one at a time (more pages while one waits: `busy`). Print…
opens the computer's own print window with it: a Mac the window's print
sheet (PDFKit, the copies set, 1–99); Windows and Linux the PDF in the
computer's PDF app, to print from there (the copies are set there again). A
PDF that doesn't open, or is dismissed, goes; so do pages still waiting when
the connection ends.

**Send to.** Files' right-click menu and its File menu have "Send to
<computer>" for each such computer whose app named "send": the files, one
after another, into that computer's Downloads (made if it isn't there; never
the home folder instead), under their own name (made one that system takes:
never a Windows stream or device name, no leading dot, no format characters
or Hangul fillers, a run of spaces one space; on Windows a file its shell
reads by itself, `.url .lnk .scf .library-ms .searchConnector-ms
.settingcontent-ms .appref-ms .theme .themepack .desktop` and `desktop.ini`,
gets `.txt` after its name), never in place of one there ("name (2).txt"),
marked as from elsewhere as the system marks downloads (a Mac's quarantine,
Windows' Zone.Identifier ZoneId=3; a file that can't be marked isn't kept:
`error`; Linux, where the file system takes it, `user.xdg.origin.url`
`zirah-remote://<Zirah>/`). A file goes straight in while the app's window
has the keys and the person did something in it in the last 30 s; else the
app's card asks first, Accept or Decline, while it comes (Decline, or no
answer within 9 minutes of its end: `stopped`). Only the person's own
regular files (no folder, device or pipe; a link chosen is the file it
points to; 16 GiB at most each, 1000 at once). The shell's notification says
how it went.

**On the wire.** Each on a stream of its own from the Zirah, below the
picture and the keys (priority −2), paced by the trip as dropped files are,
one at a time: `0x79` PRINT starts with a wire message `0x79` `{"n", "title",
"copies"}` (the title 255 bytes at most, no control characters or ones that
turn it around; copies 1–999), then the PDF (1 GiB at most; the line sees
that it starts as a PDF and ends with its end mark, else it stops it:
`short`), then its end. `0x7a` SEND starts with `0x7a` `{"n", "name", "size"}`
(a name, never a path: carry.rs `plain_name`; 16 GiB at most), then exactly
`size` bytes, then its end. The app answers on the control stream `0x3b`
PRINT_GOT (ok: the pages are here, waiting on the card) or `0x3c` SEND_GOT
(ok: the file is in Downloads) `{"n", "ok", "why"}` (why when not ok: `room`
(the app keeps 1 GiB and 2 % of its disk free, looked at again every 64
MiB), `big`, `short`, `busy` (another is coming, or pages wait on the card),
`off` (not in see and use), `stopped` (the person stopped or declined it
there), `error`), and stops the stream when it won't take it. The app takes
one at a time, print or file, each with a number above the last one's (else
`error`). Numbers only grow; a word on one that didn't go, or a second word,
is dropped.

**On the Zirah.** The line never reads a file or a printer: the shell gives it
one socket a connection, "print-out", and writes what goes on it.

| socket | made by | ends | carries |
|---|---|---|---|
| print-out (SOCK_STREAM) | the shell, at "live" | the line (`print-out {"id"}` + SCM_RIGHTS), the shell | the line's framing; each body starts with the shell's u32 n: shell → line `0x01` START `{"what": "print", "title", "copies"}` or `{"what": "send", "name", "size"}` (4 KiB at most) · `0x02` DATA (256 KiB at most) · `0x03` END · `0x04` DROP; line → shell `0x06` GOT u8 ok, then why |
| the printer's helper (SOCK_SEQPACKET) | systemd (`zirah-remote-printer.socket`, Accept=yes) | the shell, a root helper for it | a word, a space, JSON |
| the printer's socket (SOCK_SEQPACKET) | the helper: `/run/zirah-remote-print/<uid>-<token>.sock`, root:lp 0660 in a root:lp 0710 folder (lp can't list it) | cupsd's backend, the helper (who passes each connection to the shell: SCM_RIGHTS) | one packet each |

The line makes each head itself from START (PrintHead::new, plain_name), sends
one at a time (a START before the last one's END drops that one: `error`),
waits 30 s at most for its stream, 120 s for room for a piece (else `error`),
and tells the shell each one's word once.

`zirah-remote-printer` (root, one process a connection, `@.service` walls:
no network, no home, /run/zirah-remote-print the only place it writes;
capabilities CAP_CHOWN and CAP_SYS_PTRACE only: the kernel lets a process
read another's /proc only with all of that one's capabilities, or this one,
so looking at a root backend and at PID 1's namespaces takes it; its own
AppArmor profile, `zirah-remote-printer`, lets it read only those two, never
trace or read their memory) takes only the protected shell
(src/capture/trust.hpp, its saved group). Shell → helper `on {"name",
"computer"}` (once); helper → shell `ready {"queue"}` or `no {"why"}`, then
`job {}` with each job's connection; shell → helper `off {}`, or its
connection closing: the printer and its socket go. The printer is made over
IPP (CUPS-Add-Modify-Printer): `zirah-remote:/<uid>/<token>`, not shared,
`requesting-user-name-allowed` that person and the op policy `authenticated`
(Debian's own: a job needs its account, known by the socket's peer or a
password, so nobody prints there giving that person's name; a cupsd without
the policy refuses the printer), error policy abort-job, the PPD
zirah-remote.ppd (PDF only, through CUPS's own pdftopdf; copies made by the
app's computer). Its name is one no printer has, whatever the case (CUPS's
names are), chosen and made one helper at a time (`names.lock`); it never
changes a printer that's there, and takes away only one whose address is its
own. It hands on only connections from cupsd's backend: root's (lp can make
none: a program of lp's, a filter, a driver or the backend after it's
broken into, never brings it a job), that very file
(`/usr/lib/cups/backend/zirah-remote`, not one put in its place), not traced,
in its AppArmor profile, still the process it looked at (its pidfd), bringing
a job (its first packet, peeked) that cupsd is printing on that printer for
that person, each job once. Before each job it looks at the printer again
(Get-Printer-Attributes: device-uri, printer-op-policy,
requesting-user-name-allowed, printer-is-shared): changed since it made it (an
administrator, or anyone allowed to, over IPP), the job is refused and the
helper ends, so the printer goes. Each helper holds `<uid>-<token>.lock` while
its printer is there; `--tidy` (at start and after each connection) takes away
zirah-remote printers whose lock nobody holds. The printer, its name and its
info line ("On <computer>") are seen by every account here, as CUPS shows
every printer to all; that's as meant (they can't print to it): only the
person's own programs get the computer's name otherwise.

The backend `zirah-remote` is installed 0700 root:root (the image's postinst
makes sure), so cupsd runs it as root for each job (CUPS runs a backend
without group or other permissions as root; with them, as lp). It takes only
a URI it can read (uid, never 0; a 16-hex token) and a job of that very
person; as root it connects to the printer's socket (its other end must be
root) and waits for the helper's `G` (30 s at most): the helper has looked at
it. Then, before it reads any of the job, it becomes lp for good
(only lp's group; all three uids and gids; setting root back must fail), not
dumpable, opens the job's file, and walls itself in: Landlock (no files at
all; a kernel without Landlock prints nothing), seccomp (reading, writing,
waiting; nothing else) and its AppArmor profile. Backend →
shell `J` `{"job", "user", "title", "copies"}`, `D` and up to 64 KiB of the
PDF each, `E`; shell → backend `R` `{"ok", "why"}`, the job done or aborted.
The shell checks the user is its own and that it starts as a PDF, says
`locked` while the Zirah is locked (nothing new starts; what's going finishes
unless the Zirah locks meanwhile: then DROP), `busy` with 16 jobs waiting,
and waits 10 min at most for the app's word after the end. A job cancelled
on the Zirah closes the backend: DROP.

Send to: Files (`/usr/bin/zirah-files`, checked by its bus connection's
process and pidfd as Workflows' callers are) asks the shell over D-Bus,
`org.zirah.Shell` `/org/zirah/Shell/Remote` `org.zirah.Shell.Remote`:
`Computers() → s` JSON `[{"id", "name"}]` (the computers files may go to now),
`SendTo(s id, as paths) → s` JSON `{"sent", "skipped": [{"name", "why"}]}` or
`{"error": "gone"|"locked"|"many"|"none"|"files"|"slow"}`, signal
`ComputersChanged`. The shell looks at the files in a thread of its own for
each SendTo, never its own (a drive whose server went away answers in minutes
or never), and answers once that's done, or once one file takes over 3 s or
all of them over 10 s (Files waits 15): those not looked at by then are
skipped as `unreadable`; with 4 such threads still stuck it says `slow`. Each
file is opened as O_PATH with openat2 RESOLVE_NO_MAGICLINKS (never through
/proc's own links, such as /proc/self/fd/N or /proc/<pid>/cwd, from a link
or a path) and must be a regular file, the person's own, on a drive that
isn't /proc and in a folder still (not a memfd or one taken away), 16 GiB at
most (remotechecks.h). It's opened again only when it's its turn, the same
way: the same device and inode, still regular and theirs, then for reading
through /proc/self/fd (the shell's own descriptor), so nothing else is ever
opened in its place and a thousand waiting hold no file open. It sends its
bytes, never its path; one that gets shorter while it goes is DROPped
(`short`).
