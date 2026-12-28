# Help between friends: get help, and help

Someone you trust sees your screen and shows you how. Both sides of it, and
what each part may do. (Designed 18 Dec 2026: the boards HelpGet and HelpGive.
One app for both sides since 0.9.4.)

## The parts

| Part | What it is | What it may do |
| --- | --- | --- |
| `zirah-shell` (`shell/`, built in through `sources.cmake`) | Makes the code's pictures, starts everything below, draws the bar, the frame, the friend's pointer and notes, asks "May I", writes the visit down | Decides. Nothing of the screen leaves without it |
| `/usr/bin/zirah-friend` | The windows. Started by anyone it only asks the desktop to open the app | As any app |
| `zirah-friend --asked` | The app's first page and "Get help from a friend", started by the desktop with a private socket; its "Let Sam in" counts because the desktop started it | No network of its own |
| `zirah-friend --give` | "Help a friend", the app's other door | Starts a line and a view of its own |
| `/usr/libexec/zirah/zirah-friend-line` (Go, `go/`) | The line between the two computers: meeting point, proof of the code, direct connection, one visit, then it ends. Both sides use it | The network. No files, no screen, no buses (`zirah-seal`, spec `friend-line`) |
| `/usr/libexec/zirah/zirah-friend-view` | Unpacks the friend's picture (VP8) on the side that helps | Nothing: no network, no files, no screen (spec `friend-view`) |
| `zirah-cast-mirror --format vp8` (`src/cast/mirror`, `mirror/vp8out.*`) | The picture of the screen or one window | Reads the screen; only the desktop can start it |
| `plugin/`, inside Wayfire's `libzirah-capture.so` | The friend's mouse and keys, as devices of their own; where the covered windows are | Only the desktop can call it; it refuses protected places by itself (`rules.hpp`) |
| `panel/`, in `zirah-control-panel` | Sharing's card (the switch, the addresses, the name) and Security Center's visits | Reads the record; "Change back" is the desktop's (`HelpPutBack`) |
| `website/help.html`, `website/help/` | The friend's side in any browser | A web page: nothing stored, no other site |
| `meeting/` | A meeting point of our own, for Cloudflare's Workers or any computer with Node (`meeting/README.md`) | Runs elsewhere, isn't in the image; passes sealed notes on |

To the person it is one app, "Help between friends" (`org.zirah.Friend`): one name, one
place in the dock, a first page with two doors, and Back. Underneath it stays two
programs, because one must not have the other's rights: the window that says "Let Sam
in" has no network, and the one with a line to a stranger can't let anybody in here.
The second door starts the other program, which stands where this one stood, and the
first goes when the other has the keyboard (`window/instead.h`). `org.zirah.FriendGive`
is still there, hidden, for docks and Help pages that name it.

What comes from the other side is a stranger's, whoever it is: the line reads
it first (Go, memory-safe, walled off) and lets only the messages below
through, with limits; the desktop checks each again (`friendwire.h`) before
it does anything; the picture is unpacked in a walled-off program.

## Before the code: how it started

The window asks first how this started, as remote help is the favourite tool of
phone tricksters (board FriendSafety). Nothing is picked to begin with, and there's
always one more page before a code:

- "I asked someone I know": *make sure it's really them* (they asked first, ring
  back on the number they always had, nothing about money). Make a code works only
  once the person ticks that they know them and asked themselves, beside the line
  that Zirah can't check who it is and that the choice is theirs.
- "Someone rang or wrote to me", "A message popped up", "Someone I met online":
  *Stop. This is how scams start.* The usual stories, four rules, what to do if
  someone is in already, and no button on. A quiet link leads the slow way: half a
  minute to read, three ticks, the responsibility, and a button held down for three
  seconds. That code is made with `risky`: the desktop then lets the friend see and
  point only, the whole visit. No "May I use it" reaches the person (the friend gets
  "no"), no mouse at the door or in the bar, no files. A new code keeps it; it ends
  with the window, or when the person is back at the question.
- "Who's responsible" (the window's sheet, Help's page `help-responsible`): Zirah
  can't check who is on the other side; the person decides and is responsible, the
  helper for what they do; no warranty, as the GPL says. Words drawn for a lawyer to
  check, not a promise that anyone is safe in law.

## The code

`42-teapot-lantern-anchor`: a number and three of the 256 pictures in
`pictures/pictures.json`, by their ids (English words, the same in every
language; people read and type the names in their own language). The desktop
picks the three with the system's random numbers: 16.7 million codes, one try,
ten minutes. The number is the meeting point's (its "nameplate"); without the
meeting point this computer picks 1 to 99.

- It is for one person, once. Whoever answers it first uses it up: a wrong
  code, rubbish, or somebody who answers and then says nothing for 40 seconds (the public meeting point itself may take 20 for one message).
- A code used up so ("wrong") is made again by the desktop by itself, 4 seconds later, and
  the window says "Someone tried a wrong code, so here's a new one." The third in a row
  isn't: then the window says that someone keeps trying wrong codes, and to try again
  later. "New code", or a friend who gets in, starts the count again.
- After ten minutes it is dead. After a visit it is dead.
- The desktop starts three lines at most in any ten seconds, on either side (each
  knocks once at the meeting point; one made by itself, or asked for again and again,
  waits its turn): Cloudflare turns an address away that knocks more than four times
  (`meeting/README.md`, "On Cloudflare").

## The proof

As Magic Wormhole does it, with its own formats (`go/proof`): SPAKE2
(symmetric, Ed25519; Debian's `gospake2`) over the whole code with the
application id below, keys for each message by HKDF-SHA256, notes sealed with
NaCl's secretbox. Tried against Debian's `magic-wormhole` (`tests/interop.py`).

Messages in the mailbox, one of each from each side:

| Phase | What | Sealed |
| --- | --- | --- |
| `pake` | `{"pake_v1": hex}` | no: it tells nothing of the code |
| `version` | `{"app_versions": {"zirah-help": 1, "name": "Sam"}}` | yes |
| `0` | `{"sdp": …}`: the connection's details with every address found; the one who is helped offers, the friend answers | yes |

The details carry the fingerprint of each side's certificate for the direct
connection (DTLS). They come through a sealed note that only the code opens,
so the meeting point can neither listen in nor put itself in the middle: with
another fingerprint the connection isn't made.

**The link.** Where the page is published (`kPage`), the code can also be sent: the
page's address with the code behind `#`, `https://…/help.html#42-teapot-lantern-anchor`.
A browser sends nothing after `#` to any server, and the page takes it out of the
address bar and the history at once. Whoever has the link has the code; it's for one
person, once, like the read-out one. "Help a friend" takes a pasted link too.

## The meeting point

A mailbox server as Magic Wormhole has it. Address: `friend.json`, "meeting";
default `wss://meet.zirah.org/v1`, Zirah's own (`meeting/`, on Cloudflare's
Workers). Zirah 0.9.9 and older have Magic Wormhole's public one,
`ws://relay.magic-wormhole.io:4000/v1` (from Debian's `magic-wormhole` 0.18.0;
it has no `wss` address). Application id: `shafqatu.github.io/Zirah/help-v1`.

Good manners (promised to the people who run the public one, and kept with
every one, each with a test in `go/mailbox` or `go/visit`):

1. Our own application id.
2. One mailbox per call for help, opened when a code is made, and only with
   "Help between two homes" on.
3. Closed as soon as the two computers have each other; on cancel, time-out, a
   wrong code, no way through; when the line or the desktop crashes (the
   line sees its parent go; the desktop has a crashed line's mailbox closed).
4. Three messages from each side, 16 KB each at the very most; never the
   screen, never the transit relay.
5. An error in its welcome is its last word: no second try, and the window
   says that the meeting point isn't available.
6. No storms: five tries in all for one mailbox, 2, 6, 15 and 30 seconds apart.
   It's a small server with slow moments: one answer may take 25 seconds before it counts
   as lost, and the code waits up to 40 for its number as long as the server is there (the
   window says so after 7). One that isn't there is given up after 9.

It can know: the two internet addresses, when, and the number. Not the
pictures, the names, or anything on the screen.

**Our own** (`meeting/`) speaks the same protocol, and more:

- It has a certificate (`wss://`), without which a page with a lock can't reach it.
- It says "nobody" at once when nobody has that number; the public one says nothing,
  and the friend waits half a minute for the same news.
- One home (an address, an IPv6 /64) has five tries at numbers that nobody has and
  five at others' numbers in ten minutes, makes ten numbers and has three at once;
  then it hears "too many", whatever number it asks for, which Zirah and the page show
  as the meeting point saying no for now. The counts outlive the meeting point's
  naps (`meeting/README.md`, "Limits").
- The page knocks at a `wss://` meeting point three times at most in any ten seconds:
  Cloudflare turns an address away that knocks more than four times
  (`meeting/README.md`, "On Cloudflare").
- The number says in which of nine places of the world its mailbox is: an address that
  begins with `wss://` is asked with `?n=NUMBER`. `ws://` ones are asked as before.

Both sides have to use the same one, so `kMeeting`, the page's `MEETING` and `kPage`
change together, and only in a release. A computer with ours and one with the public
one (0.9.9 and older) find each other on the same network only. Between two homes the
friend hears "nobody": at once from ours, after 35 seconds from the public one (where
a stranger's code with the same number may be used up instead), unless one of the two
sets the other's address by hand.

On a `wss://` line each side makes a sign of life every 40 seconds, and takes a line
that doesn't answer in 15 for dead: a home's router forgets a quiet one.

To find the way between two homes, each computer also asks a STUN server for
its own internet address ("finder" in `friend.json`, default
`stun.cloudflare.com:3478`). The user chose Cloudflare's free one on 18 December 2026;
it sees an internet address and a time, never the screen, the names or the code.

### The same network

Tried first, and all there is when "Help between two homes" is off. The line
of the one who is helped answers, while its code lives, whoever asks this
network for exactly its number (multicast DNS), and runs the same mailbox
protocol itself on port 53319 (TCP), for one mailbox. The firewall opens 53319
(TCP and UDP) while that program listens there, on any network (the person just
asked for help there), and no longer (`Service::isFriendLine` in `src/securityd`).

## The connection

WebRTC (pion, Debian's packages; in a browser its own): one video track (VP8,
from the one who is helped) and one ordered data channel, `zirah-help`. When
no direct way is found in 25 seconds the visit ends with "blocked": about one
time in five a network won't allow it. Nothing is relayed, ever.

**Fast**, measured with two homes 40 ms apart (19 Dec 2026): 0.63 s from the proof's
first note to the first picture, 1.06 s before; with 2 packets in 100 lost all of 120
visits came about in under 2 s. What does it:

- The side that asks gathers its addresses while the notes are still on their way, and
  its offer goes out with its name.
- Enough is enough: once the finder has answered, 120 ms more for other addresses. If it
  hasn't: 1.5 s on the same network, 4.5 s between two homes, where there's rarely a way
  through without its answer (a satellite, a weak mobile line). The finder is asked three times at once, since one lost packet would
  otherwise make a home unreachable.
- A lost packet is sent again after 300 ms in the handshake (DTLS) and after 500 ms, later
  400, in the data channel (`fixes/pion-sctp.patch`; pion's own 1 s and 3 s are for other times).
- The page opens its line to the meeting point when it's loaded, not when the button is pressed.

## What the two may say

JSON on the data channel, at most 4096 bytes, `"t"` says which; places are 0…1
of the picture. Anything else is dropped; 20 such, more than 120 messages a
second, or more bytes of a file than were announced end the visit.
`go/wire/wire.go` and `friendwire.cpp` hold the rules, `website/help/help.js`
keeps them.

The friend:

| | |
| --- | --- |
| `at` x y, `away` | the pointer (point, use) |
| `draw` id p=[x,y,…] | more of a line, 1…64 points (point, use) |
| `ring` id x y | a ring round a place (point, use); drawn 17% of the picture's width wide, 72 high for 240 wide |
| `note` id x y s | a note, at most 280 characters, plain text (point, use) |
| `clear` | lines, rings and notes away |
| `ask`, `give` | may I use it? / no longer, thanks |
| `move` x y, `button` n on, `wheel` x y, `key` n on [s] | mouse and keys (use only): n is 1 left, 2 middle, 3 right; a key is its evdev code and, when it types something, the character |
| `file` id s len, bytes, `file-end` id, `file-off` id | a file; bytes only after `file-yes`, 16 KB a piece, 100 MB at most |
| `look` | a fresh picture, please |
| `bye` | |

The one who is helped:

| | |
| --- | --- |
| `hello` s may | let in: the name, and `see`, `point` or `use` |
| `may` may [len] | changed: `see`, `point`, `use` (for len seconds); or `no` to an `ask`, which changes nothing |
| `paused` on | nothing is shown for now: paused, or the one window that was shared is closed |
| `covered` r=[x,y,w,h,…] | windows that are covered just now, at most 8 |
| `size` x y | the picture's size in its own dots |
| `clear` | lines, rings and notes were taken away |
| `file-yes` id, `file-no` id, `file-done` id | |
| `bye` | |

Before `hello` nothing of the friend's but `bye` is heard, and no picture goes.

## What the friend never sees or reaches

- Passwords, the keyring's and administrator questions, the lock screen,
  notifications: black in the picture (`src/capture`), whatever is shared.
- With "use it with you", the friend's mouse and keys don't reach any of
  these, nor the desktop's questions, this feature's own windows, bar and
  questions; nor keys that switch the console, turn the computer off or belong
  to the desktop (Super). The Wayfire part decides that for itself
  (`plugin/rules.hpp`), and stops for good when the person moves or clicks
  their own mouse, the screen locks, or ten minutes are over. The person's own keys
  go on working beside the friend's.
- During a visit the desktop covers more than usual: `zirah-security`,
  `zirah-clipboard`, `zirah-phone-reply`, the Travel window (it shows the trip
  password), `zirah-keyboard` (the on-screen keyboard, with a password typed on it),
  and `zirah-panel` with the
  notifications in it (the panels quick, look, appmenu, capture, cast, casting,
  media, typing and timers stay to be seen). The picture starts only when all of
  that has answered. The bar, frame, marks and questions are
  `zirah-capture-hidden-friend-…`: in no picture, and out of reach.
- "One window" shows that window and nothing else; when it closes, the friend
  sees nothing.
- Only the person at the computer can answer "May I", "Let Sam in" or a file.
- While the friend has the mouse and keys the frame round the screen is red and
  thicker (8 px), and the bar is red and wider and says never to type a password, a
  PIN or bank details then.

- The person takes their mouse back by moving it, and stops everything with Stop
  in the bar, in the red sign of the top bar, or Super+Esc (registered only
  during a visit).
- When the desktop itself stops (a crash), everything of the visit stops with it, without
  being told: the Wayfire part lets go of the mouse and keys when the desktop's IPC
  connection closes (and lifts what the friend held down), the line and the picture's
  program get a signal from the kernel when their parent dies, the line says goodbye to
  the friend first, and `zirah-securityd` shuts the port as soon as
  the line doesn't listen on it any more.

## Pipes

**Line and parent** (standard input and output): length (u32, little-endian,
of what follows), a kind byte, the rest: `j` JSON, `v` a picture (u32
milliseconds, VP8), `f` bytes of a file. First comes
`{"do":"host","pictures":"teapot-lantern-anchor","name","meeting","finder","lan","port","seconds"}`
or `{"do":"help","code","name","meeting","finder"}` or
`{"do":"tidy","meeting","side","number","mailbox"}`; then `{"do":"say","m":{…}}`,
`{"do":"file-yes","id","len"}`, `{"do":"end"}`. The line says `{"is":…}`:
`mailbox` (number, side, mailbox: for `tidy`), `code` (number, far, why, near),
`far` (false: the meeting point was lost), `knock`, `looking`, `proved` (name,
near), `linked`, `said` (m), `key` (a whole picture is wanted), `rate` (kbps),
`shaky`, `steady`, `over` (why: wrong, expired, blocked, lost, bye, nobody,
used, refused, unreachable, rubbish, setup, end).

**Window and desktop** (`zirah-friend --asked`, a socket the desktop gives it):
one JSON object a line. The desktop sends its whole state (`window/askedapp.h`);
the window says what was clicked.

**Desktop and Wayfire** (its IPC socket, the desktop only): `zirah-friend/watch`,
`zirah-friend/area {"output"|"view"}` (x, y, w, h, covered [[x,y,w,h]…], locked,
gone), `zirah-friend/use {"seconds"}` (at most 600; 0 ends it),
`zirah-friend/input {move|button|wheel|key}`; it says `zirah-friend/over`
(why: mine, time, lock).

**D-Bus** (org.zirah.Shell, the session's own): `HelpFromAFriend()` opens the
window; `HelpPutBack(visit, row)` changes a setting back, "" or why not.

## Files

- `~/.config/zirah/friend.json`: `{"apart": true, "meeting": "ws://…", "finder": "host:port", "name": "Anna", "page": "https://…"}`;
  what's missing has the default. `apart` is the switch "Help between two homes".
- `~/.local/share/zirah/friend/visits.json`: the visits of the last 30 days
  (who, when, what was opened, changed, sent), written by the desktop, read by
  Security Center. Never what was seen or typed. It's there before the friend sees
  anything, is written again every 10 seconds and at each lending or file, and a visit
  that has no end in it gets one when the desktop starts again: `crash`, at the time last written.
- A file that was sent goes to Downloads under its own name, never over
  another, and isn't opened. It carries the marks of a download
  (`user.zirah.downloaded`, `via`, `from`), so that it's asked about when it's opened.
  While it's coming it's a `.part` file with the mark `user.zirah.arriving`; only files with
  that mark are cleared away when the desktop starts again after a crash.

## What it's built with

The line is Go, linked into one file, from Debian's
packages of pion, gospake2, coder/websocket and x/crypto: nothing more in the
image, but a security update of one of them reaches Zirah only with a new
build. `go/go.mod` is there for the paths' versions; nothing is downloaded.
Two of them, pion's dtls and stun, have security faults that Debian 13 hasn't
fixed (19 Dec 2026), one of them serious: somebody on the way between the two
computers could pose as the friend (CVE-2026-135388). So the build makes copies
of Debian's and puts pion's own fixes in (`fixes/fixed.sh`, `fixes/*.patch`;
tests that try the forgery beside them), and stops if a patch doesn't fit any
more or if Debian's unfixed copy would be linked in (`go/notices.sh`). Left as
they are: two ways to make a connection that isn't proved yet cost more memory
or work (CVE-2026-135392, -135393); a visit has one try and ends. `make debian-check`
lists the known holes in these libraries and in Go that are in functions this
program really has, and leaves out the ones the patches name.
The view and the picture use libvpx (already in the image), the spoken numbers
ICU. Without Go, libvpx's or ICU's development files the build leaves that part
out and says so in one line; the window then says that help can't be had. An
image build (`ZIRAH_WHOLE`) stops with an error instead.

The page's proof is JavaScript (`website/help/proof.js` on Debian's build of TweetNaCl-js,
`tweetnacl.js`, unchanged), 52 KB in place of a Go program of 3.7 MB, and gives the same
answers: `tests/proof.json` has fixed ones from Go, three of them of a rare kind. Debian's
gospake2 leaves out the zeros at the end of the shared point and takes the two messages as
short as that, about one time in 256; a program that does it properly would then say that
the right code is wrong, so the page does the same as the desktop.

## Tests

`make tests APP=friend` (`tests/tst_friend.cpp`: the code, the messages and a
misbehaving line with garbage, what a friend reaches, the record, the settings;
and with Go the line's own: proof, mailbox, near, wire, visit, with a mailbox
server of our own), `tests/interop.py` (Magic Wormhole's program), `tests/page.mjs` (the help page's
script and its languages), `tests/meeting.mjs` and `tests/worker.mjs` (our own meeting point:
its rules, `serve.mjs`, and the part for Cloudflare with stand-ins). Nothing in them goes to the public server.
