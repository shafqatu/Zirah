# Lend it safely: what the parts agree on

Designed on the canvas (LendStart, LendDesktop, LendBack, LendSafe) and built as
drawn with the user's picks (23 Dec 2026, for 0.9.7). One switch hands the
computer to someone else: they get a walled desktop of their own at once, the
owner's session waits behind, locked, with the keyring locked, and only the
owner's password takes it back. Words people see: "Lend this computer", "Lent
to Alex", "Give it back", "Take it back", "More time", "walled off", "Alex's
things", "Alex's space". Never "guest", "kiosk", "sandbox".

The picks (they decide everything below):

| | |
| --- | --- |
| P1 | Switch at once, no restart. The borrower is a second account beside the owner's; the owner's files stay unlocked underneath (walls, not a vault) |
| — | The owner's session waits with its apps open; the keyring locks (`LockAll`); the owner's password unlocks it again |
| P2 | The borrower's files go in the swap part with a key of their own (swap off while lent, zram only); without a swap part, memory only |
| P3 | Time's up: warnings 10 and 1 minute before, then the borrower's desktop locks; their files wait for the owner |
| P4 | Apps install into the borrower's own space only and go with it; a child installs nothing |
| P5 | Kinds: Friend, Child, Partner, Others (Others has the Repair shop preset) |
| P6 | No administrator for anyone; a repair shop gets a Terminal box with root inside, nothing of the owner's in it |

## The programs

| Program | Runs as | What it does |
| --- | --- | --- |
| `/usr/libexec/zirah/zirah-lendd` | root, `zirah-lend.service` | everything that needs root: the borrower's account, space, walls, the session switch, the record, the note. System bus `org.zirah.Lend` |
| `zirah-lent-session@USER.service` | the borrower | the borrower's desktop (`/usr/bin/zirah-session`) on virtual terminal 8, PAM stack `zirah-lent` |
| the shell, the lock screen, the greeter, Control Panel | as they are | the faces; QML gets the singleton `Lend` (`client/lendinfo.h`, `sources.cmake`) |

`zirah-parts-helper` (src/admin) owns the swap part, so it makes and wipes the
borrower's space there: `lend-space-make`, `lend-space-open`, `lend-space-close`,
`lend-space-wipe` (the key on standard input, 64 bytes). `swap-start` leaves the
part alone while `/var/lib/zirah/disk/swap-lent` exists.

## The borrower's account

- One lending at a time. The account is `zlent0` (uid 59000) for every lending
  that isn't kept; a Partner whose desktop is kept has `zlentN` (59001 + n), the
  same uid every time, so the kept files stay theirs. Uids 59000–59099: above
  1000 (people), below 60000 (Zirah's system range), so securityd treats them
  as a person and asks *them* about new connections.
- GECOS = the name the owner typed ("Alex"). Groups: `zirah-lent` always,
  `zirah-lent-firmware` / `zirah-lent-addons` when Others switched those on.
  Nothing else (no sudo, no adm, no netdev).
- Home = the space, mounted at `/home/zlentN`, mode 0700, owned by the
  borrower. A fresh one gets `/etc/skel`.
- No password, or the PIN chosen on Hello (`SetPin`), hashed with yescrypt. The
  account exists only while lent (`userdel` at take-back; a kept Partner's uid
  is written down with the kept desktop).

## The borrower's space

| Kind | Where | Key |
| --- | --- | --- |
| swap part there (0.9.6+ installs) | LUKS2 on Zirah's swap part, ext4, `/dev/mapper/zirah-lend` | 64 random bytes, `/var/lib/zirah/lend/space.key` (root 0600, on the encrypted Your files) until the owner decides |
| no swap part | tmpfs (a quarter of the memory, at most 8 GB) | none: gone at a restart (the Lend sheet says so before) |
| Partner, kept | `/var/lib/zirah/lend/kept/<id>/desktop.img` (LUKS2 in a sparse 32 GB file inside Your files, ext4) | made by zirah-lendd at the first lending, handed to the owner's shell, kept in the owner's keyring (item "Kept desktop for Jo"); passed back at each lending; a copy in `space.key` only while lent (for a restart) |

Swap is off while lent: zram stays. Throwing away (the swap part): the LUKS
header is wiped, the part's first MiB written blank, the marker removed and
`swap-start` run, so it's swap again with a new key.

## The walls

- **Files.** The owner's home is 0700 (checked at Start; the note says so if
  it isn't). `fanotify` (FAN_OPEN on the filesystems holding /home) writes down
  every file under another person's home opened by the borrower's uid: the
  note's "None of your files were opened" is that record. Partner's folder to
  look at is a read-only, id-mapped bind of the owner's folder (owner's uid shown
  as the borrower's), at `/home/zlentN/<Owner>'s <Folder>`; opens there are
  counted as looking.
- **Keyring.** Locked by the owner's shell before the switch (`LockAll`);
  `Switch()` refuses while the owner's lock screen isn't up.
- **The owner's session** is on terminal 1, locked; the compositor never draws it
  on the borrower's terminal. The owner's runtime folder is 0700.
- **Processes and folders** (systemd drop-ins zirah-lendd writes in
  `/run/systemd/system` for `user@UID.service` and the borrower's session):
  `PrivateTmp=yes`, and every other home, `/run/user/N` and `/media/USER`
  made inaccessible; for their service manager, which starts every app they
  open (the shell starts apps as its units), the portals, Flatpak and the
  terminal, also `ProtectProc=invisible` (other people's processes can't be
  seen). The desktop's own unit (Wayfire, the shell, the lock, Zirah's helpers)
  keeps the whole `/proc`: there the kernel would hide the setgid shell and
  lock from Wayfire (their saved group isn't Wayfire's), and Wayfire couldn't
  know them. Workflows' agent and editor, which run a person's own commands,
  are inaccessible in that unit, and it holds no `CAP_WAKE_ALARM` (systemd's
  ambient one for a `User=` + `PAMName=` service would hide Wayfire from the
  shell). Every person's home is made 0700 for the lending and put
  back as it was afterwards.
- **Firewall** (`table inet zirah_lend`, made and removed by zirah-lendd):
  the borrower's sockets (`meta skuid 59000-59099`) may not reach private,
  link-local or CGNAT addresses (v4 and v6) unless "Your home devices" is on;
  loopback only to the resolver (127.0.0.53/54 port 53) and, with home devices,
  printing (631); the owner's saved Wi-Fi not at all when "Use my Wi-Fi" is off
  (`oifname` of the Wi-Fi while it's on a network the owner saved); everything
  when "The internet" is off. Their connections are marked (`ct mark 0x4c454e44`) so
  both directions are counted (`lend_out`, `lend_in`). LAN tries are logged with
  the prefix `zirah-lend-lan: ` (the note's "The walls stopped").
- **Child**: only the sites the owner ticked (and the hosts those sites need,
  `siteHosts()`), and no installs. If OpenSnitch's engine isn't running, the
  child gets no internet at all (`sitesBlocked`). zirah-lendd writes, in place
  (the engine ignores renamed files), two OpenSnitch rules for
  uid 59000 itself, `/etc/opensnitchd/rules/001-zirah-lend-sites.json` (allow:
  `dest.host` matching the sites) and `002-zirah-lend-rest.json` (reject the
  rest), and removes them at take-back; securityd names them `lend`.
- **Admin**: `05-zirah-lend.rules` (polkit; before Zirah's other rules) says no
  to every action for `zirah-lent` except the person-at-the-computer ones listed
  there (USB answers, sleep, sound, new sticks; not Block all network, which
  would outlast the lending) and, with
  `zirah-lent-firmware`, Zirah's and fwupd's firmware updates. Driver add-ons go
  through `InstallAddon` (zirah-lendd asks zirah-updated as root). Every no is
  logged `zirah-lend: refused ACTION`. No restart or shut-down for a borrower.
- **Sign-ins**: the account is expired (nothing signs in as it) until the
  switch and from the first step of taking it back. `pam-configs/zirah-lent`
  (in common-account) refuses a lent account in every PAM service but
  `zirah-lent`, `systemd-user`, `zirah-lock`, `zirah-password-check` and
  `zirah-lend-check`: no text console, su, SSH, remote desktop or greetd
  session as zlentN.
- **Home networks**: `lan4`/`lan6` also hold the networks this computer is on
  (routes without a gateway, refreshed every 30 s) and NAT64's ways to the
  private IPv4 networks. Without "Your home devices", CUPS's and Avahi's sockets
  aren't in their desktop either (`InaccessiblePaths`), nor are network drives
  (polkit: only with `zirah-lent-home`). With the internet off, names aren't
  looked up either.
- **No subordinate ids**: a lent account gets no `/etc/subuid`/`/etc/subgid`
  ranges (`useradd -K SUB_UID_COUNT=0`, and any other line removed). With them,
  a process of theirs in a user namespace would run as an id outside
  59000–59099, past every wall and outside its groups. Podman in their desktop
  maps only their own id (`~/.config/containers/storage.conf`:
  `ignore_chown_errors`); Flatpak needs no ranges.
- **Bus names**: without "Your home devices" (`zirah-lent-nohome`) Avahi's,
  without the internet (`zirah-lent-offline`) resolved's, closed to them
  (`org.zirah.Lend.conf`); and without the internet `/run/systemd/resolve`
  isn't in their desktop either.
- **Processes**: besides `ProtectProc=invisible` for their apps, the other
  people's cgroup trees are inaccessible and the bus won't give them systemd's
  `GetUnitProcesses`/`GetProcesses` (`org.zirah.Lend.conf`). Known limit: a
  program of theirs that got one of Zirah's own desktop helpers to start it
  directly (not as a unit) would see the list of processes, the owner's frozen
  apps and the files named in their command lines among them; nothing more of
  the owner's.
- **Sticks**: a borrower opens, unlocks, ejects or powers off only a disk that
  came while it's lent. polkit asks `zirah-lendd --mountable DEVICE SERIAL` (as
  polkitd), which compares hashed serials with `/run/zirah/lend-disks`, written
  at Start.
- **Time's up**: their desktop locks, their apps, background services and
  containers freeze (`app.slice`, `background.slice`, `user.slice` in their
  user manager) and their sockets stop (nft set `stopped`) until more time.
- **A child's engine**: zirah-lendd checks OpenSnitch's engine every 30 s.
  While it isn't running the child's sockets are stopped (`sitesBlocked`);
  when it's back its two rules are written again and they go on.
- **Known limits**: home networks reached only through the router (a sibling
  /64 of a /56, a public IPv4 subnet behind it) and a network's own PREF64
  aren't walled; abstract unix sockets of the owner's apps share the network
  namespace; between two 30 s checks a crashed engine lets a child's traffic
  by for a moment.
- **Administrators only**: driver add-ons and firmware switches need an owner
  in the administrators' group; Decide removes only add-ons installed during
  that lending.
- **Leftovers**: at take-back their network drives and sticks are unmounted
  and the app firewall's answers for lent uids forgotten. A process that
  outlives SIGKILL keeps the walls and the expired account until the next
  start, and Start refuses until then.
- **USB**: as at Standard; the borrower's shell answers, never "Remember"
  (securityd's `AnswerUsb` never remembers for uids 59000–59099).
  At take-back every device allowed while lent is blocked again, so the owner is
  asked.
- **Installs**: Flatpak `--user` and Lockers boxes live in the home, so they go
  with the space (the Store installs `--user` for a borrower, "Into Alex’s space
  only"; never through its pkexec helper). Child: Store, Installer and Lockers
  refuse (`Lend.child`).
- **Waits**: no alarms (the owner's session is off screen and paused), no
  restarts for updates (zirah-updated refuses `RestartToUpdate`, `GoBack`
  and `TryAgain` while `state` isn't `none`/`back`; updates still download), no shutdown or restart from the borrower's desktop (only Sleep);
  a power cut is handled below.

## The bus: `org.zirah.Lend` / `/org/zirah/Lend` / `org.zirah.Lend1`

Passwords, PINs and keys travel in a pipe (`h`), never in a message. **The
owner's password is typed only on the owner's own lock screen** (and at
sign-in after a cut), never on the borrower's desktop: an app of theirs could
draw a copy of anything there. The owner's lock shows the owner's own wallpaper,
which the borrower can't read, and says so. Callers are
told apart by the kernel (`src/common/protectedcaller.h`): "owner's shell" =
the protected shell of a normal account (uid ≥ 1000, not 59000–59099) in the
active session on seat0; "borrower's shell/lock" = the protected shell/lock of
the lent uid; "owner's lock" = the protected lock of the owner. Password checks
are PAM (`/etc/pam.d/zirah-lend-check`: password only, no finger) with 5 tries,
then 1 minute, doubling.

| Method | Who | What |
| --- | --- | --- |
| `Start(a{sv} plan, h password, h keptKey) → (s id, h newKey)` | owner's shell | checks, writes the plan, prepares (Progress), then state `ready`. newKey: a new kept desktop's key for the keyring (else an empty pipe) |
| `Switch()` | owner's shell | state `ready` and the owner's lock up: starts the borrower's desktop and switches to it; state `lent` |
| `Cancel()` | owner's shell | before `Switch`: undoes everything |
| `GiveBack(s want)` | borrower's shell or lock | `want` = `back` or `time`; state `handing` (from `lent`), status `asked`; switches to the owner's terminal (the lock shows "Taking it back from Alex" / "Alex asks for more time") |
| `Resume()` | owner's lock | from `handing`/`timeup`, or `lent` when the owner's lock came to the front by itself: back to the borrower's desktop, no password |
| `Continue(h pin)` | the greeter, state `restarted` | their PIN if they chose one; zirah-lendd starts their walled desktop (never a greetd session); refused while `noContinue` |
| `TakeBack(h password)` | owner's lock; the greeter (after a cut, or when the owner's session is gone) | ends it (below); state `back` |
| `MoreTime(h password, x until)` | owner's lock | until = unix seconds, 0 = until I take it back; from `handing`/`timeup` it goes back to the borrower (thawed, unlocked) |
| `SetPin(h pin)` | borrower's shell | 4–8 digits, or empty for none |
| `Note(s id) → s` | owner | what happened (below), as JSON |
| `Decide(s id, a{sv} choices)` | owner's shell | `things`: `throw` / `folder` / `keep` (Partner); `folder`: the kept folder's name in the owner's language (else "NAME’s things · 12 Dec", in English); direction marks and controls are taken out, "/" becomes "-" (client/foldername.h); repair: `addon:NAME` → `keep`/`remove` |
| `History() → s` | any person (not a borrower) | the last year, newest first (a JSON list of notes' heads) |
| `Kept() → s`, `RemoveKept(s id)` | owner | Partner's kept desktops (JSON: `[{id, name, uid, bytes, since, last}]`) |
| `InstallAddon(s name)` | borrower's shell, Others with add-ons on | a Zirah-signed driver add-on (updated's own install); kept or removed afterwards |

Signals: `Changed()` (the status file changed), `Progress(s step)` (`space`,
`walls`, `desktop`), `Warn(i minutes)` (10, 1).

Refusals are named errors with an English message (for the journal); the
client says them in the person's words: `org.zirah.Lend.Error.NotAllowed`
(not this caller), `.WrongPassword`, `.Wait` (message: seconds to wait),
`.NotNow` (not in this state), `.NoLock` (Switch before the owner's lock is
up), `.Failed`, and `org.freedesktop.DBus.Error.InvalidArgs` (a bad plan, PIN
or end time).

Driver add-ons come in at the **next start** (only language packs join at
once): a repair shop installing NVIDIA's add-on sees it after a restart, which
a borrower can't do, so the Doctor's Drivers page says "Comes in when Sam
next starts the computer".

## The status: `/run/zirah/lend.json` (0644, for everyone)

```json
{"state": "none|preparing|ready|lent|handing|timeup|restarted|back",
 "id": "20261223-140512", "kind": "friend|child|partner|others", "preset": "repair|",
 "name": "Alex", "user": "zlent0", "uid": 59000,
 "owner": "sam", "ownerUid": 1000, "ownerName": "Sam Lee",
 "since": 1798011912, "until": 1798015512,
 "switches": {"internet": true, "homeDevices": false, "wifi": true, "installs": true,
              "tests": false, "addons": false, "firmware": false},
 "share": "Photos", "space": "swap|memory|kept", "spaceBytes": 12000000000,
 "note": "Some keys stick.", "pin": false, "returning": false,
 "warned": 0, "backId": "", "asked": "back|time", "sitesBlocked": false, "noContinue": false, "thingsLost": false, "ending": false,
 "switching": false, "keptId": ""}
```

No secrets, no sites, no file names but the shared folder's. `none` has only
`state` (and `backId` while a note waits).

## States

`none` → Start → `preparing` → `ready` → Switch → `lent` ⇄ GiveBack/MoreTime ⇄
`handing`; `lent` → the end time → `timeup`; `lent`/`handing`/`timeup`/`restarted`
→ TakeBack → `back` → Decide → `none`. Cancel from `preparing`/`ready` → `none`.

Each step is written down (`/var/lib/zirah/lend/current.json`, root 0700
folder) before it's acted on and is safe to run again. At start-up zirah-lendd
(before greetd) finishes what was left: `ready`/`preparing` → cancelled;
`lent`/`handing`/`timeup` → `restarted` (space opened again from `space.key`,
account and walls back; the owner's open apps are gone, as after any cut); an
ending half-done → finished. In `restarted` the greeter offers two ways in:
Alex (Continue: `Continue(pin)`, zirah-lendd starts the walled desktop) and Sam
(Take it back, the password, which the greeter passes to `TakeBack` before
Sam's session starts). The account opens again only once every wall is back;
if one isn't, `noContinue` and only Take it back. With nothing lent, any lent
account left over is removed at start-up.

## Taking it back

1. `ending` written down and published. The borrower's shell, reading it, ends
   their typing helper (Fcitx) the clean way while their compositor is still
   there (it saves its settings and history); zirah-lendd waits up to 3 s for
   it. Then the borrower's session stopped, every process of the uid ended
   (`loginctl terminate-user`, then SIGKILL after 5 s). No core files of their
   crashes (`LimitCORE=0` in both units, and `@zirah-lent - core 0` in
   `/etc/security/limits.d/30-zirah-lent.conf`, since Debian's pam_limits line
   for `*` would allow them again); the journal still names a crash, and Console
   leaves those of uids 59000–59099 out of the owner's list.
2. The record's last readings; fanotify, the firewall table and Partner's share
   go; the space is unmounted and closed (its key kept until the owner decides).
3. The account removed. USB devices allowed while lent are blocked again.
4. The note written to `/var/lib/zirah/lend/history/<id>.json`; state `back`;
   the owner's terminal switched to. The owner's lock that took it back unlocks
   with the same password and runs `zirah-keyring --unlock` with it (`LockAll`
   is undone).

## The note (`Note(id)`)

For pictures without a service: `ZIRAH_LEND_SAMPLE=DIR/lend.json` makes `Lend` read that
status and `lend-note.json`, `lend-history.json`, `lend-kept.json` beside it, and ask nobody.

```json
{"id", "kind", "preset", "name", "since", "back", "minutes",
 "apps": [{"app": "org.zirah.Office", "name": "Zirah Office", "from": t, "to": t}],
 "devices": [{"name": "USB DISK 32 GB", "kind": "storage", "from": t, "to": t, "allowed": true, "stillIn": false}],
 "internet": {"bytes": 312000000, "network": "Lee home", "spans": [[t, t]]},
 "walls": [{"at": t, "what": "lan", "to": "192.168.1.20"} | {"at": t, "what": "admin", "action": "…"}],
 "checks": {"keyring": true, "files": true, "filesOpened": 0, "looked": 14, "startup": true,
            "secureBoot": true, "pluggedIn": [], "apps": true, "homeOpen": false},
 "things": {"files": 3, "bytes": 24000000, "decided": "" },
 "repair": {"addons": [{"name": "nvidia", "title": "NVIDIA graphics", "decided": ""}],
            "firmware": [{"device": "Touchpad", "from": "1.4", "to": "1.6"}],
            "checkup": {…}, "note": "Some keys stick."}}
```

`repair.checkup` is the Doctor's repair check-up as the shop left it in their
space, `~/.local/state/zirah/doctor/repair-checkup.json` (read by zirah-lendd at
take-back, while the space is still open; at most 256 KB, the borrower's own
regular file, no links); `repair.firmware` is its `firmware` list.

`History()` gives each note's head: `{id, kind, preset, name, since, back,
minutes, apps, devices, sticks, sticksAllowed, stopped, sites, kept, decided, addonsKept,
addonsRemoved, spans, nothingReached}` (counts, not lists; `spans` the
internet's `[[from, to]]`), only the caller's own lendings.

Kept a year, then removed; Security Center › Lending lists them, the weekly
report says "Lent once: to Alex, for 53 minutes".

## Who does what (files)

| Part | Files |
| --- | --- |
| service | `src/lend/service`, `zirah-lend.service`, `zirah-lent-session@.service`, D-Bus/polkit/PAM files here |
| client (QML `Lend`) | `src/lend/client/lendinfo.{h,cpp}`, `sources.cmake` |
| owner's faces | shell: power card "Lend this computer…", the Lend sheet, Switching, Welcome back |
| borrower's faces | shell (lent mode): Hello, the Lent tag (overlay layer: above full screen), the Lent card, warnings, USB without Remember, power: Sleep only; Files: "Sam's files · walled off" |
| locks | lock: "Taking it back from Alex", Take it back, Give Alex more time, Back to Alex (`Resume`); the borrower's time's-up face (Ask Sam for more time / Give it back: `GiveBack`); the Lend button. Greeter: two ways in after a restart |
| pages | Control Panel › Security Center › Lending (history, kept desktops); weekly report line; Doctor's Hardware, Drivers, Firmware pages for the Repair preset |
