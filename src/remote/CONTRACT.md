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
| `zirah-remote-desktop` (C++, `src/remotedesktop/`) | the screen through the compositor's gate, H.264, exact tiles, input into the compositor | its own (walls.cpp), no network |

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
`0x05` CLIPBOARD text · `0x06` FEED_FRAME, `0x07` FEED_TILES, `0x08`
FEED_SCREEN (u8 feed, then as FRAME, TILES and SCREEN: another of the app's
windows) · `0x09` SCREENS JSON ("Several screens").

To the screen: `0x10` CREDIT u16 (frames it may make now; it waits for
credit) · `0x11` RATE u32 kbit/s · `0x12` REFRESH · `0x13` MODE u8 (0 sharp
text, 1 smooth motion) · `0x14` VIEW u16 width, u16 height, u16 scale in
120ths (the app's window, "The app's window") · `0x15` SHOW u8 count, then
each window's screen · `0x20` KEY · `0x21` POINTER · `0x22` BUTTON ·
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
`0x42` MODE · `0x43` VIEW `{"width", "height", "scale"}` (only to a Zirah
whose HELLO_BACK offers `"view"`) · `0x44` SHOW `{"feeds": [screen, …]}`
(only if it offers `"screens"`) · `0x50` CLIPBOARD · `0x7f` BYE.

Zirah → app: `0x02` HELLO_BACK · `0x11` PAIR_ANSWER · `0x13` PAIR_CONFIRMED ·
`0x14` PAIR_DONE · `0x21` SIGN_IN_RESULT · `0x22` WAITING · `0x23` GO
`{"can", "width", "height", "codec", "encoder"}` · `0x24` END `{"why"}` ·
`0x60` SCREEN · `0x61` STATS · `0x45` SCREENS (if it offers `"screens"`;
an older app skips it) · `0x50` CLIPBOARD.

HELLO_BACK's `"offers"` (a list, none from an older Zirah) names what this
Zirah does beyond what version 1 began with; an app uses each only if it's
offered, and an older app (remote-v0.1.0) never sends them, so both go on as
before: `"view"` (VIEW, "The app's window"), `"screens"` (SHOW, SCREENS
and the feed byte, "Several screens").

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

## The app's window

Sharp text on any screen (W4, pick A). While this computer's screen is
covered, the twin someone sees is drawn at their app window's size, in that
screen's own pixels, with its scale, so each of the Zirah's pixels is one of
theirs and the app doesn't scale the picture at all.

- The app sends VIEW `{"width", "height", "scale"}` (the picture's area in
  its own pixels, its screen's scale) once it's live and 150 ms after the
  window stops changing or goes to another screen, only to a Zirah that
  offers `"view"`. The line checks the numbers (sides 1–16384, scale
  0.25–8) and passes them on as VIEW, for an app that may use the screen
  only: a new size lays the desktop there out again, which see only
  mustn't (the screen's program and the shell check that too). The app's
  decoder is made again for a picture bigger than GO's codec string has
  room for (more than level 4.2's 8704 blocks of 16 × 16: level 5.1, if
  that computer has it).
- The screen's program (`remotedesktop/view.h`), covered only, makes the
  twin's size of it: the scale kept between 100% and 200% (above 200%: 200%,
  the same size in points); at least 800 × 600 points, the window's shape
  kept (a smaller window: the app scales the picture down); even sides,
  240–4096, and no more pixels than H.264 level 5.1 has room for (4096 ×
  2304, 36864 blocks of 16 × 16 counted as the encoder does: a smaller
  scale, the same size in points). A new size at most every 100 ms. On a slow line (under
  1.8 Mbit/s for 3 s, until 2.6 Mbit/s for 5 s) it's drawn at 100% instead,
  the same size in points, and the app scales it, as before. The first size
  waits until the line's speed is seen on one side or the other (the line's
  first guess, 2.5 Mbit/s, is between), at most 1.5 s, and goes by the speed
  as it is then: a slow line's first whole picture at 200% took seconds,
  only to change again. It tells the shell
  `view {"screen": twin, "width", "height", "scale"}`.
- The shell sets the twin (`cover-fit`) while that's the only covered
  connection; with two or more in, every twin is its real screen's size
  again at once (and the one left gets theirs back). A twin gets a new size
  at most every 500 ms and a new scale at most every 3 s, the last one
  asked once its turn comes: each has every app there draw itself again,
  so a restless or hostile app can't keep the desktop at it. The compositor
  takes at least 640 × 480 points, and sets a twin at most 6 times in 2 s
  (the last size asked once that's over).
- Wayfire reading its configuration again (any option set over IPC, the
  dock's room among them, set again when the twin's size moves the dock)
  gives every screen what its section says: a twin's section says what the
  twin has (size, place, scale), held against the file too, until it goes.
  Before, a twin went back to scale 1 at each reading and here again,
  round and round.
- The new size comes to the app as SCREEN, with a whole picture (the
  screen's program asks for it again 100 ms after the compositor couldn't
  make one at the old size; until 31 Dec 2026 that waited up to a second).
- When someone here types the password, or the last one leaves, the twins
  go: this computer's own screens never changed.

## Several screens

Decided 31 Dec 2026 (piece 3 of the screens work). A Zirah with two or more
screens: the app's window shows one at a time, with a switch in its bar
("‹ 1 of 2 ›", "Only the screen you see is sent"); only that one is
captured and sent. A computer with two or more screens: in full screen,
each of the Zirah's screens goes on one of the computer's, both counted
left to right, the app's own window among them; out of full screen, the
others close and the window shows the one it showed.

- **Which screens.** Covered, the twins (`--screens`, in the shell's order:
  the real screens left to right, as `cover.cpp` makes and places them; a
  screen plugged in while covered gets a twin of its own, and the shell
  names the twins again, `screens {"screens": [twins]}` on the screen
  program's line, never none: before 31 Dec 2026 the app never heard of
  it);
  uncovered, the Zirah's real screens left to right (by x, then y, where
  xdg-output says they are), never a headless or noop output (another session's, or a compositor's own). The
  screen's program sends SCREENS `{"screens": [{"width", "height"}…],
  "shown": [screen of each window, -1: its screen went]}` when it starts, after each
  SHOW, and whenever a screen comes, goes or changes size; the line checks
  it (at most 16 screens, sides at most 16384, at most 4 windows) and passes it on
  as SCREENS, sizes and what each window shows only: no output names reach the app (the
  app's side checks it the same way, and its page keeps only numbers).
- **Feeds.** Each of the app's windows is a feed: 0 the app's own (the one
  an older app has, and the only one until SHOW), 1–3 its others. SHOW
  `{"feeds": [s0, s1, …]}` says the screen each one shows, by its place in
  SCREENS: 1–4 of them, each a screen there, none twice; anything else
  changes nothing (SCREENS again says what is: the line passes one it
  refuses on as none). At most one SHOW is done every 250 ms (each may make
  or drop encoders), the last one asked meanwhile once its turn comes.
  Feeds left out stop (their encoder and picture go). Seeing another screen moves nothing there, so
  an app that may only see may switch too. Each feed has its own capture,
  H.264 encoder (on the chip, the first one's device shared), exact tiles,
  frame numbers and VIEW: covered, every twin a window shows is the size of
  that window ("The app's window").
- **On the line.** Feed 0's messages are the ones there always were. Another
  feed's: datagrams carry it in header byte 3 (0 before, as feed 0's still
  do); its TILES streams are `0x71` FEED_TILES (u8 feed, then as TILES); its
  SCREEN is `{"feed", "width", "height"}`; REFRESH and POINTER from the app
  for it end in u8 feed, VIEW has `"feed"`. A feed the Zirah doesn't have
  is ignored. The app reassembles each feed's frames apart.
- **Speed.** The line's credit is shared, the feeds taking turns; its rate
  is split by each picture's pixels (at least 150 kbit/s each). One window:
  all of it, as before.
- **The pointer.** One virtual pointer for the whole desktop (made at its
  first move), with no screen of its own: Wayfire 0.9 ignores the screen a
  virtual pointer is made for and takes its moves over the whole desktop
  (31 Dec 2026: a click in the second screen's picture landed on the first).
  Each move is a spot in the window's picture (the middle of that pixel),
  made a place in the whole desktop from where each screen is in it, in
  its points (xdg-output's logical position and size; wl_output's own
  position is always 0, 0 from wlroots), and kept inside the screen that
  window shows. More than one screen and one whose place isn't known: no
  move. Buttons and the wheel go where the pointer is, so a drag from one
  window to another carries over (`remotedesktop/place.h`). Covered, the
  compositor holds every pointer that isn't this computer's own to the
  twins too (`capture/cover.cpp` `on_twins`: the nearest point of the
  nearest twin), as the screen's program goes by where the screens were
  when it last heard, and a twin set to a window's size moves the others.
- **A screen gone.** A window on it: the app's own shows the first screen
  (a whole picture, then SCREEN); one of its others gets -1 in SCREENS (once: after
  that the closed window is left out of `shown`) and
  the app leaves full screen everywhere (its windows are the Zirah's
  screens in order, so one gone would leave a gap). One of the others
  closed by the computer itself (⌘W, Alt+F4): the same; the main one: the
  others and the connection with it.
- **The shell** hears `showing {"screens": [twins]}` (covered only) and sets
  to a window's size only a twin that connection's windows show (`view`
  for another one is ignored).

## The covered screen

Decided 30 Dec 2026 ("Unlock, cover this screen"). A paired app signs in
with the right password while this Zirah is locked, or while nobody has
touched it for 5 minutes: it unlocks for them and covers its own screens.
In use here (unlocked, touched in the last 5 minutes), or shared already
with someone uncovered, nothing changes: a paired key skips the question,
the password each time, Screen shared and Stop in the top bar, nothing
covered. Lent (src/lend): nothing covered and nothing opened, as before.
The app learns nothing of this: covered or not, it gets the same messages,
so an older app works as it did.

**The pieces.** The compositor (`src/capture/cover.cpp`, in the
zirah-capture plugin) makes a headless twin of each of this computer's
screens, `HEADLESS-N`, at its size and scale, to the right of them, and
moves the desktop (each screen's workspaces and windows) onto its twin.
The real screens keep only the shell's cover (`RemoteCoverScreen.qml`, a
layer surface above everything, namespace `zirah-remote-cover`). The
screen's program gets `--screens HEADLESS-1,…` from the shell and shows
the named twins only (wl_output 4's name), never another screen instead;
its pointer's moves are kept on the twin shown (in the whole desktop's
terms: "Several screens", the pointer; before 31 Dec 2026 a move on the
twin, right of the real screen, landed left of where it was aimed). Twins aren't this computer's screens:
`zirah::screens::parse` leaves them out (Control Panel › Displays, the
shell's own displays), unless a compositor has headless outputs only.

**While covered**, the compositor:
- keeps every key of this computer's own keyboards (libinput devices) from
  the desktop, before Wayfire sees it (no shortcut, no app, no input
  method: Wayfire's relay to Fcitx comes after the IGNORE): Return,
  Backspace, Esc and the text they type (its own xkb state per keyboard,
  the keyboard's own layout; nothing with Ctrl, Alt or the logo key) go
  only to the shell that covered, as events below;
- switches this computer's pointers and touchpads off (libinput's
  send-events; again after a device is plugged in or Wayfire reads its
  configuration again) and drops what still comes from them (buttons,
  motion, wheels, gestures, touch), so only the screen's program's virtual
  pointer moves. Pens and their pads are switched off for the whole time
  it's covered or kept ("lockdown"), on the lock screen too: Wayfire 0.9
  can't drop their events one by one;
- but not while the lock is up: every real screen held by the lock
  (Wayfire inhibits them once it's locked) and a lock surface on one. Then
  the lock screen gets this computer's keys and pointer as always (someone
  here may unlock it; that ends nothing). A lock only asked for isn't up
  (Wayfire's "locking", up to 1 s): nothing reaches the desktop meanwhile.

The shell (`src/shell/remotecover.cpp`) decides; the compositor only
covers and uncovers. Its order: cover → the cover drawn on every real
screen (5 s at most) → if locked, the lock screen tries the password they
signed in with (below) and the compositor says unlocked → the screen's
program starts on the twins. Not covered in time, or the lock not opened:
the sign-in ends with why `no-cover` or `locked`, and it's locked again
and uncovered; never let in uncovered instead. A compositor that can't
say (one from before this, still running after an update, or the
connection to it broken): `no-cover`, or `locked` while the lock screen is
up; never as before. If the cover goes without the shell's word (the
compositor uncovered by itself behind the lock, or the shell's connection
to it broke), every covered connection ends with why `locked`.
Someone signing in while the last covered one leaves: the cover stays for
them (not let in: locked again, then uncovered).

**When they leave** (the last covered connection gone, not ended by the
password here): `loginctl lock-session`, again every 10 s until the lock is
up, then uncovered: the desktop comes back to the real screens only behind
the lock, and never while an unlock of the lock screen is on its way. A
connection away (its line dropped, its app may come back) keeps the cover
up; the cover says "Coming back for …", and Esc with nothing typed ends
those, as Stop does.

**The password typed on the cover** (PAM, this account only, as signing
in) ends every covered connection at once with why `back` (their screen's
programs are killed first, so their keys and pointer are gone), and any
sign-in on its way then; then it's uncovered, unlocked: someone here came
back. A wrong one says so under the field.

**Uncovering**, the twins go in two steps: first for the clients (each
twin's wl_output goes, so the lock screen takes its surface off it, the
shell its panels), then for the compositor once no client's surface is on
it, at most 2 s later (the desktop's windows are on the real screens from
the first step, a window opening on one meanwhile goes there too, and a new
cover's twins go right of them). Wayfire's session lock lets go of a lock surface only
while its screen is there: a twin taken away under the lock screen's
surface, and the lock screen's next frame on it, crashed Wayfire (31 Dec
2026, relocked as they left, the twin at scale 2).

**If the shell goes** while covered, or a twin goes that the compositor
didn't take away (anyone's wlr-randr): this computer's own input stays
kept from the desktop ("lockdown") until the lock is up, `loginctl
lock-session` (again every 10 s); the shell gone, it uncovers by itself
once the lock has been up for 2 s. A shell started again sees `orphan` and
shows the cover until then.

Security Center's log (which keeps 40 letters, digits and spaces of a
line) says: "Unlocked and covered for <who>" (or "Screen covered for
<who>"), "<who> left (locked again)", "Ended by the password typed here",
"A wrong password typed on the cover".

### Shell ↔ compositor (Wayfire IPC)

Only the protected shell, and only on a connection it made while holding
its group as its effective group (`trust.hpp` `hold_group`; the IPC server
knows it by SO_PEERCRED's group, `peer_held_group`), not merely one from a
process that is the shell now.

| method | data | answer |
|---|---|---|
| `zirah-capture/cover` | `{}` | `{"covered", "locked": asked for or up, "lockUp", "lockdown", "orphan", "idle": s since this computer's own keys or pointer, "real": [names], "screens": [{"name", "of", "width", "height", "scale", "own", "x", "y"}]}` |
| `zirah-capture/cover` | `{"on": true}` | covers (the caller gets the keys, below); the same answer. Covered by another shell that's still there: an error |
| `zirah-capture/cover` | `{"on": false, "back": bool}` | uncovers, only for the connection that covered, and only while the lock is up or with `"back": true` (the password was typed on the cover); else an error; the same answer |
| `zirah-capture/cover-fit` | `{"screen", "width", "height", "scale"}` or `{"screen", "own": true}` | the connection that covered only: a twin at that size (even, 240…7680 × 240…4320, at least 640 × 480 points) and scale (1–3, in 1/120), or back at its real screen's; the same answer |

Events, to the shell that covered only: `{"event": "zirah-capture/cover-key",
"key": "text", "text": "é"}`, or `"key": "back" | "enter" | "escape"`;
`{"event": "zirah-capture/cover-changed"}` (a screen came or went, a twin
went, or it uncovered by itself: ask again).

### Shell ↔ lock screen

`$XDG_RUNTIME_DIR/zirah-lock-remote.sock` (`src/lock/remoteunlock.cpp`), a
`SOCK_SEQPACKET` socket (0600) the lock screen listens on while it's up,
made while it held its group. It takes only the protected shell's
connections made while holding the shell's group (`peer_held_group`); the
shell sends only to the protected lock screen (the same, the other way).
One packet each, in order:

| from | packet | |
|---|---|---|
| shell | `unlock ` + the password's bytes | within 3 s of connecting |
| lock | `ok`, `no`, `busy` | PAM's answer (as if typed there); `ok` gives nothing back yet; `busy`: lent, or a try going on |
| shell | `go` | within 5 s, only if still covered for them; else it closes the socket, and nothing is unlocked |
| lock | `given` or `no` | the session given back (after the keyring), or not (lent meanwhile, or the shell's socket closed before it was) |

The shell doesn't uncover between `go` and the lock's last word. The
password is wiped on both sides once sent; one the lock screen didn't use
isn't kept for its next prompt.

### End words

`no` / `stop` may carry why `back` (the password was typed on the covered
screen), `locked` (the screen couldn't be opened for them) and `no-cover`
(nobody was at it, and it couldn't be covered). An app that doesn't know a
why says "The Zirah ended the connection".
