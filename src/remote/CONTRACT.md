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
| the security service (`src/securityd/remote.cpp`) | keeps what lasts: on or off, the networks, the paired apps, this Zirah's keys, the pairing window, the Security Center log; opens UDP and TCP 4741 on the chosen networks, and sends TCP 443 to TCP 4741 there ("Over TCP") | the system service's own |
| `zirah-remote-line` (Rust, `line/`) | the door on UDP, and the same door over TCP: the seal, the knock, pairing, the picture as datagrams, input back | zirah-seal spec `remote-line`: the network and nothing else (no files, no screen) |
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
| `start` (first) | `{"keys": "<identity JSON or empty>", "port": 4741, "name": "…", "look": "…", "announce": bool, "tcp": bool, "peers": [peer…], "off": [part…]}`: `tcp`, the same line over TCP on the same port number too ("Over TCP"); `off`, the parts the rules turn off ("Rules") |
| `peers` | `{"peers": [peer…]}`: the paired list changed (Forget, may see/use) |
| `pair-open` | `{"code": "123456", "may": "use"|"see", "seconds": 300}` |
| `pair-close` | `{}` |
| `pair-answer` | `{"id", "ok"}`: the person pressed Pair or Don't pair |
| `password-result` | `{"id", "ok", "left", "next"}`: `next` is `code` when the six numbers of a second step come next (after a right password, or wrong numbers with tries left) |
| `asking` | `{"id", "seconds"}`: the question is on the Zirah's screen (not sent in 0.9.12: a paired app's key skips the question) |
| `media` + SCM_RIGHTS fd | `{"id", "can": "use"|"see"}`: in; the fd is the screen's program's socket |
| `files` + SCM_RIGHTS fd | `{"id"}`: for work ("files"), the file keeper's socket (see "Clipboard pictures and dropped files") |
| `print-out` + SCM_RIGHTS fd | `{"id"}`: for work ("print", "send"), what goes to the app (see "Printing and files back") |
| `come-back-key` | `{"id", "seconds"}`, then a newline and the one-time key, 64 hex digits: sent on to an app that offered `come-back`, never to another |
| `come-back-result` | `{"id", "ok", "why"}`: `why` is `gone` (not kept: the password then, on the same connection) or `left` (the line itself answers `wrong` for a key that isn't 32 bytes in hex) |
| `no` / `stop` | `{"id", "why"}` |
| `ends` | `{"id", "in"}`: the session ends in `in` seconds, the owner's limit ("Long days"); `0`, it doesn't. Once it's live, and again when the limit changes |
| `rules` | `{"off": [part…]}`: the parts the rules turn off now ("Rules"); those newly off stop at once for everyone in |
| `stop-all` | `{"why"}` |
| `off` | `{}` |

A peer is `{"ed25519": hex, "mldsa": hex, "name", "system", "may", "knockSecret": hex, "own": bool}`:
`knockSecret` (64 hex, when the security service has one) and `own` (its app
has shown it holds it) are "A knock of its own"'s; the shell drops its own
copy of the secrets once they're sent, and the line moves them out of the
message and wipes it.

The line sends:

| kind | JSON |
|---|---|
| `keys` | `{"keys": "<identity JSON>"}`: the first time, the keys it made; the shell hands them to the security service (`SaveRemoteKeys`), which keeps them once, 0600, in `/var/lib/zirah-security/remote/<uid>.json`, never in the person's home |
| `ready` | `{"port", "id", "print", "tcp"}`: the door is open; `print` is the key's fingerprint shown in Control Panel; `tcp` the TCP port of the same line, 0 if it couldn't take one (UDP works without it) |
| `refused` | `{"address", "why", "path"}`: `unknown-key`, `key-changed`, `wrong-numbers`, `no-hybrid`, `other-version`, `bad-proof`, `handshake`, `gave-up`, `knock` (a paired app knocked with a key that isn't its own: "A knock of its own"; said once for each app while the line runs); `path` as `hello`'s (`""` while pairing) |
| `pair-ask` | `{"id", "address", "name", "system", "words": [4]}`: show "Pair with …?" with the four words |
| `paired` | peer JSON + `"id"`: save it |
| `pair-closed` | `{"why": "time"|"tries"}` |
| `hello` | `{"id", "address", "name", "system", "key", "offers": […], "path"}`: a paired app is at the door; `path` is `udp`, or `tcp` over TCP, or `relay` / `relay-tcp` through a relay (`address` is then the one the relay said: the shell counts nothing by it) |
| `password` | `{"id"}`, then a newline and the password's bytes as typed |
| `code` | `{"id"}`, then a newline and the second step's six numbers (only after `password-result` asked for them; the line passes at most 7 bytes, spaces taken out, and only six digits are ever right) |
| `come-back` | `{"id", "leave": bool}`, then a newline and the come-back key the app sent, in hex (at most once a connection) |
| `come-back-got` | `{"id"}`: the app has the newest come-back key (COME_BACK_GOT) |
| `knock-held` | `{"key": hex}`: the app paired with this Ed25519 key holds its pairing's knock secret now (it said KNOCK_GOT, or knocked with it): the shell calls `RemoteKnockHeld(key)` ("A knock of its own") |
| `live` | `{"id", "group", "cipher"}` |
| `stats` | `{"id", "stats": {…}}`, every second while live |
| `bye` | `{"id", "why"}`: `lost` (QUIC gave up on the line: timed out or reset; or the app let it go because its computer slept, closing with `slept`), `app-gone` (the app stopped reporting), `app` (it left), or what the shell said |

## Shell ↔ security service (D-Bus, org.zirah.Security)

Only the shell may call these (`fromShell`: the kernel-protected program).
Control Panel never sees the keys or the six numbers.

| method | what |
|---|---|
| `RemoteDoor() → JSON` | `{"keys", "apps": [peer…]}`: what the line starts with (each app with its `knockSecret` and `own`, "A knock of its own"; a pairing without a secret yet gets one now) |
| `SaveRemoteKeys(json) → bool` | the line's new keys, saved once |
| `RemotePaired(peer JSON) → JSON` | a new app, taken only while pairing is open; closes it; makes its knock secret (paired again: a new one) |
| `RemoteKnockHeld(key) → bool` | the line said `knock-held` for this paired app (Ed25519, 64 hex): its `knock` is `own` from now on; false when it isn't paired or has no secret |
| `RemotePairingClosed(why)` | time or tries |
| `RemoteDoorState(json)` | who's connected (`sessions`), who is kept to come back (`away`, each with `until`) and the key's fingerprint, for Control Panel and the top bar; only `sessions` counts as someone seeing the screen. `trouble`, while it's turned on but its line isn't running, says why ("Held in the firewall"): `user-manager` (systemd-run couldn't reach the person's own service manager), `firewall` (the security service wouldn't hold it), `firewall-library` (it couldn't, as the library that writes its rules, libnftables, couldn't be loaded), `stopped-often` (5 starts in 10 minutes, none of them for one of those), `service-away` (the security service went from the bus, so its line was let go until it's back); any other word is left out. `stopped: true` while its line isn't started again, having started 5 times in 10 minutes ("Why it's off"); it's left out when false |
| `RemoteDoorLog(text)` | a line in Security Center |
| `RemoteDoorLogAs(kind, text)` | the same, with what it's about for the company's log ("Rules"): `in`, `out`, `dropped`, `refused`, `parts`, `files`, `send`, `print`, `clipboard`, `mic` (anything else, the security service's own kinds too: `door`) |
| `FenceRemoteLine(pid) → why` | the line, started (pid, the shell's own child) in its own scope: the security service puts that scope in the kernel firewall's `remote_line` ("Held in the firewall"); waits up to 3 s for systemd-run to move it there; `""` once it holds, else why not, and then the shell stops the line without starting it (a why that starts "the firewall" is the firewall's refusal: `trouble` `firewall`) |
| `RemoteSecondStepAsked(keyId) → bool` | after a right password: is the second step asked of this paired app now (unreadable file: yes) |
| `CheckRemoteCode(keyId, code) → why` | the second step's six numbers from this paired app, for the shell's own person: `""` (right), `wrong`, `none` (not set up, or its file can't be read), `too-many` |

Control Panel calls `OpenRemotePairing(may)` (the administrator's
password), `CloseRemotePairing`, `ForgetRemoteApp(key)` and
`SetRemoteAppMay(key, may)` (use asks the password; see doesn't) and
`SetRemoteComeBack(seconds)` (120 to 28800; longer than now asks the
administrator's password, shorter doesn't) and `SetRemoteEndAfter(seconds)`
(0, never, or 3600 to 86400; later than now, or never, asks the
administrator's password, sooner doesn't); both refuse while the company's
file sets them. `SetRemoteRules(json)` and `SetRemoteCompanyKey(key)` are
the rules for work ("Rules"). Longer and later are polkit's
`org.zirah.security.remote-longer` (the password card: "To let sessions
from other computers last longer."), shorter and sooner `remote-off`. The status JSON's `desktop` has
`apps` (each with `knock`: `old` or `own`, "A knock of its own"; never the secret), `pairing {open, until, may}`, `print` (the running line's as it
said it; while no line says it, off or stopped, the security service
makes it from the keys it saved, as keys.rs `print_of` does, for the
one whose line it is, the caller while it's off; `""` only while no
key was ever made), `sessions`, `away`,
`comeBack` (600 unless the owner chose), `endAfter` (0 unless the owner
chose), the company's when its file sets them, `rules` ("Rules"), `trouble` (the shell's, as above; `""` unless remote desktop is
on, and Remote access shows it in the Remote desktop card) and `stopped`
(the shell's, as above; false unless remote desktop is on: Remote access
says "Stopped · still turned on" with Try again, and the top bar's Remote
isn't lit). When pairing opens, the shell makes the six numbers
(`QRandomGenerator::system()`), shows them on its card at the top right
with Stop pairing, and sends `pair-open` to the line.

## Line ↔ screen's program (the socket the shell made)

A stream: each message is a u32 big-endian length (of kind + body), a kind
byte, then the body.

From the screen: `0x01` HELLO JSON `{"width", "height", "encoder", "codec", "fps"}` ·
`0x02` FRAME u32 frame, u8 (bit 0: a key frame; bit 1: as big as the
encoder's speed lets it: "The picture", the speed), then the frame (see "The picture") ·
`0x03` TILES (the body of a tiles stream) · `0x04` SCREEN u16 w, u16 h ·
`0x05` CLIPBOARD text · `0x06` FEED_FRAME, `0x07` FEED_TILES, `0x08`
FEED_SCREEN (u8 feed, then as FRAME, TILES and SCREEN: another of the app's
windows) · `0x09` SCREENS JSON ("Several screens") · for work: `0x25`
LAYOUT_SET `{"layout", "variant", "ok"}` · `0x26` SOUND one Opus packet of
20 ms · `0x27` MIC `{"on", "why"}` · `0x28` CLIP u8 what, the copy · `0x29`
CLIP_SET u32 n, u8 ok · `0x2a` POINTER_LOOK u8 feed, then as the app gets it
("One pointer"; the door checks it and sends it on only to an app that
offered `"pointer"`).

To the screen: for work: `0x0a` LAYOUT `{"layout", "variant"[, "options"]}` · `0x0b` TEXT
UTF-8 · `0x0c` ASK u8 (1: the lock and power menu, 2: the microphone on,
3: off) · `0x0d` SOUND u8 (1: the app plays the sound) · `0x0e` MIC (a MIC
datagram as it came, checked) · `0x0f` CLIP (a CLIP body, checked) · `0x10` CREDIT u16 (frames it may make now; it waits for
credit, and never sends a frame without one: the door gives one back for
each frame, when the line has room again) · `0x11` RATE u32 kbit/s · `0x12` REFRESH · `0x13` MODE u8 (0 sharp
text, 1 smooth motion) · `0x14` VIEW u16 width, u16 height, u16 scale in
120ths (the app's window, "The app's window") · `0x15` SHOW u8 count, then
each window's screen · `0x20` KEY · `0x21` POINTER · `0x22` BUTTON ·
`0x23` WHEEL (bodies as below) · `0x24` CLIPBOARD · `0x30` GO u8 (1 see and
use, 0 see only), u8 (1: the app offered `"pointer"`, "One pointer") ·
`0x31` STOP.

## The seal

- QUIC (RFC 9000) on one UDP port per network (Control Panel › Remote access),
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
answers it, so to a stranger the port looks closed. A tag is the same
each time the same datagram is sent, so a first packet (a QUIC Initial)
is taken once: its tag is kept for at least 30 minutes (an hour unless a
flood of new first packets, which takes the key, comes), over UDP and TCP
alike, so nobody can make the Zirah start handshakes with packets they
recorded in that time of the line's run (the record is in memory: a line
started again has none). Only QUIC version 1 is taken. The key is
`HKDF(salt "zirah-remote knock own v1", the pairing's knock secret)`, which
only that paired app and this Zirah know ("A knock of its own"); an app
paired before it had one knocks with `HKDF(salt "zirah-remote knock v1", the
Zirah's Ed25519 public key)`, taken only while such a pairing is left. While
pairing is open, the Zirah also takes `HKDF(salt "zirah-remote knock pairing
v1", "")`; once it closes, that key takes no first packet, only the pairing
connection's own later packets, for 20 s (time to give it its knock secret).

## A knock of its own

From Zirah 0.9.14 and Zirah Remote 0.1.2, each pairing has a knock secret
of its own, so the knock no longer rests on the Zirah's public key (which
anyone who ever saw it knows: an old paired computer, a probe's keys, a
relay): to everyone but the apps paired with it, the Zirah's port looks
closed.

- **The secret**: 32 random bytes for each paired app, made by the security
  service when the app is paired (`RemotePaired`; paired again, a new one)
  or, for a pairing from before, the first time the door asks
  (`RemoteDoor`). Kept in `/var/lib/zirah-security/remote/<uid>.knock-<the
  app's Ed25519 key>` (root's, 0600, in the 0700 folder) as its 64 hex
  digits, a newline, the pairing's `since` (when it was paired, the pairing
  it was made for) and a newline; anything else there can't be read.
  Written once, never in the service's saved state; overwritten and removed
  when the app is forgotten (Forget, or 6 months unused), and at the
  service's start for any whose app isn't paired. One made for another
  pairing of the same app keys (its `since` isn't this pairing's) is
  overwritten and made again while the pairing is `old` (no app can hold
  it yet); once it's `own` it's used as it is (what its app knocks with).
  Its knock key: `HKDF(salt "zirah-remote knock own
  v1", secret)`; through a relay `HKDF(salt "zirah-remote knock relay v1",
  secret)` ("Through a relay").
- **Old or own**: each paired app is `old` (its app knocks with the public
  key's) until it has shown it holds its secret, then `own`. The line
  takes the public key's knock only while any pairing is `old` (none left:
  the port says nothing even to someone who knows the Zirah's public key),
  each pairing's own always, and the pairing key only while pairing is open.
  A first packet costs at most one HMAC for each of those (2 + the
  pairings); the later packets of a way in, one (the key its first packet
  knocked with, tried first).
- **Giving it** (Zirah → app, on the sealed control stream): an app that
  takes one offers `"knock"` in HELLO. The line sends `0x15` KNOCK
  `{"secret": <64 hex>}` right after HELLO_BACK to a paired app whose
  pairing is `old` (before the password: TLS has already proved it holds
  the pairing's private key, and a knock lets nobody in), and on the pairing
  connection after PAIR_DONE, once the shell's next app list brings the new
  pairing's secret (5 s at most; none in time, and its first sign-in brings
  it). The app keeps it with the pairing, as its own private key is kept,
  then sends `0x16` KNOCK_GOT `{}`; from then on it knocks with it alone.
  On the pairing connection it then waits (3 s at most) for the Zirah to
  end that connection, as the line does once it has heard KNOCK_GOT: a
  connection let go at once sends nothing more, and the word would be lost.
  A connection that got its secret at sign-in goes on knocking as it began
  (with the public key's): when that leaves no pairing `old`, the line
  keeps the public key for the later packets of the connections it let in
  that are still live (never a first packet), from their addresses alone
  (as QUIC sees them: a UDP source, a TCP connection's, a relay's flow),
  and only till they end; one of those that moves to another address ends
  (its app comes back with its own). Through a relay the relay keeps the
  key in KEYS meanwhile, or it would forget the flow (a new flow it makes
  with it is dropped at the Zirah's side). The pairing key, kept a while
  once pairing closes, is kept so too: for the pairing connection's address.
  The line tells the shell `knock-held {"key"}`, the shell the security
  service (`RemoteKnockHeld`, the shell's door only, as `RemotePaired`), which
  marks it `own`; the line has already stopped taking the public key for it.
  A KNOCK_GOT lost on the way: the app knocks with its secret next time, and
  a connection whose first packet matched a pairing's own key counts as
  held too (`knock-held` again).
- **No going back**: once the TLS handshake says which paired app it is, a
  connection from an `own` app that knocked with the public key or the
  pairing key, or from any paired app that knocked with another pairing's
  secret, is closed with END `knock` (the shell's log says once for each
  app: "a paired app knocked with a knock that isn't its own (the old way, or
  another pairing's), so it wasn't let in; if it lost its knock secret,
  forget it on this Zirah first, then pair it again"). The app takes `knock`
  as not paired, and says so: "Forget it on the Zirah first, then forget it
  here and pair again" (while the Zirah still lists it, pairing again isn't
  taken). Over UDP, which key a connection knocked with is kept for its
  first packet's source and QUIC connection id together (quinn's
  `orig_dst_cid`, the client's own, after a Retry too), from datagrams QUIC
  takes alone (1200 bytes at least), the first said for those kept: someone
  who sends from the app's address without its connection id writes nothing
  over it. 4096 are kept, the oldest going first (never all at once). One
  not kept (gone under a flood) says nothing: no END `knock` for it, and
  TLS, the proofs and the password decide (the list of keys taken still
  holds the rest: with no pairing `old` and pairing shut, the public key and
  the pairing key are taken by nobody). Over TCP the same, by the TCP
  connection's first frame. Through a relay never: the relay has every
  relay key and may tag a packet again, so there a key says nothing of the
  app, neither that it knocked wrong nor that it holds its own.
- **Apps from before** (remote-v0.1.0, v0.1.1) offer no `"knock"`: they get no
  KNOCK and go on knocking the old way, taken while their pairing is `old`.
  Control Panel › Remote access shows such a pairing with "Update Zirah
  Remote on <name>: it still knocks the old way".
- **A secret lost on the Zirah**: a new one is made only for a pairing still
  `old` whose file isn't there at all (a pairing from before 0.9.14); it
  gets it at its next sign-in. A file that's there but can't be read is
  never made again (it may read the next time, and its app may hold it):
  none is given and the file is kept. A pairing that is `own` never gets a
  new one (it would shut its app out for good) and stays `own` (never back
  to the old way): without its secret its app gets no answer, the log says
  so once ("…'s knock secret was lost on this computer; to connect it
  again, forget it on this Zirah first, then pair it again", or "…can't be
  read…"), and Control Panel › Remote access shows it under the app. Its
  file not there at all: "<name> gets no answer: its knock secret is gone
  from this Zirah. Forget it here first, then pair it again" (the status
  says `knock` `lost`). Its file there but unreadable (it can't be opened,
  or what's in it isn't a secret): "<name> gets no answer: this Zirah
  can't read its knock secret right now. Restarting the Zirah may help; if
  it doesn't, forget it here, then pair it again" (`knock` `unreadable`:
  the file is kept, and once it reads the app connects as before, so
  forgetting it first would lose a pairing that may come back). The status
  never has the secret. A secret that can't be made (no randomness, a full
  disk): the app is given none.
- **Going back to 0.9.13, and forward again**: 0.9.13's security service
  keeps each pairing as saved and changes it in place (what an app may do,
  when it was used), so `"knock": "own"` stays; one it pairs again is a new
  pairing, `old`. It never touches the secrets' files. Its line reads a
  pairing with `"knock"` like any other, but knows the public knock alone:
  an app holding its own gets no answer from a 0.9.13 Zirah, directly or
  through the relay (which it gives the public relay key alone), until the
  Zirah goes forward again; nothing is lost meanwhile. Forward again, each
  pairing knocks as it did, with the same secret; one forgotten on 0.9.13
  has its secret wiped when the service starts; one paired again there
  with the same app keys (forgotten first or not) is a new pairing, `old`:
  the secret kept for those keys from before isn't its pairing's (its file
  has the `since` before), so it's overwritten and a new one made, which
  its app takes at its next sign-in, the old way until it holds it. On the
  app, zirahs.json saved by an app of 0.1.1 or older loses the secrets (it
  drops what it doesn't know), so each is kept in knocks.json as well, with
  its Zirah and when it was paired: taken back from there for that same
  pairing, never for one paired again. The relay keys are made from the
  secrets each time, never kept. Tests: tst_remotesecond knockAcross0913
  (0.9.13's own code, tests/knock0913.h) and the app's store tests (0.1.1's
  store, copied).
- **What's left** (accepted): a first packet recorded on the way can be
  sent again once the line has forgotten it (after a restart of the line,
  an hour, or 30 minutes under a flood of new first packets: "The knock"
  above); the Zirah then starts a handshake it can't
  finish (it takes only paired apps' keys), and costs that much. No time
  goes into the tag to stop it: an app with a wrong clock would be shut out.
- **What's seen through a relay** (accepted for now): each of an app's
  packets to the relay names its pairing's relay key by its 8-byte id, in
  the clear, the same on every network and every day (before 0.9.14 one id
  stood for all of a Zirah's apps, which already told a one-person Zirah's
  flows apart from others). Someone on the path between the app and the
  relay (a café's network, a provider) learns one device's relay flows by
  it, and can link them across networks and days. The relay learns that
  too, and which Zirah each flow is for, the app's address, and each
  flow's times and sizes; never what's inside (sealed end to end) nor the
  app's own key. A key for each day isn't the answer: an app with a wrong
  clock would lose the relay without a clear reason, KEYS would hold too
  few pairings for a Zirah many people use, and the id would still be the
  same all day and linked by the relay across days. The better fix, for a
  later version, is a change to the relay's protocol: an id sealed to the
  relay (only the relay can read it, different in every flow), so nobody
  on the path can link one flow to another.
- What it doesn't change: the knock is a gate before the seal, never part
  of it. A paired app, or someone holding one's secret, still meets TLS,
  which takes paired apps' keys only, then the proofs and the password.

## Over TCP

For networks that let no UDP through (many hotels, trains and offices): the
same QUIC line, packet for packet, inside one TCP connection. Each packet
goes as a 2-byte length (big-endian) and the packet; the app's packets end
in the knock's tag, as on UDP. Nothing else changes: the seal, the keys
pinned at pairing, the proofs, pairing, signing in and the second step are
the ones above, so nothing weaker is ever taken over TCP.

- **The app** tries UDP first. If nothing at all has come back after 1.5 s
  (or UDP gives up), it also opens TCP to port 443 of the same address; the
  first handshake done is the line. A clear answer on UDP (a changed key,
  not paired) is said at once. "This connection" says which way it went.
- **The Zirah**: the line listens on TCP 4741 as well. While remote desktop
  may be reached on this network, and only while the line itself listens on
  TCP 4741 (no other program), the firewall sends TCP 443 for this computer
  there (`remote_web` and the `prerouting` chain in `/etc/nftables.conf`);
  not where another program listens on TCP 443 itself (the log says which).
  TCP 4741 itself is shut: only what was sent there from 443 gets in. From
  outside its own network, the Zirah's router must pass TCP 443 to it.
  The line's walls (zirah-seal, spec `remote-line`: Landlock, and seccomp
  for what Landlock doesn't see: TCP Fast Open, streams that aren't plain
  TCP) let it take TCP port 4741 and no other, and connect to nothing over
  TCP; a kernel whose Landlock can't (before 6.7) doesn't start it.
- **The knock over TCP**: the first packet must come within 2 s: a QUIC
  Initial with a right tag, never taken before. Otherwise nothing is said
  and the connection is closed when its 2 s are up, whatever was sent (so
  a stranger sees TCP 443 take a connection, never a byte, and the same end
  every time; unlike UDP, a TCP port that takes connections isn't hidden).
  After that every packet needs its tag (one without ends the connection
  at once), and the QUIC handshake must be done within 12 s. At most 16
  connections, 4 from one place (an IPv4 address, an IPv6 /64), of them at
  most 2 knocked and still in their handshake; when full, the oldest that
  hasn't knocked yet, from the place with the most of those, makes room,
  else the same of those still in their handshake: a line that's in is
  never pushed out. A first packet already there when the connection is
  taken counts at once. One with
  nothing for 25 s is closed (QUIC sends something every 4 s on a live
  line). QUIC sees each TCP connection at an address of its own (its IP, a
  port the line gives it) and never moves a line from one to another (no
  migration over TCP).
- **Nothing queues**: when a connection's queue is full (32 packets, and on
  Linux and macOS 16 KB unsent in the system's buffer, TCP_NOTSENT_LOWAT),
  packets are dropped, as a busy UDP path drops them. QUIC's loss recovery
  and the line's rate slow down: the picture skips, never lags behind.
- **A network that opens sealed lines to look inside** answers on 443 in
  the Zirah's place (a TLS alert, an HTTP page), as does a network's
  sign-in page or another device at that address (a router). The app sees
  bytes that aren't the line's frames and says so ("Something else answered
  in the Zirah's place", with each of those and what to do); it never
  connects through it.

## Through a relay

For a Zirah nobody can reach directly (an office behind a company's NAT
and firewall, a home without a port passed through): a relay that the
company (or the person) runs itself, `zirah-relay`, at an address both
sides can reach. The Zirah keeps a line open to it; apps reach the Zirah
through it. The relay carries sealed packets and sees nothing inside: the
seal, the keys pinned at pairing, the proofs, signing in and the second
step are the ones above, end to end between the app and the Zirah. A
relay that is taken over can drop or delay packets, learn who talks to
which Zirah and when, and how much; never the picture, the input, the
password or a private key. What it does learn: each Zirah's public
Ed25519 key, when it links (its TLS key, which the relay checks against
its list), and the relay knock keys (KEYS). Each pairing's direct knock key
is made from its own secret, never given to the relay ("A knock of its own"),
so a relay that is taken over can't knock on the Zirah's own port; only
while a pairing is left from before (its app not updated yet) is the
public-key one taken there too, which the relay can work out, as anyone who
ever saw this Zirah's public key can: then it gets no further than TLS, which
takes paired apps' keys only.
The relay's files never hold a Zirah's key (its list keeps their SHA-256).
No pairing goes through a relay: pairing is where the app reaches the
Zirah itself. (Its administrator's guide: src/remote/relay/README.md.)

**The setting** (Control Panel › Remote access › Relay, the
administrator's password): the relay's address, `host` or `host:port`
(port 443 unless said), for a name whether the relay is inside the
office or on the internet ("Inside or outside, once", below), and the
relay's key in full: its Ed25519 public
key, 64 hex digits (`zirah-relay key` prints it). The full key, never a
short print: the Zirah pins it, and nothing else is the relay. The page
shows this Zirah's own key (64 hex, Copy), which the relay's administrator
adds with `zirah-relay allow KEY [NAME]` (which refuses a key anyone could
sign for, as the security service's weakKey: of small order, or y ≥ p).

**The link** (the Zirah to the relay): QUIC v1, TLS 1.3 with the same seal
(X25519MLKEM768, raw Ed25519 keys both ways, no resumption), ALPN
`zirah-relay/1`, server name `zirah-relay`. The relay takes only Zirahs
whose keys are on its list (others get TLS's alert, and the Zirah says
`not-allowed`); the Zirah takes only the relay key it was given. Neither
side greases QUIC's fixed bit on the link, so every link packet's first
byte is 0x40 or more. No MTU probes on the link: its packets are 1200
bytes at most. Over UDP the relay proves the Zirah's address first
(QUIC's Retry), takes at most 2 link handshakes under way from one place
and 64 in all, and never lets a link move to another address (a Zirah
whose NAT changed links again). UDP to the relay's port first; if no
handshake is done within 3 s, TCP to port 443 of the relay (frames as in
"Over TCP"). Kept up every 15 s (idle after 45 s); when it drops, tried
again after 1 s if it was up for 30 s or more, else after 1, 2, 4 … 60 s
as when it gets nowhere; at once when the setting changes (another relay,
or its addresses looked up again without the one it's linked to: the
network changed). The link's MAC keys come from TLS's exporter
`EXPORTER-zirah-relay-link-1` (32 bytes, E): HMAC-SHA256(E, "zirah-relay
from zirah") for the Zirah's packets, HMAC-SHA256(E, "zirah-relay to
zirah") for the relay's.

**The link's knock**: each link packet from the Zirah ends in a 16-byte
tag as an app's do ("The knock"), under `HKDF(salt "zirah-relay knock v1",
the relay's Ed25519 public key)`, which only the Zirahs given the relay
know; the relay's link packets to the Zirah have none. The relay drops an
untagged one without a word and takes each first packet (Initial) once
(a record of its own, as the Zirah's), so to strangers its port looks
closed. A Zirah given another key than the relay's gets no answer either:
it says `unreachable`, not `key-changed`, which it says when something
does answer at the relay's address with another key (someone in between),
and then still tries the other addresses and TCP (anyone between can
answer so, and `key-changed` stays the outcome only if none links). A
refusal ends a try only once the relay proved its key (TLS 1.3's
CertificateVerify, which comes before it would refuse the Zirah's): a
close before that can be anyone's, as an Initial's keys are no secret,
and is taken as no answer.

Control on one bidirectional stream the Zirah opens, as the app's control
stream (a kind byte, a u32 big-endian length, JSON; 32 KiB at most):

| kind | way | JSON |
|---|---|---|
| `0x01` HELLO | Zirah → relay | `{"v": 1}` |
| `0x02` OK | relay → Zirah | `{"flows": 64}` (the most flows it carries for this Zirah) |
| `0x03` END | relay → Zirah | `{"why": "other-version"|"full"|"forgotten"}`, then the link is closed with the same word; `forgotten` (not on its list) the Zirah says as `not-allowed`. A Zirah taken off the list while linked, or linking again, isn't sent END: its link is closed at once with the word `forgotten` |
| `0x04` FLOW | relay → Zirah | `{"flow": n, "from": "ip:port", "via": "udp"|"tcp"}`: a new flow, sent before its first packet; `n` random (1 to 2^32−1, none in use), so it says nothing of other Zirahs' flows |
| `0x05` GONE | either way | `{"flow": n}`: the relay forgot it (idle 30 s, its TCP connection closed, its key gone from KEYS), or the Zirah closed it |
| `0x06` KEYS | Zirah → relay | `{"keys": ["<64 hex>", …]}`: the relay knock keys, at most 256, right after OK and again whenever they change; each list replaces the one before |

A relay that stops (or restarts) closes its links without END: its Zirahs
link again as after a drop. A control message the relay can't write
within 10 s (a Zirah that reads none) ends the link.

**The relay knock keys**: an app tags its packets through a relay with a
relay knock key, never with a key that knocks on the Zirah directly, so
the relay, which checks the tags, is never given one that does (though
while a pairing from before is left it can work out the public-key one: see
above). A relay knock key is `HKDF(salt "zirah-remote knock relay v1", ikm)`,
expanded as the knock's keys (info `zirah-remote knock key`, 32 bytes): one
for each pairing, ikm its knock secret, and while a pairing from before is
left one more, ikm the Zirah's Ed25519 public key (at most 255 pairings' in
a KEYS, with that one). An app's
packets name the key they're tagged with by its id, the first 8 bytes of
SHA-256("zirah-relay id v2" ‖ the Zirah's Ed25519 public key (32 bytes) ‖
key), so the relay checks one tag for each. The id is bound to the Zirah:
the relay works out each id of a KEYS from the key that Zirah's link
proved (TLS), and the app from the Zirah key it pinned at pairing, so a
Zirah that says another's key (it can work that one out from its public
key until each pairing has its own, or learn a pairing's) only gets an id of its own for it,
which no app of the other's names: never the other's flows. Until a
Zirah's KEYS has come, the relay makes no flows for it. An id another
linked Zirah has already (two the same: 2^64 to one) isn't taken (and the
relay logs it). With a key for each pairing, the id tells one pairing's
packets from another's, and the relay (and anyone watching apps' packets
to it) can tell which packets are the same pairing's, though not whose;
apps from before all name the one public-key id. Each flow keeps its key, and its packets are checked with
that one alone. New KEYS without a flow's key: the flow is forgotten
(GONE).

**Packets** on the relay's UDP port, told apart by their first byte:

| first byte | from → to | the rest |
|---|---|---|
| `0x01` | app → relay | the relay knock key's id (8 bytes), the QUIC packet, the knock's tag (that key's) |
| — | relay → app | the QUIC packet, as the Zirah sent it (no first byte) |
| `0x02` | relay → Zirah | the flow (u32 big-endian), the QUIC packet, the knock's tag as the app sent it, the relay's MAC: HMAC-SHA256(to-Zirah key, flow ‖ packet ‖ tag), its first 8 bytes |
| `0x02` | Zirah → relay | the flow, the QUIC packet, the Zirah's MAC: HMAC-SHA256(from-Zirah key, flow ‖ packet), its first 16 bytes |
| `0x40`… | Zirah ↔ relay | the link's own QUIC (the Zirah's with the link's knock tag) |

At IPv6's least MTU (1232 bytes of UDP), an app's 1200-byte first packet
goes as 1225 bytes and on to the Zirah as 1229; the Zirah's packets come
back as 1221. A Zirah takes `0x02` packets only with the relay's MAC (and
over UDP only from the relay's address), so nobody else can send it
packets for its flows.

Over TCP (the relay's TCP 443): the same, each as a frame of "Over TCP".
A connection's first frame says what it is: `0x01`, an app's (one flow;
every frame after it the same Zirah's; the relay's frames to it are QUIC
packets as they are), or a link's tagged first packet (the Zirah's link
over TCP, with its `0x02` frames on the same connection). Until then the
relay says nothing and closes the connection 2 s after it came, whatever
was sent; it holds at most 4 such from one place and 256 in all (the
oldest of the place with most go first, at once), 2 links halfway through
their handshake from one place, each done within 12 s, and 16384
connections in all (one more is closed at once); a link's connection with
nothing for 25 s goes, and so does it when its link does.

**The relay** checks each app packet's tag with the relay knock keys of
the Zirah it names (its KEYS), and drops what is untagged without
answering, so to strangers its UDP port looks closed. A flow is made only
by a tagged QUIC v1 Initial it has never seen (its own replay record, as
the Zirah's); a packet of no flow that isn't one is dropped. Flows are by
the app's address and the Zirah (UDP) or by the connection (TCP). Over
UDP a new flow's address isn't proven (anyone with a relay knock key can
write any address on a packet), and until it is the flow counts toward
none of the limits below, its app's packets don't keep it (it goes 10 s
after it came), no more than 3 times the bytes that came from that
address go back to it, and a Zirah has at most 16 such, the oldest going
(GONE) for a new one. It's proven once the app sends a packet to a
connection id the Zirah gave on it (the source id of the Zirah's Retry or
Initial, 8 bytes at least: only what gets the Zirah's packets at that
address knows it); then it counts, and is forgotten if there's no room
for it. Over TCP the connection proved it. Limits, each in
`/etc/zirah-relay/relay.json`, of proven flows: links 1000; flows per
Zirah 64; flows from one place (an IPv4 address, an IPv6 /64) 8, and at
most 10 new a minute; each flow at most 60 Mbit/s each way; a flow whose
app has sent nothing for 30 s is forgotten (GONE; the Zirah's packets
don't keep it).
Only packets with the link's MAC go on to apps, and over UDP only from the
link's own address, over TCP only on the link's connection: nobody can
make the relay send for a Zirah by writing its address on a packet. A
Zirah that links again replaces its old link (whose flows go with it).
The relay keeps no packets and logs links coming and going and how many
flows each carried (every 10 minutes, how many each has), never what's in
them nor the apps' addresses. Its list of Zirahs
(`/etc/zirah-relay/allowed.json`, `{"v": 1, "zirahs": [{"sha256": "<64
hex>", "name", "added"}]}`, written by `zirah-relay allow`) keeps the
SHA-256 of each one's key; a Zirah's id in its log and `list` is the
first 8 bytes of it.

**The Zirah**: the line's third way in, next to UDP and TCP: each flow is a
connection at an address of its own, `[100::L:L:F:F]:443` (RFC 6666's
discard prefix: never a real address; the link's number and the flow's,
so a new link's flows never meet an old one's), with migration off, QUIC
v1 only, a Retry first for each through the relay over UDP (its app's
address proved before any handshake, and the relay counts the flow from
the app's answer; over TCP its connection proved it), and the same limits
as the other ways in, but connections not
live yet counted apart: 3 by UDP and TCP, and 3 through the relay, so
handshakes the relay (or anyone with a relay knock key) starts never keep
others out. Each packet's knock tag is checked again, with the relay
knock keys alone (a direct key's tag is never taken through the relay,
nor a relay key's directly) and the same replay record as UDP and TCP,
and the knock layer keeps which key each app's first packet had (for
refusing older keys once there are newer). Only apps already paired are
taken this way (TLS refuses any other key; pairing never). A packet that
comes before its flow's FLOW waits for it (8 a flow, 64 flows, 3 s at
most). When the Zirah is done with a connection it says GONE. The shell
sees `path` `relay` or `relay-tcp` (the app's way to the relay) and the
app's own address from FLOW, as the relay says: it counts wrong passwords
through the relay by the app's key and all through the relay together,
never by that address. HELLO_BACK gets `"relay": "host:port"`, the relay's name as given
and the port of its first address, only when the Zirah has a relay and
only for an app already paired (one pairing hears it when it comes back
to sign in). The
line never looks up a name (its walls show it no resolver): the security
service looks up the relay's host (each 10 minutes and when the network
changes) and gives the addresses. The line's walls for this are the
seal's spec `remote-line-relay`: `remote-line` and TCP to port 443,
nowhere else; its firewall rules let it reach the relay's addresses and
nothing more, in the app firewall (OpenSnitch's engine) and in the
kernel's, as every line is ("Held in the firewall").

**The relay's addresses come from DNS**, as any name's do, and nothing
there proves an answer (no DNSSEC asked). So whoever can answer for the
name on the network the Zirah is on (its Wi-Fi, its DNS server, someone in
between) can do two things, and only these:

- *Keep the Zirah from its relay*: the line links to the addresses it was
  given, and at a wrong one nothing has the relay's key, which the Zirah
  pinned (it says `unreachable`, or `key-changed` when something answers
  with another key). Nothing the line sends there is any use to anyone: it
  is a TLS handshake that stops at the relay's key. Apps can still reach
  the Zirah directly where they could.
- *Widen the line's fence by the addresses it gave* (at the relay's UDP
  port and TCP 443; 16 at most, with this computer's own left out), and
  only by addresses of the kind set for the relay (below): the
  service puts what it looked up and kept in `remote_line4` / `remote_line6`. For a
  line as Zirah built it that is nothing more than the handshake above. It
  matters only for a line that is already taken over (someone's code
  running in it, past its seal): that one could then send what it holds
  (the picture, say) to that one address at those two ports, as well as
  to the relay's real addresses, the apps that reach it, and mDNS, where
  it could already.

That's accepted, with no change in what the Zirah does, because the pinned
key is what decides who the relay is: a false answer never gets a line
through to anyone who isn't the relay, or past its seal; and the widening
is worth something only to someone who has both taken the line over and
can answer this computer's lookups, which nearly always means being on the
path to the relay's real addresses too, where the taken-over line could
send the same. A relay given by its numbers (`203.0.113.5`, `[2001:db8::5]`)
is never looked up, and the Remote access page says so under the address.

**Inside or outside, once.** The administrator says, once, where the relay
is set (Control Panel › Remote access › Relay), whether it is inside the
office or on the internet; it is kept with the setting as `"where":
"office" | "internet"`, exactly these words. A name's answers are then
held to it, by one check (remote.cpp `RemoteAccess::relayKeeps(address,
key, where)`, the kinds in linerules.h `addressKind`):

- An office relay's name leads only to the office's own addresses: RFC
  1918's (10/8, 172.16/12, 192.168/16), 100.64/10 (carrier-grade NAT's, as
  VPNs use) and IPv6's unique local fc00::/7.
- An internet relay's name leads only to public addresses: none of those,
  and none kept back (192.0.0/24, 198.18/15, 240/4, fec0::/10; NAT64's
  64:ff9b::/96 only for a public IPv4 address; never RFC 8215's local
  64:ff9b:1::/48, which a local NAT64 can take anywhere). (Not known: which
  public addresses are the office's own, as its IPv6 prefix on the wire
  it's on.)
- Neither ever to loopback, link-local, a group, nothing (`::`, 0/8) or
  this computer's own addresses (looked at each time). IPv4 in IPv6
  (`::ffff:`) is its IPv4 address.
- Other answers are kept out of the line and the fence, and the status
  says so: `relay.keptOut` is the kind they were (`office` or `internet`),
  and the page says, say, "relay.example.com now points inside the office,
  but this relay is set as on the internet, so those answers aren't used.
  Ask your administrator." (the log says it once each time it starts).
  With no answer of the right kind, the line has no address for the
  relay, as for a name that has none.
- A relay given by its numbers works either way: nothing is looked up,
  and no `where` is kept for it.
- When a name is first set, the page looks it up (as the service does:
  resolved, over DNS alone), picks the kind when all answers are that one
  (answers of both kinds pick nothing: it says so, and the administrator
  picks), shows it, and saves it only when the administrator does. A name
  set in 0.9.13 has no `where`: the first lookup that answers after the
  update picks it only when all its answers are one kind; it is kept as
  `"guessed": true` and logged, and the page shows "Check: inside the
  office?" (or "on the internet?") until an administrator saves the relay.
  A first lookup of both kinds decides nothing (one false answer inside
  the office mustn't take the line there): it is kept as on the internet,
  `"guessed": true, "mixed": true`, so only its answers on the internet
  are used, and the page shows "Check: inside the office?" and says why,
  until an administrator says. Later lookups never guess again.
- In the security service's state.json, `remote.relay` stays as 0.9.13
  keeps it, `{"host", "port", "key"}`, since 0.9.13's check takes no other
  field and takes a relay with one for none at all. The where is in a
  file of its own, root's, in the service's folder:
  /var/lib/zirah-security/relay-where.json, `{"host", "key", "where",
  "guessed"?, "mixed"?}` (no file for a relay by its numbers, or none),
  used only while its `host` and `key` are the relay's. 0.9.13 writes
  state.json again with only what it knows, but never this file, so going
  back to 0.9.13 and forward again keeps the relay, its port, its key and
  where an administrator said (or the guess), and a relay 0.9.13 set
  meanwhile (another host or key) is guessed afresh (tests/remote0913.h
  holds 0.9.13's check, from 8548c1f6, for tst_remotesecond's
  `relayBackAndForth`). D-Bus (`SetRemoteRelay`) and the status say
  `where`, `guessed` and `mixed` in the relay object itself, as above.

The shell's messages for it:

| kind | way | JSON |
|---|---|---|
| `start` | shell → line | the fields above, and `"relay": {"name": "relay.example.com", "addresses": ["203.0.113.5:443", "[2001:db8::5]:443"], "key": "<64 hex>"}` (none, `{}` or `null`: no relay); at most 16 addresses |
| `relay` | shell → line | the same object (bare, as in `start`'s; `{}` for none): the addresses changed. The line takes another relay or none too, relinking at once; the same object again, or the same addresses in another order, changes nothing, and new addresses that still have the one it's linked to leave the link up (the shell starts the line again for another relay all the same, for its walls) |
| `relay` | line → shell | `{"state": "linking"|"linked"|"refused"|"unreachable", "why": "", "via": "udp"|"tcp"|"", "address": "ip:port"|""}`, each time it changes: `linking` when it starts and after a drop; `linked` with `via` and the relay's `address` it's linked at; `refused` with `why`, `via` and `address`: `not-allowed` (this Zirah's key isn't on its list, or it was forgotten there), `key-changed` (something answered there with another key than the one given), `other-version`, `full`; `unreachable` when nothing answered on any address, over UDP or TCP (the relay off, its ports closed, or the key given not its key) |

The security service's: `RemoteDoor()` gets `relay` as in `start`;
`SetRemoteRelay(json)` (`{"host", "port", "key", "where"}` or `{}` to
remove: the administrator's password to set, none to remove; `where`
needed for a name, and a guess it ends) from Control Panel; the
status JSON's `desktop` gets `relay` `{"host", "port", "key", "where",
"guessed", "mixed", "keptOut", "state", "why", "via"}` (state from the shell's `RemoteDoorState`, which gets
`relay` as the line said) and `ownKey` (this Zirah's Ed25519 public key,
64 hex: while remote desktop is on, the line's, only to the one who
turned it on; while it's off, the caller's own, once made, as a relay is
often set up first).

**The app** learns the relay from HELLO_BACK's `relay` (`"host:port"`, only
when the Zirah has one: none said, none kept), each time it reaches the
Zirah by its saved keys (never while pairing: the Zirah says it only to
apps paired already), and keeps it with that Zirah: only a DNS name (letters,
digits, hyphens, dots), an IPv4 address or [an IPv6 one], and a port;
anything else is no relay. It looks the relay's name up itself, and never
goes to an address of its own computer's (loopback, or one of its
interfaces': getifaddrs, and on any system one a UDP socket connected
there takes as its own), nor an unspecified, multicast, broadcast or
link-local one. It tries the relay 2 s after it starts trying the
Zirah's own addresses, at once if the last line went through the relay
or when those have all given up; the first handshake done is the line,
else the clearer answer of the two. Through the relay only with the keys
kept at pairing, its packets tagged with the relay knock key. UDP to the
relay first, TCP 443 to it after 1.5 s of nothing, as "Over TCP". What
stops a line through the relay before the Zirah has proved its key
(another key, TLS's refusal, another version) is taken as no answer:
anyone on the way could say those. The relay's address is never kept as
the Zirah's. "This connection" says "through the relay
(relay.example.com)"; when neither answered, it says the relay didn't
answer either, or doesn't carry this Zirah.

## Held in the firewall

The line is what strangers reach first, so the kernel's firewall holds it
as well as its seal and the app firewall, with a relay or without (since
0.9.14; before, only a line through a relay was): the app firewall's
engine lets everything through when it stops (its queue has bypass), and
OpenSnitch's rules aren't Zirah's. The rules are in a table of the
security service's own, `inet zirah_line` (src/securityd/linerules.h), not
/etc/nftables.conf's: the set `remote_line` (type cgroupsv2), the sets
`remote_line4` / `remote_line6` (address . protocol . port), the chain
`remote_line_out`, and the base chain `output` (filter hook at priority
filter, policy accept) that jumps to it. Its drop holds whatever another
table's chains accept.

- **The service's own table.** It has the kernel's flags `owner` and
  `persist` (Linux 6.9 and later; Debian 13's is 6.12): only the netlink
  socket that owns it may change it, so `flush ruleset` (nftables.conf's
  first line, so every load of the firewall: `systemctl restart` or
  `reload nftables`, `nft -f /etc/nftables.conf`) leaves it whole, and
  `nft` by hand, root's too, gets "Operation not permitted" for any
  change to it (reading it works). The service writes to it through one
  libnftables context that it keeps for its whole life (libnftables.so.1,
  the nftables package's own library, opened at run time), each write led
  by `add table inet zirah_line { flags owner, persist; }`: a no-op while
  it owns the table, taking it again when it has no owner. When the
  service stops, `persist` keeps the table, its rules and its sets as
  they were, with no owner; the first thing it does when it starts, before
  anything slower, is take it again and make it as Zirah has it in one go
  (the sets made if they aren't there, their elements kept; both chains'
  rules written again), so a line held before the restart stays held
  through it. While it has no owner, root can change it or take it away
  (`flush ruleset` then does); "The service gone" below is why no line
  runs then.

- **Its scope.** The shell starts every line in a scope of its own:
  `systemd-run --user --scope --unit=zirah-remote-line-<6 digits>
  --slice=app.slice -- zirah-seal <spec> --`, the spec `remote-line`, or
  `remote-line-relay` while a relay is set ("Through a relay"; systemd-run
  moves itself into the scope, then becomes the seal, then the line: one
  process). Its cgroup is
  `user.slice/user-<uid>.slice/user@<uid>.service/app.slice/zirah-remote-line-<n>.scope`,
  level 5. The line itself can't leave it: its AppArmor profile only reads
  /sys/fs/cgroup (and denies writing there, whatever a local addition
  says), it has no systemd (the seal hides the person's bus and user
  manager), and the seal's seccomp refuses clone3, so no
  CLONE_INTO_CGROUP (a cgroup folder's fd would pass AppArmor and
  Landlock by, and the person owns cgroup.procs there). Its sockets are
  that cgroup's. (The person's own other programs could move it; that
  takes a foothold outside it already.)
- **Held before it starts.** The shell calls `FenceRemoteLine(pid)` once
  the process has started, and keeps `start` (and anything else for the
  line) until the answer: the line opens no socket before `start`. The
  security service checks the pid is the shell's own child, its person's,
  and in such a scope; checks its table is its own and as Zirah has it
  (below); then adds the scope to `remote_line`. The set is never
  emptied for that, or for anything else the service does: a scope in it
  stays held (another line's, one stopping while the next starts). Any
  other answer: the line is stopped, never started without it, and
  started again in 5 s, as a line that stopped. It fails closed: a line
  that can't be held doesn't run.
- **Why it's off.** After 5 starts in 10 minutes its line isn't started
  again (the shell's `linestops`, remoterelay.h): remote desktop is
  stopped, still turned on, until Try again in Remote access (the shell's
  `org.zirah.Shell.TryRemoteDesktopAgain` on the session bus, from its own
  person's Control Panel: 5 more starts, and no password, as nothing else
  changes) or until it's turned off and on. A line sent away for the
  security service, or started again for another relay, didn't stop by
  itself and isn't counted. The shell says so in `RemoteDoorState`
  (`stopped`, told again when the security service comes back) and why in
  its `trouble`, and Remote access shows it in the Remote
  desktop card with what to do: `user-manager` when systemd-run ended
  (status 1) before the line was held, as it does when it can't reach the
  person's own service manager (log out and back in); `firewall` when the
  security service wouldn't hold it (restart the computer);
  `firewall-library` when it couldn't, as the firewall's library
  (libnftables) couldn't be loaded (restart the computer);
  `service-away` while the security service is away (below: it starts
  again by itself; over once it's back); else `stopped-often`. Stopped,
  the last reason is kept while it's one of the first three. It's cleared
  when the line is ready, on Try again, and when remote desktop is turned
  on.
- **nft takes a cgroup's number when it's added**, so a path must be
  there then: the rule (`socket cgroupv2 level 5 @remote_line jump
  remote_line_out`, in the output chain) is made with the set empty, and
  the scope is added each time a line starts (another scope, another
  number). A scope gone leaves a number that matches nothing (cgroup
  numbers aren't used again); nft can't name a gone cgroup to take it
  out, so it stays until the table is made again from nothing (after a
  restart of the computer). Whether a
  scope is in the set, the service asks the kernel by its path (`nft get
  element inet zirah_line remote_line { "<path>" }`, which nft turns into the
  number the same way), never by reading how `nft -j` prints the set's
  elements.
- **`remote_line_out`**: answers pass (`ct direction reply`: the reply side
  of a connection that came in, as the input chain let it); everything
  the line sends itself, new or not, only to `remote_line4` /
  `remote_line6`. Not `ct state established`: conntrack knows a flow by
  its addresses and ports, not its socket, so a line binding a port
  another program's UDP flow just left (resolved's to its DNS server,
  say) would pass by that one. The service fills them as the engine's
  rules say: mDNS (224.0.0.251, ff02::fb, UDP 5353; its library answers
  to the group, never one to one), the line's own UDP sockets on
  127.0.0.1 (its mDNS library's wake-ups), and while a relay is used, the
  relay's addresses at its UDP port and TCP 443; nothing at all when
  Remote desktop is blocked in Network Monitor (the link to the relay
  stops at once then too). Everything else from the scope is dropped and
  counted. Without a relay that's all a line needs: it never starts a
  connection of its own (its seal lets it connect over TCP nowhere).
  (What stays reachable by design: mDNS on the network, the kernel's own
  IGMP/MLD for the groups it joins, and answers to whoever reaches it
  first.)
- **The rules as Zirah has them.** A set holds nothing without the rules
  that use it, so before it holds a line, and at each look (below), the
  service takes its table (refused when another program owns it: no line
  is held then, and the ones it holds are stopped), reads `nft list chain
  inet zirah_line output` and `… remote_line_out` (the text: `nft -j`
  leaves the jump's `level` out) and compares them, counters aside, with
  its own: the output chain a filter hook at priority filter, policy
  accept, with the jump as its only rule, and remote_line_out's four
  rules exactly. Anything else (only possible while it had no owner: a
  rule put before the jump or in the chain, the jump gone or at another
  level, drop made accept) is made as Zirah has it again in one go (from
  nothing, with the line's scopes and where it may go, when a set there
  has another type); if that fails, no new line is held (`firewall`),
  and the lines it holds are stopped (cgroup.kill in each scope's folder).
- **Loaded again.** Loading the firewall again (`systemctl restart` or
  `reload nftables`, `nft -f /etc/nftables.conf`) makes a new inet zirah
  with every set empty, and nftables.conf's `flush ruleset` takes
  OpenSnitch's tables away too, until its engine finds them gone and puts
  them back; the line's table stays as it is, so the line is held all
  through it. The service fills inet zirah's sets again (open ports,
  remote_web, tailnet, cast_peers, Network Monitor's block): through
  nftables.service it's told (`FirewallLoaded`, root only; a drop-in
  usr/lib/systemd/system/nftables.service.d/zirah-security.conf, after its
  start and after a reload). By hand, the kernel tells it: it listens to
  nfnetlink's nftables group, and a change to inet zirah (the table made
  or gone, a chain or rule put in or taken out, a set gone) or something
  of inet zirah_line gone (the table, a chain, a rule, a set, or a scope
  taken out of `remote_line`, which the service never does itself) is
  looked at 50 ms later; its own writes to the sets aren't looked at, nor
  other tables' changes. A look finds a new inet zirah by its handle and
  fills its sets again, then looks at the line's table as above and that
  each scope is in `remote_line`; a scope missing is added back, and what
  it can't hold whole is stopped (cgroup.kill). Filling again never looks
  again, so it can't start itself over. Each minute the service looks the
  same way too, in case the kernel's messages were missed (too many at
  once counts as a change; the look runs all the same if it couldn't
  listen). Loading the firewall takes root.
- **The service starting again** keeps the scopes it fenced in memory
  only, so it looks once at once when it starts (the firewall may have
  been loaded while it was gone), and the scopes it looks for are also the
  person's `zirah-remote-line-<6 digits>.scope` folders that hold the
  line's own program (unsteered, as for its rules), 16 at most: an empty
  folder, or one with only other programs, has nothing of the line to
  hold and is left out, so such folders can't push the line's own past
  the 16.
- **The service gone** from the system bus (stopped, crashed, starting
  again): its table has no owner then, so root could change it or take it
  away (a load of the firewall then does). So no line runs meanwhile,
  direct or through a relay: the shell lets every line go at once ("The
  security service starting again" in "Coming back": the sessions in come
  back by themselves once it's back, with no password), its whole scope
  stopped if it isn't gone in 3 s. The service's own unit does the same
  whatever the shell does (it may be gone too, and a line may not heed
  SIGTERM): its `ExecStopPost=`, `zirah-remote-lines-stop`, which runs
  after a crash or a kill too, waits as long for the lines' scopes
  (`zirah-remote-line-<6 digits>.scope` in each person's app.slice) to go,
  then stops all of each one still there (`cgroup.kill`), before systemd
  starts the service again. The shell starts the next line, held, once the
  service is back and has made its table again (the first thing it does
  when it starts; no line starts before it answers). Meanwhile Remote
  access says why (`trouble` `service-away`, "waits for the security
  service"; the same words when it can't reach the service at all). If the
  service stays away (it keeps crashing, or it failed), the line stays
  stopped; after 30 s the shell also shuts the door (its kept sessions end
  as when it's turned off), and opens it again when the service is back
  and says it's on.
- **When the service starts again** (each time, the sessions in a line come
  back by themselves, in about 9 s: the line lingers 2 s for its END, the
  shell starts the next one 5 s after, and the apps try every 1, 2, 3, then
  5 s):
  - a crash or a kill (the out-of-memory killer too): systemd starts it
    again (`Restart=on-failure`, 100 ms later), up to 5 times in 10 s;
    past that it stays failed until the computer restarts or someone
    presses Task Manager's "Try again…";
  - `systemctl restart zirah-securityd` by hand, or Task Manager's Restart
    on it (it can be restarted there, never stopped; both take the
    administrator's password);
  - `systemctl stop` (it isn't started again by itself then; the next D-Bus
    call for it does not start it either, as it has no D-Bus activation:
    the computer's restart, or `systemctl start`, does);
  - the system's D-Bus broker starting again (the name goes, as for a stop);
  - not an update: Zirah's updates (a new image, or a security rebuild) take
    effect when the computer restarts, where the service starts after the
    firewall and before anyone can sign in, so before any line; an add-on
    that joins the running system starts again only the units its catalog
    entry names, and none names this service;
  - not the firewall's own start or reload (nftables.service), nor
    OpenSnitch's.
- The shell stops a line by its whole scope (cgroup.kill in its folder,
  next to killing the line itself): when its fence fails, when it's
  stopped, and when it ends, so nothing it may have started outlives it.
- `zirah-remote-line --check` runs outside it (by hand), so it needs no
  loopback here.

## Pairing

1. On the Zirah: Control Panel › Remote access › Pair an app (polkit). Six numbers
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

## A second step

After the password, six numbers from an authenticator app on the person's
phone (W10, the board "A second step at sign-in", picked 31 Dec). Off until
the owner sets it up in Control Panel › Remote access › Remote desktop.

- **The numbers.** RFC 6238 TOTP: HMAC-SHA-1, 6 digits, 30 s, what every
  authenticator app reads from an `otpauth://totp/Zirah:<account>@<computer>`
  QR code (or the key typed in fours). The step before and after are taken
  too (a phone's clock a little off), each code once: never a step at or
  before the last one used. Compared in constant time (`CRYPTO_memcmp`).
- **The secret.** 20 random bytes (`RAND_bytes`), made and kept by the
  security service only: `/var/lib/zirah-security/remote/<uid>.second`, root's,
  0600, beside the door's keys, written once when it's set up (who it's asked
  of and the last step used are in the service's own settings, so the file is
  never written again and the disk keeps no older copies). Never in the
  person's home, never in any status, never to the shell: the shell passes
  the numbers on and the service says right or wrong. The status reads only
  whether the file is there. Removing it overwrites the file, then removes it
  (on an SSD the old blocks may stay until trimmed: the disk's encryption is
  what keeps them). A file that's there but can't be read counts as set and
  asked of every app, and no numbers are right until it's removed.
- **Setting it up.** `BeginRemoteSecondStep() → {"link", "key"}` (the
  administrator's password; a new one in place of one set up already asks
  `org.zirah.security.remote-second`, never kept) makes a new secret, kept in
  memory for 10 minutes for the program that began it, and answers that
  program alone; `ConfirmRemoteSecondStep(code)` from that same program, with
  its first six numbers, saves it and asks it of every app (wrong:
  `org.zirah.Security.WrongCode`, try again; from another program: refused,
  set it up again). Another Begin meanwhile replaces it. Ten wrong first
  numbers drop it; so does the 10 minutes (Control Panel closes its card
  then). `SetRemoteSecondStep(require)`: `off`, `old` (apps paired more than
  30 days ago) or `all`, anything else refused before any password; asking
  less weakens the door and needs `org.zirah.security.remote-second`
  (`auth_admin`, the administrator's password every time, never kept),
  asking more needs only the active session (`remote-off`). It's decided
  again when polkit answers: if it was raised meanwhile, a pick that needed
  no password and now asks less is refused. `RemoveRemoteSecondStep()`
  (`remote-second` too, after Control Panel's "Remove the second step?") is
  for a new phone. The status JSON's `desktop` has the caller's own
  `second {set, require, made}`. While anyone is connected from another
  computer, Control Panel hides the QR code and key (they'd see them).
- **Signing in.** After a right password the shell asks the service
  `RemoteSecondStepAsked(keyId)`, which decides by the file and rule as they
  are now (no answer: asked). If it's asked of this app, the shell answers
  `password-result {"ok": true, "next": "code"}`; the line sends
  `SIGN_IN_RESULT {"ok": true, "left": 0, "next": "code"}` and from then passes
  on one `CODE {"code"}` (0x29) at a time, and nothing else (no SIGN_IN, no
  COME_BACK). The shell matches each of the service's answers to the asking
  it waits for (after the line restarts its ids start again). Wrong numbers
  count as wrong tries, with the password's: 3 per connection, 5 across
  connections, then the address waits 10 minutes (END `too-many-codes`). The
  first wrong ones of a connection tell the person at the computer, in a
  notice with Change password…: the password was typed right, the numbers
  weren't. The service counts too, past addresses: 10 wrong within 10
  minutes from one paired app and none of its numbers are taken for 10
  minutes, then 20, 40… up to a day, until it types right ones; 20 from all
  apps together and none of anyone's, the same way (END `too-many-codes`).
  So guessing slowly gets nowhere, and the person's other apps still work.
  The password is said to be right before the numbers are asked, as most
  sign-ins do: the tries above keep guessing it slow.
- **Older apps.** The app offers `second-step`; an app that doesn't (0.1.0)
  never gets in while a second step is asked of it: after its right password
  the shell ends it with `needs-second-step` (the app says to update).
- **Coming back** skips it: a come-back key is given only to a session that
  signed in fully, and works once. A session kept (its line dropped) when a
  second step comes to be asked of it, that didn't pass one, is ended, and
  its app signs in again with the numbers.

## Coming back

A dropped line costs seconds, not a sign-in (the board "Coming back on its
own", picked 31 Dec). Drops of up to 15 s never get this far: QUIC carries
on by itself (its idle limit is 20 s, keep-alives every 4 s). Over TCP 443
it's about 10 s: TCP resends less and less often while the line is gone, so
after a longer drop its first packets come after QUIC's 20 s, and the app
comes back with its come-back key instead (measured 31 Dec: a 30 s drop,
back 13.6 s after the line was).

- **Offers.** HELLO and HELLO_BACK carry `"offers"`, `wire::OFFERS`
  (`["come-back", "second-step", "view", "screens", "service-away"]`,
  "Control stream"). The
  come-back is used only when both sides offer it, so an older app or Zirah
  goes on as in 0.9.12: no key, no come-back.
- **The key.** When an app that offered it is let in (`live`), the shell makes
  32 random bytes (`QRandomGenerator::system()`), keeps only their SHA-256, in
  memory, for that session, and sends the key through the line:
  `COME_BACK_KEY {"key": hex, "seconds"}`. It's sealed inside the session's
  QUIC connection like everything else. A new key each time one is let in.
  The app keeps it only in memory and says it has it:
  `COME_BACK_GOT {}` (0x28). Until then the key before it (the one it came
  back with, if it did) still works, and both do; from then on only the new
  one. So a drop right after a key was sent, or right after coming back,
  loses nothing, and a session is kept only when the app surely holds a key.
- **A drop.** When QUIC gives up on the line (timed out or reset), the door
  says `bye` with `lost`; an app that stopped reporting while its connection
  lived on, `app-gone`. An app whose computer slept longer than 15 s lets the
  line go itself, closing with `slept` (it knows the Zirah's QUIC gave up or
  soon will), which the door also says as `lost`. (The door stops the
  screen's program first, which then says `bye` with `app`: the shell waits
  up to 3 s for the door's own `bye`, which decides.) Then, for a live session
  whose app said it has a key (or came back with one), the shell
  keeps it (State::Away) for `comeBack` seconds: the screen's program ends,
  the session at the Zirah goes on as it was, and the top bar says "Coming
  back for …", with End. Anything else (the app left with BYE or a clean
  close, Stop, turned off, the shell or the line restarting) ends it for good
  and voids the key, but for the one below.
- **The security service starting again.** Every line, direct or through
  a relay, is let go while the security service is away ("Held in the
  firewall": "The service gone"), and the sessions in it come back as after
  a drop. The shell marks the live
  sessions whose apps hold a key, and those kept already for theirs to come
  back, and stops the line with SIGTERM: a
  thread of the line's own hears it (`sigwait`; it's blocked in all the
  others), and only one its parent sent by `kill()` (the kernel's sender,
  `SI_USER`: one sent by `rt_sigqueueinfo` can say any sender) is this
  cause; any other SIGTERM is `off`, as it always was. The line tells each app `END {"why": "service-away"}` if its HELLO offered
  `service-away`, or closes its connection at once with no word (code 0,
  no reason) if it didn't, gives them 2 s to read it, and goes (the shell
  kills it and its scope if it's still there after 3 s). From the
  `service-away` on, that line takes no new connection: it doesn't answer
  one at all (`Incoming::ignore`), so an app coming back at once (through
  the relay, the old line is still the one linked there for those 2 s)
  keeps trying until the next line is there, instead of being let in here
  and ended as this line goes. Any connection still there as it goes is
  closed with no word, not `off`, and a `COME_BACK` that reached the shell
  all the same (one in flight as the line was sent away) isn't taken over:
  the shell closes it with no word and keeps the session for the next line
  (an app that came back here would have lost its session as this line
  went, and then needed the password). When the line has gone, only the marked
  sessions are kept (State::Away, under ids of the shell's own, as the next
  line's start again at `remote-1`), each for what's left of its
  `comeBack` time; every other session ends as when a line stops. The next
  line starts once the service is back, and the apps come back to it with
  their keys, no password. An app that offers `service-away` reads that END
  as a dropped line, and says it calmly: "Reconnecting…", nothing to type
  (words::away), not the page's "The line dropped"; one that doesn't (0.1.1, 0.1.0) reads the close with
  no word as `lost`, so 0.1.1 comes back too, and 0.1.0, which can't, says
  the line was lost. Only this cause keeps sessions across a line's start
  again.
- **Coming back.** The app makes new connections to the same Zirah (where it
  was, then where it was saved, then this network), each one sealed, knocked
  and proved as any other, every 1, 2, 3, then 5 s, and at once when its
  computer wakes from sleep or on Try now. Instead of SIGN_IN it sends
  `COME_BACK {"key", "leave": false}` (0x26), once a connection. The shell
  takes it only from the same paired app (the key id of its proven key)
  whose session is kept, or still live there (the app may notice a drop
  first: that line ends with `came-back`), compares the SHA-256 in constant
  time, checks what it may do now (its pairing, Control Panel) and lets it
  in: `COME_BACK_RESULT {"ok": true}` (0x27), then GO, with a fresh picture
  from a new screen's program, and a new key. The app waits for the answer
  as long as that connection lives (never leaving one open that the Zirah
  may already have let in); if it gives up on one, it says BYE.
- **For work.** The parts of "For work" (the layout, sound and the
  microphone, ⌘ from a Mac, clipboard pictures, dropped files, the printer
  and Send to) are the connection's: on a drop they end with the screen's
  program, at both ends. The Zirah's own speakers play again, the
  microphone is off, and "On <computer>" and Send to go; at the app, files
  on their way stop, pages not printed go (as when a connection ends), and
  the shortcuts are its computer's again. The new connection names them in
  its own HELLO, and GO starts them anew, their numbers too.
- **Not kept.** A key that isn't kept (its time ran out, the Zirah restarted,
  someone ended it) gets `{"ok": false, "why": "gone"}`, and the app asks for
  the password on the same connection. A wrong key is no wrong password: it
  takes the paired app's keys to get this far, and 256 random bits aren't
  guessed. When `comeBack` seconds have gone by, the app stops and says
  so (`kept-over`). A shorter `comeBack` chosen while a session is kept
  shortens it too. A Zirah whose key changed at the old address refuses the
  try before anything is sent (the key never leaves for another Zirah); the
  app tries the other places, and says it only if it's so when the time is
  over.
- **Signed in again.** An app that signs in with its password while a
  session of its own is kept (it lost the key: it quit, or its computer
  restarted) ends that one: nothing could come back to it.
- **Leave.** Leave while coming back (and quitting the app then, which
  waits up to 4 s for it) sends `COME_BACK {"key", "leave": true}` on a
  short try, so the kept session ends there at once
  (`{"ok": false, "why": "left"}`); if it can't reach the Zirah, the time
  ends it.
- **What it doesn't do.** It doesn't keep a key on disk, doesn't let
  another paired app or another computer use it, and doesn't count as
  someone seeing the screen while away (Security Center, the fingerprint
  rule). The lock rule (W7) decides about a locked Zirah when it comes.

## Long days

People keep a session open from morning to evening (the board "Long days",
picked 31 Dec).

- **The Zirah's own lock.** Keys and the pointer from the app are input like
  any other: the Zirah locks after its own lock time with nothing typed
  there or in the app (Control Panel › Power: 5 minutes, 2 on Strict),
  never earlier and never later. Then (decided 31 Dec, "End the session"):
  - its own screens covered for them (it was locked, or untouched for 5
    minutes, when they signed in: "The covered screen"), the session ends
    with why `relocked`, and they connect again with their password. The
    app would show only the lock's "Locked" on the twin, with no password
    field (its password card is on the Zirah's own screens, which show the
    lock screen, not the cover: QEMU, 31 Dec); the shell ends theirs as it
    sees the lock come up by itself (RemoteCover::lockWatchTick), then it's
    uncovered behind the lock;
  - nothing covered (someone was using it when they signed in, so the
    desktop was on its screens already), the app shows its lock screen,
    where the password is typed as on the Zirah.
- **A limit for shared offices.** The owner may end sessions some time after
  signing in (`endAfter`: never unless chosen; Control Panel offers 4, 8 and
  12 hours). A session that came back after a drop keeps its first sign-in's
  time, and one past its limit isn't let back (`come-back-result` `gone`:
  the password, a new session). The shell tells the line `ends` once a
  session is live, the line tells the app ENDS `{"in": seconds}`, and at the
  end the shell stops it with `time-up` (END `time-up`); a kept session just
  ends. A limit made shorter during a session leaves it at least 5 minutes.
  The end is a time on the Zirah's clock, and a live session's timer counts
  the time that passes: an administrator who moves the clock back lengthens
  live sessions by that much (moved forward, none ends early), while a
  come-back always goes by the clock.
  The app shows a chip for the last 15 minutes and a note at 10, 5 and 1.
  An older app skips ENDS and is told only at the end.
- **The 24-hour test**, on both chips, before zirah.org says "for work": a
  moving picture, typing every few seconds, and a dropped line every 4 hours.

## Rules

A company sets once what Zirah Remote lets across, sees who used what, and
takes a lost laptop off every Zirah at once (the board W9, picked 31 Dec:
"A, all as recommended"). Nothing changes for an owner who sets nothing:
the rules start as Zirah Remote was.

**The rules**, kept by the security service (its saved file's `work`):

| rule | what | from the start |
|---|---|---|
| `printing` | printing on the app's computer ("Printing on people's own computers") | `true` |
| `filesFrom` | files from the Zirah to the app's computer: Files › Send to ("Files from the Zirah to people's computers") | `true` |
| `filesTo` | files dropped on the app's window ("Files to the Zirah") | `true` |
| `copyFrom` | copying from the Zirah, text and pictures ("Copy from the Zirah") | `true` |
| `copyTo` | copying to the Zirah, text and pictures ("Copy to the Zirah") | `true` |
| `sound` | the Zirah's sound on the app's computer | `true` |
| `microphone` | the app's microphone (still off until asked, each time) | `true` |
| `comeBack` | seconds a dropped session is kept, 120 to 28800 | `600` |
| `endAfter` | seconds after sign-in a session ends, 0 (never) or 3600 to 86400 | `0` |
| `adminPairs` | pairing asks an administrator's password; `false`: the person signed in pairs with their own | `true` |
| `logTo` | `""` (the log stays in Security Center) or the company's syslog server, `host[:port]`, port 6514 unless given | `""` |

Files and copying go each way on their own (the board A13, decided 1 Jan:
"I want users on the server not to print sensitive documents on their own
computer, this should be admin controlled"): the same on one-person Zirahs,
all on from the start. `remoterules::desksDefaults()` is the Zirah for desks'
start (W8): printing and files from the Zirah off, the rest on. The names
`clipboard` and `files` (0.9.14 before A13) are read as both ways, never
failing open (the review's L8; `remoterules::withOldNames`): `clipboard` as
`copyFrom` and `copyTo`, `files` as `filesFrom` and `filesTo`, in a
company's file and in this Zirah's saved rules alike; with a way's own name
there too, off wins; one that isn't true or false refuses the file (saved,
it's read as off). The page never sets them.

Control Panel › Remote access › Remote desktop shows them (RemoteRules.qml:
"To people's own computers" and "To the Zirah", a switch's line saying "Off ·
an administrator turns it back on" or "Set by your company", whoever turned
it off) and changes them with
`SetRemoteRules(json)`: one or more names and their
values. A name that isn't a rule, a value of the wrong kind or out of range,
or a rule the company's file sets is refused, with why, and nothing changes.
What each change needs (polkit; the review's L5):

| change | action | default |
|---|---|---|
| less: a part off, administrators pairing | `org.zirah.security.remote-off` | `yes` for the active session: turning something off is anyone's at the computer |
| shorter: `comeBack` shorter or `endAfter` sooner (with or without a part off) | `org.zirah.security.remote-shorter` | `auth_self_keep`: it ends sessions kept for other people |
| more: a part on, longer, later or never, the person signed in pairing, any change to `logTo` (decided 31 Dec: the log is the company's), the company's key | `org.zirah.security.remote-rules` | `auth_admin_keep` |

Someone this computer is lent to (Lend it safely, `lend::isLentUid`, uids
59000–59099) changes none of them, nor the company's key: refused before
polkit. The JSON is 4096 bytes at most and the key 1024, refused before
anything else; the rules are read before polkit only to know which to ask,
and read again once it answers: a change that became more meanwhile is
refused ("The rules were changed meanwhile; this needs an administrator."),
one that became shorter, "…; this needs your password.". The company's key
is checked only after polkit said yes. `adminPairs` off,
`OpenRemotePairing` asks `org.zirah.security.remote-pair` (auth_self)
instead of `remote`, decided again after polkit too.

The status's `desktop.rules`: the rules in force, with `own` (this Zirah's
own), `set` (the names the company's file sets), `off` (the parts off, as the
line names them: `clipboard` for both copy ways, or `copy-from` / `copy-to`
for one; `send` for `filesFrom`; `files` for `filesTo`; `print`; `sound`;
`mic`), `company` (below) and `log` (`{state: off | connecting |
up | down | none, why, held, dropped, address, addresses}`).

**At both ends, twice.** The shell hands the line `off` in `start` and
`rules` when it changes. The line's HELLO_BACK `"desk"` leaves out what's
off, and its `"off"` says which; what the app and the line agree is what
both do, less those. The shell, at its end, takes no part that's off even
if the line said it (`remoteparts.h` allowed), doesn't start the clipboard,
the file keeper, the printer or Send to, or the sound helper for one that's
off, and holds the microphone off. The clipboard, which older apps use
without a desk name, is dropped by the line both ways, and the shell's
RemoteClip isn't started, when both copy ways are off; one way off, the line
drops that way (`copy-from`: CLIPBOARD and pictures to the app; `copy-to`:
the app's CLIPBOARD, pictures and CLIP to the Zirah), RemoteClip takes no
copy the other way (`start`/`turnOff` with the ways; one it doesn't know:
neither way; copies made here waiting to go are dropped when copying from
here goes off; `remoteparts::ClipWays`, the review's L9), and the app's end
sends none (`Session::copy_to`, `copy_from`) and keeps none that came
(`FromZirah::drop_waiting`, the review's L6). Each connection keeps the
parts off at its let-in and each turned off since, never fewer
(`remoteparts::offFor`): the shell starts its work parts by the stricter of
those and the rules now. The Zirah's word on a picture copied from the app
(CLIP_SET) goes with copying to the Zirah, not from it (the review's M1). With copying to the Zirah off, typed
text (TEXT) is what typing gives, not a paste by another road (the review's L7): 32 letters a
piece at most (Unicode's, so an input method's phrase in Chinese, a Hindi or
Arabic word fits), 16 letters a second after a burst of 32.

**Turned off while someone is in** (decided 31 Dec): off acts at once, for
what's already going too (the review's M1). The shell stops that part for
every live session (`RemoteClip`, `RemoteFiles`, `RemoteSound`, or holds the
microphone off; `RemotePrint::limit` drops the queued pages or files of that
kind, each answered `off`, and stops the one going between two pieces). The
line keeps each connection's parts turned off (its `Cut`) in its list of
connections and turns them off there itself when the shell's `rules` comes,
never through a queue that could be full: a file or pages going back to the
app stop at the next piece, the stream reset and the shell told `off`; a
file dropped on the window stops (its stream stopped, the file dropped); a
copy waiting to go is dropped. It drops what still comes of it (sound:
`to_screen::SOUND [0]`) and tells each app TURNED_OFF `{"off": [the parts
newly off]}`; the app stops them too
(`Session::has`, `copy_from`, `copy_to`) and its page says which ("Stopped:
this was turned off on the Zirah." when something was going; "Turned off on
the Zirah from now on: …"), with a row under the connection's details
("… (on the Zirah: only its administrator can turn it back on)"). Pages or
a file that went whole stay in the door's list until the app's word, and
the stream is reset if the part is turned off before it (the review's L5).
If the app then says it had it whole after all (the reset came within a
round trip of its last bytes, and an app that takes them at once had kept
them), the door passes that on, and the company's log says what happened:
"Sent a file to …: all of it had arrived when files from this Zirah were
turned off", or the same for pages (re-review low 3). The same words go when
the stream wasn't reset, because the app had all of it already, and its word
came after the part was turned off. When the rules turn off the last of a
connection's two parts (printing, Send to), what's queued never goes, but
the shell still waits for the word on one sent whole (10 minutes at most, or
until the connection ends). The app drops pages waiting for Print…
when printing goes off, and stops the file coming when Send to does. An older app (remote-v0.1.0, v0.1.1) skips the kind
and finds the parts gone. Turned on again, a part is for connections from
then: those in keep it off until they connect again. The log says each.

**The log.** Zirah Remote's lines in Security Center go, as they are, to the
company's syslog server too while `logTo` is set, each with what it's about
(its MSGID): `in` (who, which computer, from where and how, the key exchange),
`out` (and how long), `dropped`, `refused`, `parts` (what the session works
with, and what the rules turned off in it), `files` (how many dropped on the window, their size), `send`, `print`
(pages, when the PDF says them plainly, and the size), `clipboard` (how many
copies each way, text and pictures, and their size: every 5 minutes while
they go, "so far", and at the session's end), `mic` (on, off), `rules`
(changed, taken, refused), `pairing`, `paired`, `forgot`, `desktop`,
`relay`, `second-step`, `may`. Never what went across: no file's name, no
page's title, nothing copied. Remote login's lines (OpenSSH) aren't Zirah
Remote's and don't go. "Remote desktop turned on" goes without the network's
name ("only on the network it was turned on for"); Security Center's line
keeps it.

The door's kinds (from the shell, `RemoteDoorLogAs`) are `in` to `mic`
above, and `door`: a kind the shell gives that isn't one of those, the
security service's own too, becomes `door`. An app's own name and system are
in quotes (“…”) in every line, the shell's and the security service's, so
words an app chose for itself can't pass for the log's. Refused tries and
microphone changes: four a minute of each, then one line of the security
service's, "6 more refused tries in the same minute". Security Center keeps
Remote access's last 150 lines apart from the last 200 of everything else.

Each line is RFC 5424, `<PRI>1 TIMESTAMP HOST zirah-remote - MSGID SD BOM MSG`,
facility authpriv: notice (85), or warning (84) for refused, wrong and too
many; 2048 bytes at most. SD, which program the line is from, RFC 5424's
`origin`: `[origin software="zirah-shell"]` for the door's lines,
`[origin software="zirah-securityd"]` for the security service's own. It goes over TLS 1.2 or later (RFC 5425, octet
counting), with Qt's TLS and this computer's certificate authorities, the
server's certificate checked for `logTo`'s name. While the server can't be
reached, the lines wait in memory, 1000 at most, the oldest dropped first,
and a line says how many were dropped before the next ones go. A line the
sender had but hadn't written when the connection went is sent again: after
a drop a line can come twice, none is lost below the 1000.

**The sender** (decided 31 Dec, "B"): `zirah-remote-logsend`, a program of
its own, since the security service can't reach the network
(`RestrictAddressFamilies=AF_UNIX AF_NETLINK`). Its feed is
`zirah-remote-logsend.socket`, `ListenSequentialPacket=/run/zirah-remote-logsend.sock`,
root's, mode 0600, `Accept=no`: only root can connect, and the sender
(`DynamicUser`, started by the socket) takes one connection and keeps it
only if `SO_PEERCRED` says uid 0 and that process's `/proc/<pid>/cgroup` is
`0::/system.slice/zirah-securityd.service`; any other it closes. The feed is
that one connection: no other program can put a line in it, take one out,
or read one. The security service sends `to {"host", "port", "addresses"}`
and `line {"n", "msg"}`; the sender answers `up {"address"}`, `sent {"n"}`
(that line and those before it all given to the network: Qt's
`bytesToWrite` of them and its `encryptedBytesToWrite` both 0) and `down
{"why"}` (`refused`, `time`, `closed`, `certificate`, `tls`, `unreachable`).
Lines waiting and none of them going out for 60 s: `time`, and the next
address. Anything else from the sender, or a packet that isn't its word and
a JSON object, and the security service closes the feed; it reads at most 64
packets each time the feed wakes it. It stops once its feed
closes, or after 30 s without one. The security service looks the name up
itself (as the relay's), every 10 minutes while it's set, a minute after a
failure, and the sender connects only to those addresses, with the name for
TLS. Walls: its unit has `IPAddressDeny=any`, and the security service sets
`IPAddressAllow=` to those addresses (systemd's `SetUnitProperties`, for
the running unit; refused, it stays denied and is asked again a minute
later); OpenSnitch's `000-zirah-audit-log-to` lets only the sender's path
reach those addresses and that port over TCP, only while `logTo` is set, and
`060-zirah-audit-log-others` refuses the sender anything else, always.

**The company's file**, for many Zirahs at once (decided 31 Dec: what this
Zirah knows is taken). In `/etc/zirah/remote/`, root's and nobody else's to
change (the folder too; links aren't followed):

- `company.pub`: the company's Ed25519 public key, 64 hex digits (or PEM);
  a weak key is refused. Control Panel sets it (`SetRemoteCompanyKey(key)`,
  `""` takes it away; `remote-rules`), or the company's tools copy it.
- `rules.json`: `{"company": "…", "serial": n, "rules": {…}, "forget": […]}`,
  256 KB at most. `company`, its name as the page shows it (1 to 80
  letters); `serial`, a whole number from 1, higher each time; `rules`, any
  of the rules above; `forget`, apps to forget on every Zirah, each its
  Ed25519 key (64 hex) or the first 8 bytes of that key's SHA-256 (16 hex),
  10000 at most.
- `rules.json.sig`: the Ed25519 signature of `rules.json`'s bytes, 64 bytes.

The security service looks each tick (the files' device, inode, size, times,
mode and owner). It takes the file when its signature is the key's, it
parses, and its serial is higher than the highest it took with that key (a
key's highest is kept with the file's SHA-256: the same serial and the same
bytes is nothing new; the same serial with other bytes is refused, `reused`).
Of `rules`, what this Zirah knows, with the right kind of value, is taken;
names it doesn't know (there or beside `rules`) are left out, and shown on
the page and in the log. A wrong kind of value, or a broken file, is refused
whole. A refused file (`bad-key`, `no-signature`, `bad-signature`, `broken`,
`older`, `reused`) leaves the rules taken before in force while their key
is still `company.pub`'s; the page and the log say why. `rules.json` or
`company.pub` taken away, the company's rules stop and this Zirah's own are
in force again. The file taken is kept (key, bytes, signature) and checked
again at start. This Zirah's own rules, the serials seen and the file taken
are kept in `/var/lib/zirah-security/remote-work.json`, beside `state.json`,
which keeps only what 0.9.13 keeps of it: going back to 0.9.13 and forward
again loses none of them (0.9.13 never opens the file). A `remote-work.json`
that's there but can't be read, or isn't a JSON object, is moved aside to
`remote-work.json.damaged` (the last one only; nothing writes over it).
This Zirah's own rules are then all off: every part, only administrators
pairing, no log server. The serials seen are forgotten, so the company's
next signed file is taken. This stays until an administrator sets the
rules again. The page and the log say so, with where the file is kept. No
`remote-work.json` at all is a first start, as before. A change to the
rules is made only once it's written there. When it can't be, the call
fails ("The rules couldn't be saved, so nothing changed.") and the rules in
force stay as they were. An app on `forget` is forgotten when the file is taken (its
session ends as any forgotten app's) and refused at the door after
("Your company's rules don't let this app connect."). A rule the file sets
is greyed on the page, "Set by your company", and can't be changed there.

`zirah-remote-rules` makes and checks the file, with OpenSSL: `new-key DIR`
(`company.key`, PEM, 0600, and `company.pub`), `sign KEY rules.json`
(checks it, writes `rules.json.sig`), `check rules.json [company.pub]`. It
runs with umask 077: a folder it makes is 0700, and the private key is
0600 from the moment it's made.

## Control stream (app ↔ Zirah)

One bidirectional stream, opened by the app. Framing: u32 big-endian length,
kind, body.

App → Zirah: `0x01` HELLO · `0x10` PAIR_START · `0x12` PAIR_CONFIRM · `0x16` KNOCK_GOT `{}` ·
`0x20` SIGN_IN · `0x26` COME_BACK `{"key", "leave"}` · `0x28` COME_BACK_GOT `{}` · `0x29` CODE `{"code"}` · `0x30` KEY (u16 evdev code, u8 down) · `0x31` POINTER
(i32 x, i32 y, in the Zirah's screen pixels) · `0x32` BUTTON (u8 1 left,
2 middle, 3 right, 8 back, 9 forward; u8 down) · `0x33` WHEEL (i16 dx,
i16 dy, in 120ths of a notch) · `0x40` FEEDBACK · `0x41` REFRESH (the line
after a lost frame, the app after its decoder failed) ·
`0x42` MODE · `0x43` VIEW `{"width", "height", "scale"}` (only to a Zirah
whose HELLO_BACK offers `"view"`) · `0x44` SHOW `{"feeds": [screen, …]}`
(only if it offers `"screens"`) · `0x50` CLIPBOARD · `0x7f` BYE · for work
(see "For work"): `0x34` LAYOUT · `0x36` TEXT · `0x37` ASK · `0x3b` PRINT_GOT
· `0x3c` SEND_GOT.

Zirah → app: `0x02` HELLO_BACK · `0x11` PAIR_ANSWER · `0x13` PAIR_CONFIRMED ·
`0x14` PAIR_DONE · `0x15` KNOCK `{"secret"}` · `0x21` SIGN_IN_RESULT · `0x22` WAITING · `0x23` GO
`{"can", "width", "height", "codec", "encoder"}` · `0x24` END `{"why"}` ·
`0x25` COME_BACK_KEY `{"key", "seconds"}` · `0x27` COME_BACK_RESULT
`{"ok", "why"}` · `0x2a` ENDS `{"in"}` ("Long days") · `0x2b` TURNED_OFF
`{"off": [part…]}` ("Rules") · `0x45` SCREENS (if it
offers `"screens"`; an older app skips it) · `0x60` SCREEN · `0x61` STATS ·
`0x62` POINTER_LOOK (to an app that offered `"pointer"`: "One pointer") ·
`0x50` CLIPBOARD · for work: `0x35` LAYOUT_SET ·
`0x38` MIC · `0x39` CLIP_SET · `0x3a` FILE_GOT. Of STATS the app's line keeps
only its numbers, by name (`kbps`, `sentKbps`, `gotKbps`, `rttMs`, `tripMs`,
`baseRttMs`, `queueMs`, `loss`, `spares`, `fps`): no word from the Zirah
reaches the app's page that way (the encoder comes with GO).

HELLO's and HELLO_BACK's `"offers"` (a list; none from an older app or
Zirah) name what each end does beyond what version 1 began with, one list
for both (`wire::OFFERS`): `"come-back"` and `"second-step"` ("Coming
back", "A second step") are used only when both ends offer them; the app
sends VIEW (`"view"`, "The app's window") and SHOW (`"screens"`: with
SCREENS and the feed byte, "Several screens") only to a Zirah that offered
them; the Zirah leaves its pointer out of the pictures and sends
POINTER_LOOK only to an app that offered `"pointer"` ("One pointer"), and
gives KNOCK only to an app that offered `"knock"` ("A knock of its own"). An
older app (remote-v0.1.0, 0.1.1) offers none of them and an older Zirah
none, so both go on as before. What's for work has a list of its own,
`"desk"` ("For work").

The app's line reads the Zirah's streams of their own (TILES, FEED_TILES,
and for work CLIP, PRINT, SEND) only as their bytes come, never making room
first for what a header says, and 96 MiB at most at once in all (`app.rs`
READING); it stops at its header one that wasn't agreed, a TILES or
FEED_TILES over 32 MiB, and a CLIP over its biggest copy.

After END the Zirah waits up to 1.5 s for the app to go, then closes the
connection with the same word as its reason (application close, code 0):
on a closed connection the app's streams fail whether it read END or not,
so the app reads the reason when a stream fails (`app.rs` `closed_why`).
A key the Zirah doesn't know (forgotten there) is refused in TLS, after the
app's side of the handshake has finished (TLS 1.3): it comes back as a
crypto close, alert 42, 46, 48 or 49, which the app takes as `not-paired`.

## The picture

H.264 at the screen's own size (even: an odd width or height loses its last
column or row), its crop in the stream, so a decoder gives exactly the
screen's pixels, drawn 1:1 with the exact tiles. Before 0.9.14 the Zirah
sent it rounded up to whole 16-pixel blocks with no crop (1080 rows as
1088), and an app drawing all of it squeezed the video up to 8 rows above
the tiles; an app from 0.9.14 on draws only the screen's part of a picture
less than 16 pixels bigger than the screen.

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
  When everything sent got through and well under the speed was sent (under
  70%), the queue is the frames' own time on the line: it slows to 70% of
  the speed instead (smaller frames), never below 85% of what got through.
  The speed at a cut is remembered for 60 s.
- Not while the screen is still: below a tenth of the speed sent, a long
  trip isn't a queue of ours (a dozing Wi-Fi radio) and what got through
  says nothing about the line, so the speed holds.
- Otherwise (1 s after a cut) it goes up. By a quarter, every 90 ms or
  more, while the screen waits for the speed (the screen's program had a
  frame held back, or said its frames were as big as the encoder's speed
  lets them be, FRAME's bit 1, for 0.2 s), the trip is the line's own to within max(8 ms, an eighth of
  it), 40% of the speed or more got through in the last 0.3 s, and the
  speed is under half the one remembered at a cut: on a fast line it finds
  its speed in a second or two (1 Jan 2027: 3.8 Mbit/s a session had kept
  for minutes went to 24 in 2 s). By 8% every 250 ms while what gets
  through keeps up (70% of the speed), or while the screen waits and either
  40% got through or the speed is under 90% of the remembered one.
  (An encoder sizes each frame at the speed's share of the frames a second
  it was opened for, so a screen with fewer frames sends only a share of
  the speed: what got through alone never said the line could carry more.
  The screen's program says it, each window against its own share and the
  speed its encoder works at: NVIDIA's and the chip's take a new one only
  now and then, below, and make frames of three quarters of it on average.
  It doesn't say it while that encoder is at under half its share, so the
  speed waits for the encoder, and each time the encoder takes it, it can
  go twice as high.)
- Not up, and a queue after all, when what was handed to QUIC waits there:
  QUIC's own congestion control sends less than the speed (a line that
  drops what goes over its speed, where the trip stays short because
  nothing waiting in QUIC is on the line yet). Over 40 ms of the speed
  waiting there, it doesn't go up; over 150 ms for 0.3 s, and not going
  down, it slows as for any queue. The screen gets no credit while more
  than max(96 KiB, 0.3 s of the speed) waits (before 0.9.14: 3 MiB, seconds
  on a slow line).
- Above 12% loss in 5 s (with 100 fragments or more, while sending) it
  slows by 8%, at most every 0.5 s.

Not every loss is the network's. The door's UDP socket and each of the
app's ask for 4 MiB to receive and to send (from 0.9.14, as the relay
already did; one that already has as much keeps it), so that packets that
come while the program waits for the processor aren't dropped by the
system: Linux's 208 KiB held only about a hundred of them (2 Jan 2027, a
loaded test machine: RcvbufErrors). Linux gives at most
`net.core.rmem_max` / `wmem_max`, which Zirah raises to 4 MiB
(`/usr/lib/sysctl.d/60-zirah-remote.conf`; it reserves nothing). What the
system gave is said once, on stderr (on Linux at the journal's debug level).

A new speed reaches the encoder when it moved by 4% or more. The software
encoder takes it at once. NVIDIA's (NVENC, with the NVIDIA add-on, 0.9.14)
takes it only with a key frame, and the chip's (VA-API) has to be made
again for it, which costs one too: either is done only when the speed is
off by more than 1.5 times or under 0.7 times, NVIDIA's at most every
1.5 s, the chip's every 3 s (checked at each frame, so a speed the line
said while it waited is taken when its turn comes), and that key frame
carries only what changed on screen, so the exact tiles the app has stay.
An encoder that fails mid-session (a card reset, a driver gone wrong) gives
way to the next one, from a whole picture: NVIDIA's, the chip's, x264; one
that failed to open twice, or failed mid-session, isn't tried again. A
window left with none open (none opened at a new speed, or after a
failure) has one made again, as with a failure at most once a second, so
its picture never stands still for good. The encoder is NVIDIA's where there's an NVIDIA card (any
program may use it, the person's choice of 31 Dec 2026), else the chip's,
else x264 on the processor at 30 frames a second at most;
`zirah-remote-desktop --encoders` says which and why.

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
session; over TCP 443, 5 s and 10 s carry on and 15 s or more ends it, TCP's
own resends being too late for QUIC's 20 s, and the come-back key brings it
back). The Zirah ends a session whose app stopped reporting for 30 s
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

## One pointer

From 0.9.14 (1 Jan 2027: "why do I see two cursors… other software like
Citrix has a single cursor"). Before, the pictures had the Zirah's pointer
drawn in them and the app's window had this computer's own over it: two,
the drawn one a round trip behind. Now, as Citrix and other remote desktops
do it, there is one: this computer's own pointer, in the Zirah's shape.

- **Who.** In "see and use", with an app that offered `"pointer"` (GO's
  second byte to the screen's program). See only, and an older app, keep
  the pointer drawn in the pictures, as before (see only: the person at the
  Zirah moves it).
- **Its shape.** The compositor's capture plugin says each screen's pointer
  picture, its size and its hot spot (`src/capture/zirah-pointer-v1.xml`,
  `pointer.cpp`), to the screen's program alone (the gate, `gate.cpp`):
  wlroots 0.18 has no protocol for it. It looks every 30 ms while the
  screen's program watches (nothing runs otherwise), reads the picture back
  only when it changed (its texture, size or hot spot, or the app whose
  pointer it is drew it again: an animated one, at most every 100 ms) and
  every 250 ms (a texture made again at the same address), and sends it
  when its pixels differ, with the screen's scale. One it can't read (too
  big, or the graphics won't) goes as its size alone. The screen's program
  takes the pictures without the pointer (wlr-screencopy `overlay_cursor`
  0) and sends POINTER_LOOK for each window whose screen's pointer changed.
  Every session's screen program watches, saying whether its app shows the
  pointer as its own (`leave_out` 1) or not (2: a vote to keep it in the
  pictures, with no events and nothing read back, so a see-only session
  costs the compositor nothing). A twin turned off and on again (Wayfire
  makes its output anew) is hooked again.
- **Where it can't be left out.** A screen whose pointer isn't on a plane
  of its own has it painted into each frame. The covered screen's twins are
  such screens, seen only from here: the plugin leaves the pointer out of
  each of their frames while a screen's program whose app shows it watches,
  and none whose app doesn't (see only, an older app) watches that twin
  too. It's marked not visible after the frame's windows are drawn
  (Wayfire's OVERLAY hook) and visible again when the frame is committed
  (the output's precommit), so wlroots still tells the app whose pointer it
  is that each frame was shown (X11 and animated pointers go on). A screen
  someone at the Zirah looks at keeps it, and its pictures have it:
  `drawn`, and the app shows none of its own over the picture (`drawn` 0
  again only after half a second without it: another program's capture
  that asks for the pointer has it painted in while that lasts).
- **Moved by someone else.** When the Zirah's pointer isn't where the app
  put it (3 of its pixels off, 250 ms after the app's last move: someone at
  the Zirah, or an app there, moved it), `elsewhere` says where, and the app
  draws the shape there over the picture, until its own pointer moves the
  Zirah's again (`here`). Before the app's first move it's shown where it is.
- **POINTER_LOOK** (`wire.rs` 0x62, not JSON; `media.rs` `pointer_look`
  checks it, the door and the app both): u8 feed, u8 what, then
  - 0 `none`: no pointer on that screen, or the app under it hid it: none over the picture;
  - 1 `shape`: u16 width, u16 height (on the Zirah's screen, in its pixels,
    1–512), u16 hot spot x, y (inside it), u16 the screen's scale in 120ths
    (60–960), then a PNG (RGBA, at most 48 KiB) or nothing (too big to
    send, or not read there: this computer's own arrow);
  - 2 `drawn`: the pictures have it, none over the picture;
  - 3 `elsewhere`: u16 x, y, the hot spot's place in the screen's pixels;
  - 4 `here`.
- **In the app** (`live.js`): the shape becomes the picture's CSS cursor,
  at its size in the picture but never smaller than on the Zirah's own
  screen (its pixels over the Zirah's scale: a 1920-wide screen in a
  window 1040 wide would otherwise have a 13-point arrow), at most 128
  points (WebKit's limit), drawn for this screen's scale (`image-set`), its
  hot spot where the Zirah's is. A window of another screen has its own;
  one opened in full screen gets the pointer as last said for it (main.rs
  keeps each window's last shape and place till its page is there).
- **Moving it.** The Zirah's pointer counts as the app's again (`here`)
  only when the app's move reached the compositor (a screen whose place in
  the desktop isn't known yet moves nothing, and the two would otherwise
  take turns).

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
to it broke), every covered connection ends with why `relocked`.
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
screen), `locked` (the screen couldn't be opened for them), `relocked` (it
locked while covered for them: they connect again with their password) and
`no-cover` (nobody was at it, and it couldn't be covered). An app that doesn't know a
why says "The Zirah ended the connection".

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
person is in: app → Zirah `0x34` LAYOUT `{"layout", "variant"[, "options"]}` (XKB names,
letters, digits, `_` and `-`, 32 and 48 at most; 4 at once, then 2 a second),
at GO and whenever the app's computer switches (it looks every 1.5 s:
macOS's keyboard layout under the input source, Windows' KLID, a Linux's XKB
setting; a layout with no match isn't sent). "options" (0.9.14) is one XKB
option the app asks for too, only one the line knows, whole (`desk.rs`
XKB_OPTIONS): `numpad:mac`, which an app on a Mac sends, so the keypad types
digits and the point as a Mac's does (a Mac has no Num Lock, and the Zirah's
keyboard for the app starts with it off, when the keypad is arrows, Home,
End and Delete). Another the line leaves out, and the layout still goes; a
Zirah before 0.9.14 takes the layout without it. The screen's program gives its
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
no keeper for the connection says `off`. The app's `send_file` ends
`Err("refused")` when the Zirah stopped the stream, and then waits a moment
for FILE_GOT's why (files.rs).

**Tested every way.** `zirah-remote-line --check`'s `rules_every_way`
(check.rs) sends real data down every way the rules stop, the app's own
checks skipped as a changed app's would be (`Session::skip_own_checks`;
`PROBE_RAW=1` in the probe): the control CLIPBOARD, long text, CLIP pictures
both ways, print and send STARTs and DATA from the start and mid-way, a drop,
the older apps' CLIPBOARD and a come-back, for each rule (`desk::RULED`, so a
new part without a row fails) and for files both ways off; each stopped way
must be stopped with the contract's word, every other way must go. A
picture from the app is 3 MB on a stream of the check's own, so the app's
end sees whether the door stopped it or read it all, and one more is sent
half before the rules change and half after, which only the desk's own gate
can hold. It fails both ways with the fixes taken out, and with either
picture gate taken out (the door's fails the copy-to and clipboard rows'
pictures from the start, coming back and mid-way; the desk's, the same rows'
picture sent across the change). `send_waits` there tries the Send-to
waits on a clock 60 times shorter.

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

**Letters with no font yet.** The Zirah's fonts for Chinese, Japanese and
Korean are an add-on (fonts-cjk, 55 MB) that comes with the first such
language or way to type; text from the app (`text`), its copies and the
names of files it drops can bring those letters without it, and they show as
boxes. The first time one of these brings them for a see-and-use connection
(`src/shell/cjkletters.h` says which), while zirah-updated says the add-on
isn't here or on its way (`AddonsNamed`, asked once a run), the shell asks
the person once in a notification: Get the fonts (`InstallAddon`, an
administrator's password, as the Typing card in Language & Region) or No
thanks. The answer stays in their settings (the pref `remote.fonts`);
closing the card counts as No thanks. Nothing is fetched before that click,
and nothing of it goes to the app (`src/shell/remotefonts.h`).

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
`zirah-remote://<Zirah>/`). As the person chose for that Zirah.

**Files and pages from this Zirah** (the app's own choice for each paired
Zirah, under the Zirah's rules; the board A13, layer 2): Ask, Always or
Never, on the Zirah's card in Your Zirahs and in the connection's details,
kept with the pairing (zirahs.json `fromZirah`; none kept, or one it doesn't
know, is Ask; pairing again starts at Ask). A Never is also in never.json,
which an older app never opens: it writes zirahs.json back without
`fromZirah`, so after going back to it and forward again Never is still
Never, and Always is Ask. A change acts at once, and a
connection that comes back after its line dropped keeps it.
- **Ask**: every file waits for the card's Accept or Decline before any of
  it is read, even while the window is in use: nothing of it is on this
  computer's disk until Accept (the review's L3; decided 2 Jan, A). The
  Zirah waits `carry::back::SEND_WAIT` (10 minutes) for it: the door for
  room for each piece of a file sent (pages: `PRINT_STALL`, 2 minutes, as
  before: they're read as they come), the shell for each piece and for the
  word after its end (`kSendWaitMs` in remoteprint.cpp, the same number; a
  test in carry.rs reads it). The card waits a tenth less (Decline, or no
  answer within 9 minutes: `stopped`, the stream stopped). What a crash
  leaves of a file being read (`.zirah-remote-<n>-<stamp>.part` in
  Downloads, a name only the app makes, untouched for an hour, the
  person's own; never a folder or a link) goes when the app starts. Pages wait for Print… as
  always; Never, or printing turned off on the Zirah, while pages come:
  they stop at the next piece, and pages spooled whole meanwhile aren't
  kept (`stopped`, `off`; the review's L1).
- **Always**: files go straight into Downloads (one at a time, the room
  check and the mark as ever); pages still wait for Print…. Chosen while a
  file waits for Accept, it's taken.
- **Never**: the app's HELLO leaves `print` and `send` out of its `desk` for
  that Zirah (`desk::app_never_back`, `app_offer_to`), so it has no "On
  <computer>" printer and no Send to for it; chosen while connected, what
  comes is refused (`stopped`), the file coming stops and the pages waiting
  go, and the next connection doesn't offer them.
Where the Zirah's rules keep them off (its `off` when it was last reached,
zirahs.json `rulesOff`), the note says "Turned off on this Zirah. Only its
administrator can turn it back on." for both (then Ask and Always are
greyed; Never never is: it's the person's own), or says which for one.
zirahs.json's changes are made one at a time (`Store::change`), each write
under a temp name of its own (the review's L2). Only the person's own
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
so looking at a root backend takes it; its own AppArmor profile,
`zirah-remote-printer`, lets it read the backend's alone, never trace it or
read its memory, and not once the backend has its go and is in the job's
profile; the computer's own namespaces it knows by PID 1's root mount,
which the backend's mount table must have (anyone may read one; nothing else
in it counts, so mounts anyone makes change nothing), and its own user
namespace) takes only the protected shell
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
(`/usr/lib/cups/backend/zirah-remote`, not one put in its place), in the
computer's namespaces (it sees PID 1's very root mount, as "/"), not
traced, in its AppArmor profile, still the process it looked at (its pidfd),
bringing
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
dumpable, changes to the job's AppArmor profile `zirah-remote-print-job`
(the backend's without root's rights, and no process may read its /proc:
every person's helper has one label, which reads backends before their go,
and could otherwise reopen another's stdin through /proc/<pid>/fd/0; a
backend that can't change prints nothing), opens the job's file, and walls
itself in: Landlock (no files at all; a kernel without Landlock prints
nothing) and seccomp (reading, writing, waiting; nothing else). Backend →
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
