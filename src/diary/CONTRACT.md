# The locker diary and its ways back (src/diary)

What every app in a locker did (the files it opened, the sites it reached, the
camera, the microphone, your password), and its whole locker put back to an
earlier day. Designed on the canvas (boards "LockerDiary" and "LockerRewind",
18 December 2026); the design is in docs/design.md. This page is what the rest
of Zirah builds on.

"An app in a locker" is a Windows app (src/windows), an app in a Linux box
(src/lockers) or a Zirah Store app (Flatpak). Zirah's own apps have no diary;
virtual machines have snapshots and containers have Copies, both in Lockers.

## Names for an app

| Key | An app |
|---|---|
| `windows:<id>` | a Windows app, `<id>` as in `~/.local/share/zirah/windows/apps/<id>` |
| `flatpak:<app id>` | a Zirah Store app, `flatpak:org.example.Paint` |
| `box:<box>:<desktop id>` | an app of a Linux box, by its entry in `~/.local/share/applications` |
| `box:<box>` | the box itself: what was done in it by hand, or by nothing known |

Which app of a box a program belongs to: `zirah-box run` writes the app's entry
into its environment (`ZIRAH_BOX_APP`), so start box apps with it. The service
only lets it choose among the apps of that same box.

Only `A-Z a-z 0-9 . _ : @ + -`, at most 300 characters.

## Opening its pages

    zirah-control-panel --page security/diary                    every locker, the last 7 days
    zirah-control-panel --page security/diary/<key>              one app, today
    zirah-control-panel --page security/diary/<key>/2026-12-14   one app, that day
    zirah-control-panel --page security/diary/<key>/back         put it back: pick a day
    zirah-control-panel --page security/diary/<key>/back/<way>   the same, with that day picked
    zirah-control-panel --page security/diary/settings           Diary settings

"See its diary" is the second (or the third, for a day), "Put it back…" the
fourth. Inside Control Panel: `host.open("security/diary/" + key)`. In the
shell: `Shell.openSettingsPage("security/diary/" + key)`. A key of an app that
is gone, or that has no diary, opens "every locker".

## The command

`/usr/bin/zirah-diary`, run as the person, for that person only.

    zirah-diary week [--days N]              every app, N days (7), as JSON (below)
    zirah-diary show KEY [--day YYYY-MM-DD]  one app's day, as JSON (below)
    zirah-diary ways KEY                     the ways back it has, as JSON (below)
    zirah-diary put-back KEY WAY             puts its locker back; a line of JSON per step
    zirah-diary undo KEY                     the other way round, from the one set aside
    zirah-diary skip KEY on|off              after --skip-update: changes their mind about the version it left
    zirah-diary since KEY WAY                what it did since that way back: {"documents": [{"path", "last"}],
                                              "sites": [{"host", "up"}], "up": bytes}
    zirah-diary apps                         every app that can have a diary: {"apps": [{key, name, icon, kind, system, shared}]}
    zirah-diary settings                     the settings below, with "leftOutNames", "room", "roomUsed", "roomMost"
    zirah-diary set JSON                     some of them (may ask for the person's password)
    zirah-diary clear [KEY]                  forgets one app's diary, or all of them (asks for it too)
    zirah-diary key DESKTOP-ID               its key, or nothing for an app without a diary

`put-back` and `undo` also take `--skip-update` (the version it leaves isn't
taken again; an even newer one is). Exit codes: 0 done, 1 failed (the reason is
the last line, `{"error": "…"}`, the locker is as it was), 2 wrong use, 3 no
such way.

An option it doesn't know is wrong use, never passed over: a mistyped
`--skip-update` would quietly do something else.

Used by Zirah's own parts only (they run by themselves, and are safe to run twice):

    zirah-diary way KEY update               a way back, before it's updated
    zirah-diary noticed KEY                  something in it was just updated (Zirah's own updaters;
                                              otherwise it's noticed once the app has closed)
    zirah-diary file KEY PATH…               a file handed to a Store app (src/common/diarytell.h: the file
                                              chooser and whatever opens a file in an app)
    zirah-diary crashed KEY --from MS --gone MS --run MS [--first]
                                              a Windows app fell over (its walls, below)
    zirah-diary settle KEY                   after it closed (the shell)
    zirah-diary ready KEY [--quiet] [-- COMMAND…]
                                              before an app opens, see "Opening an app"
    zirah-diary recover [KEY]                finishes what a power cut left in the middle; 4 when it can't be
    zirah-diary tidy                         the old ones go, the room is kept (each night); 1 when some wouldn't go
    zirah-diary forget-ways FOLDER…          travel mode: see below

### Opening an app

A putting back that was left in the middle (`~/.local/share/zirah/ways/<locker>/doing.json`)
is finished before the app opens. When it can't be, because the disk won't let the
folders change places, the app stays closed: a box may have folders of two days then,
and what's done in an app now would be thrown away when it's finished later.

`zirah-diary ready KEY` does both. It exits with 0 (or becomes COMMAND) when the app may
open, also when nothing was left or the note was only left over. With 4 it stays closed,
and the person is told why: the last line of stderr, and on the desktop unless stderr is a
terminal or `--quiet` was given. Whoever starts an app in a locker asks it, and
`putBackLeft()` in `src/common/diarytell.h` tells whether there's anything to ask:

| | |
|---|---|
| Windows app | `zirah-windows run`, `reset`, and `install`/`keep --into` |
| box | `zirah-box` (run, enter, start), `zirah-box-commands`, `zirah-apps-box`, Start in Lockers |
| Store app | `readyFirst()` in front of `flatpak run`: the shell, `launchDetached()`, `zirah-open` |

Who holds the box's lock asks first, because finishing needs that lock alone. A Store app
started past Zirah can't be held back: `flatpak run` typed in a terminal, or one that
D-Bus starts by itself.

## The service

`org.zirah.Diary1`, `/org/zirah/Diary`, on the system bus (`zirah-diaryd`,
src/diary/service). It keeps the records, in `/var/lib/zirah/diary/<uid>`
(root only), because an app allowed into the home folder could read or change
them there. Each caller gets only their own; a caller in a locker (another user
namespace) gets nothing.

| Method | |
|---|---|
| `Week(i days) → s` | every app, as below |
| `Day(s key, s day) → s` | one app's day, as below; day `""` is today |
| `Settings() → s` | `{"files": true, "sites": true, "devices": true, "passwords": true, "days": 30, "wayDays": 7, "leftOut": ["windows:games"]}` |
| `Set(s settings)` | some of them. Turning one off, fewer days and leaving an app out ask for the person's own password (polkit `org.zirah.diary.less`, auth_self) |
| `Clear(s key)` | forgets one app's diary, or all with `""` (the same question) |
| `Report(s json)` | from Zirah's own programs, each for what it alone sees: the shell (windows, camera and microphone, password questions, an app that closed by itself), zirah-diary (a file handed to a Store app, an update, a way back put back, a Windows app that fell over) |
| `TakeOut(as folders) → s` | travel mode's engine only, see below |
| `Forget(as folders)` | travel mode's engine only |
| `PutBack(s json)` | travel mode's engine only |
| signal `Changed(u uid)` | something new for this person, at most every few seconds |

### Closed by itself

For a box app and a Store app the desktop says it, from the crash reports. A
Windows app leaves none, so its walls say it (`src/windows/crash.h` tells how they
know; nothing the app prints is read):

    zirah-windows-wall → zirah-diary crashed windows:ID … → Report {"type": "crash"}
                                                           → org.zirah.Shell.LockerAppStopped(key)

- The service takes a crash from there only when the caller is plainly
  `/usr/bin/zirah-diary`, started by plainly `/usr/libexec/zirah-windows-wall`,
  whose own `--id` is the app the key names. Anyone else gets "Access denied".
  The key comes from the walls, never from the app, and the name from the account's
  own list of Windows apps. At most 200 a day are kept, as for the others.
- `closedByItself()` (core/book) decides whether the person noticed. The program
  they started (`--first`) counts, unless its window had already gone; another
  program of the app counts only if the app's last window went with it.
- `LockerAppStopped` carries a key and nothing else. It has the desktop look whether
  to offer to put the app back, which it decides from the service's records. So
  calling it without a crash does nothing.
- The weekly report (src/report) takes a `windows:` app's `days[].crashes`, `name` and `icon` from `Week`, and `days`, `leftOut` and the four switches from `Settings`.

**What a program outside the lockers can do.** It can run `zirah-diary file …` and add
a false "opened" line to its own person's diary, or start an app's walls itself and
make that app look as if it had crashed. It can never take a line away, and never
reach another account's diary. A program in a locker can do neither: it has no
system bus.

### Travel mode (src/travel)

Folders packed away take their names along. Only `/usr/libexec/zirah/zirah-travel-engine`
may ask (`zirah_trust::runs_plainly`: that very file, in the computer's own mount
and user namespaces, not traced), and only for its own account.

- `TakeOut` gives, as one JSON text, the lines that name a file in these folders
  (absolute paths; what the app was called comes along). Nothing is removed yet.
- `Forget` removes them for good: each day's file is written anew, and the old one
  is written over before it's unlinked. Safe to run again, and after a power cut
  what was still to be written over is found and done at the next start.
- `PutBack` puts them back beside what's new; days past the diary's 30 (or 7, 90)
  are dropped. At most 32 MB; only paths in the caller's home, nothing hidden,
  every number is brought into range, and the rest is ignored. Twice is as once.

**Ways back hold no documents.** They're copies of lockers: the Windows drive
without the person's own folders, a box's system and its hidden settings
folders, a Store app's `~/.var/app/<id>`. So packing Documents, Pictures and the
like leaves nothing there. An app's own lists of recent files inside its locker
can still name one, as they do in the locker itself. If travel mode packs (or
empties) a locker's own place (`~/.local/share/zirah/windows/apps/<id>`,
`~/.local/share/zirah/boxes/<box>`, `~/Linux files/<box>`, `~/.var/app/<id>`),
its ways back go with

    zirah-diary forget-ways FOLDER…          those whose locker lies in (or holds) one of these folders
    zirah-diary forget-ways --all            every one

run as the person. It goes on with the others when one can't be removed, then says
`{"error": "…", "left": [KEY, …]}` and exits with 1. What counts is what's still on the
disk, also half of a copy. The ways of a box are removed through Podman, which needs a user
namespace: a service that isn't allowed one has to start this outside its own walls. What a
putting back in the middle still needs stays, and is named in `left`. They aren't carried along: after the trip the next ones are
made as the apps are used. Files in `~/.local/share/zirah/ways` are plain
copies on the encrypted disk, unlinked and not written over.

### Week

```json
{ "today": "2026-12-18", "days": ["2026-12-12", "…", "2026-12-18"],
  "apps": [ {
      "key": "windows:tinytasks", "name": "Tiny Tasks", "icon": "…", "kind": "windows",
      "box": "", "system": "", "version": "2.4", "since": "2026-12-18", "here": true, "ways": true,
      "total": {"minutes": 148, "files": 9, "sites": 1, "stopped": 1, "bytes": 98304, "mic": 40, "camera": 0, "passwords": 1, "crashes": 0},
      "days": [ {"day": "2026-12-12", "minutes": 22, "files": 2, "sites": 1, "stopped": 0, "bytes": 49152,
                 "mic": 0, "camera": 0, "passwords": 0, "crashes": 0, "hot": false} ] } ],
  "unusual": [
      {"kind": "files", "key": "flatpak:org.example.Photo", "name": "Lumen Photo", "day": "2026-12-14", "n": 214, "usual": 12, "online": false},
      {"kind": "crashes", "key": "flatpak:org.example.Orbit", "name": "Orbit Browser", "day": "2026-12-18", "n": 3, "since": "update", "update": "2026-12-14"} ] }
```

`here` is false for an app that's gone, `ways` true when it has a way back;
`system` is a box's Linux (`debian`, `fedora`…). `kind` is `windows`, `flatpak` or `box`; `mic` and `camera` are seconds, `bytes`
both ways together. `unusual` is plain counting, the newest first: 30 files or more in a day and over
three times the most on any day before it (for an app with at least three days of
records), or closed by itself three times (`since` is `"update"` when all of them
came after its last update). No AI looks at any of this.

### Day

```json
{ "key": "windows:tinytasks", "name": "Tiny Tasks", "kind": "windows", "day": "2026-12-18",
  "open": [[46800, 50100]], "minutes": 148,
  "files": [{"path": "/home/alex/Documents/Weekend list.txt", "first": 47000, "last": 47000, "n": 1, "changed": false}],
  "moreFiles": 0,
  "sites": [{"host": "tinytasks.example", "bytes": 49152, "up": 12288, "n": 3, "stopped": 0, "why": "", "at": [47100], "box": false}],
  "mic": [[48000, 48040]], "camera": [],
  "passwords": [{"at": 46900, "what": "startup", "words": "", "said": false}],
  "crashes": [{"at": 50100}], "updates": [{"at": 46000, "from": "2.3", "to": "2.4", "after": 1797220000}],
  "putBack": [{"at": 50000, "to": "2026-12-14"}] }
```

Times are seconds since midnight, here. (`after` is a whole time, in seconds since
1970: when the app was last seen without that update. What went wrong since then
counts as after it.) `box: true` marks a site the whole box
reached (the apps of a box share its way online).

### Ways

```json
{ "key": "windows:tinytasks", "name": "Tiny Tasks", "version": "2.4", "bytes": 1395864371, "shared": [],
  "system": "", "icon": "…", "canSkip": false, "tooBig": false, "busy": false, "unfinished": false,
  "ways": [ {"id": "20261214-0904-update", "at": 1797221040, "day": "2026-12-14", "why": "update",
             "version": "2.3", "before": "2.4", "changed": 14, "apart": 22, "bytes": 73400320} ] }
```

`why` is `day` (the end of a day it was used), `update` (just before an update)
or `undo` (what "Put it back" set aside). `changed` counts the files that differ from
the way before it, `apart` those that differ from now; `canSkip` says whether the
version it leaves can be skipped; `tooBig`: the locker doesn't fit the room, so it
has none. Of each locker the last three `undo` ones are kept. `stopped` counts the times a site was refused, of `n`. `shared` names the other apps that
live in the same locker and go back with it (apps of one Linux box).

## Pictures

`ZIRAH_DIARY_SAMPLE=1` gives the pages the board's made-up apps, without the
service (with `ZIRAH_DIARY_SAMPLE_OPEN=going|done|offer|menu` for the sheets,
the shell's card and the dock's menu).
