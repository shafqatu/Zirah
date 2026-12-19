# Open it just this once: what the parts agree on

Designed on the canvas (OnceOpen, OnceKinds) and taken as drawn (18 Dec 2026).
Any program, document, archive or link can be opened in a locker that sees only
it, without the internet, and is thrown away when it closes. People see "Just
this once"; "once-locker" in running text. Never "sandbox", "container", "Wine".

## The programs

| Program | What it does |
| --- | --- |
| `/usr/bin/ferrix-once` | the command everything uses (below) |
| `/usr/bin/ferrix-once-window` | its windows: the question, "Opening…", "Gone" (app id `org.ferrix.Once`) |
| `/usr/libexec/ferrix/ferrix-once-wall` | the walls (namespaces, a throwaway home) for Windows programs, documents and links |
| `/usr/libexec/ferrix/ferrix-once-net` | inside a once-locker's network: answers its name lookups and notes them; `once0`, a way out that ends there, notes addresses used without a name |

Linux apps run in a fresh Podman container made from a saved image instead of
the wall (`ferrix-apps-box once-image debian|fedora` makes the image).

    ferrix-once open FILE|URL        open it just this once; returns when its locker is on its way
    ferrix-once ask FILE|URL         the question first (Just this once / Open normally)
    ferrix-once check FILE|URL       {"can":bool,"kind":…,"ask":"", "program","macros","new-sender" or "link"}
    ferrix-once list                 the state files below, as one JSON array
    ferrix-once online ID            "Let it go online", for that once
    ferrix-once throw ID|all         close it and throw it away
    ferrix-once keep ID NAME         save a file it made in Downloads (checked); prints {"kept":PATH}
    ferrix-once done ID              the "Gone" card was read: its files to keep go too
    ferrix-once tidy                 at sign-in: throws away what a crash or a power cut left
    ferrix-once run ID               (its systemd user service) the keeper of one once-locker

A program outside Ferrix's walls starts it with `ferrix::launchDetached`
(src/common/opener.h), so the person's click travels along; a sealed app
(Mail) asks through ferrix-open, which decides (below).

## One once-locker

Its id is 8 hex digits. Everything of it runs in the systemd user service
`app-ferrix-once-<id>.service` (app.slice): **a process is in a once-locker when
its /proc/<pid>/cgroup has `/app-ferrix-once-<8 hex>.service`**. The compositor
(the dashed edge, the chip, paste in only) and the firewall know it by that.
Programs inside can't leave that cgroup: they have no session bus, no systemd
and no writable cgroup file system.

### Its state: `/run/user/<uid>/ferrix-once/<id>.json`

Written whole and renamed into place by its keeper whenever something changes;
removed when it's over. The shell watches the folder.

    id, kind         "windows" | "linux" | "document" | "link"
    name             the file's name, or the link's site ("share-files.example")
    title            what the window is about ("Tiny Tasks Setup"), falls back to name
    app              what runs it: "Ferrix Office", "Firefox", "" for programs
    icon             an icon's file or theme name, or ""
    file, url        what was opened (one of them)
    from             "Mail", "Files"… when known, else ""
    state            "starting" | "open" | "closing" | "gone" | "failed"
    step, progress   while starting: words for the person, 0…1 or -1
    error            why it failed
    started          seconds since 1970
    online           it has the internet now
    asks             the setting is "Ask", and it tried a site: show the question
    tried            [{"name":"stats.example","times":3,"allowed":false}], newest last, 40 at most
    written          {"files":38,"bytes":212000000}
    programs         ["TinyTasks-Setup.exe","tt-helper.exe"]
    page             links: {"host":"share-files.example","password":true,"saved":false,"known":false}
                     when the page in front asks for a password (saved: Ferrix Passwords has one
                     for it, known: it could be asked); else absent
    made             state "gone": [{"name":"Tiny Tasks licence.pdf","bytes":84000,"check":"ok"|"warn","text":"…"}]
    installable      state "gone": "Install…" makes sense (a program or a package)

### What it tried: `~/.local/share/ferrix/once/diary.json`

A JSON array, newest first, entries older than 30 days dropped at each write:
`{id, kind, name, title, app, started, ended, online, tried, written, programs, kept:[names], password:bool}`
(`tried` etc. as above). Security Center reads it.

### Scratch: `~/.local/share/ferrix/once/<id>/` (deleted when it closes)

## Settings: `~/.config/ferrix/once.json`

Read through `ferrix::once::Settings` (src/common/once.h). Missing = the default.

    ask.programs     true    Programs and apps from the internet
    ask.macros       true    Documents with macros
    ask.attachments  true    Mail attachments from new senders
    ask.links        false   Links in mail from new senders
    internet         "off" | "ask" | "on"     default "off"
    clipboard        "in" | "both"            default "in" (what you copy can go in, nothing comes out)
    files            "ask" | "never"          default "ask"

Right-click › Open just this once works on any file, whatever is set.

## Where a file came from: extended attributes

Read and written only through src/common/once.h. They travel with a file moved
or copied in Files, and to files taken out of a marked archive.

    user.xdg.origin.url      the address it was downloaded from (the freedesktop.org name; Chrome-type browsers write it too)
    user.xdg.referrer.url    the page the download was on
    user.ferrix.saved-by     "Firefox", "Downloads", "Mail", "Nearby Share"
    user.ferrix.mail-from    who sent it ("Accounts Team <accounts@example.com>")
    user.ferrix.new-sender   "1": you had never written to them when it came
    user.ferrix.opened       "<size>:<mtime>": the person chose Open normally; not asked again while it's the same file

A file with any of the first four came from the internet (the globe in Files).

## The internet inside

Offline, a once-locker has a loopback and `once0`, a tunnel `ferrix-once-net`
itself reads: whatever goes there is noted and refused at once. "Let it go
online" starts pasta (the keeper does), and so does fetching a package's parts,
before anything of the package runs. **Off is only reported once pasta is gone**
(SIGTERM, then SIGKILL) and the locker's own end of it is down; if that can't be
made sure after fetching parts, the package isn't opened. A child of the keeper
starts with an empty signal mask: the keeper blocks SIGTERM for itself, and a
pasta that inherited that outlived it (found 18 Dec; `tests/trial.sh` tries it).

"Suggested" only picks a card. What the person picked is what happens, also when
the virus check ends after they pressed the button (0.9.3 went on with the
suggestion), and "Install…" on the "Gone" card opens the Installer with
`--install`, so Install is picked there.

## Programs inside what was opened

A program in an archive is opened by `ferrix::openDocument`, which sees
`FERRIX_ONCE` and runs it in the same locker: Windows programs with
`ferrix-windows open --here`, AppImages unpacking themselves, program files and
runnable scripts in a terminal. Packages need a locker of their own, so it says
to unpack the archive as usual first. Files unpacks an archive as it opens it
with `ferrix-files --unpack FILE`.

## The question

`ferrix::once::whyAsk(path)` says whether to ask before opening: `macros` and
`new-sender` (documents), `program` (the Installer shows "Just this once"
picked, instead of a second question). `ferrix::openDocument` (Files, the
desktop, search, Downloads) and ferrix-open (Mail) ask by starting
`ferrix-once ask PATH` in place of the app.

## The compositor (src/decoration, src/desktop-plugin)

- A once-window has a ring in the 6 px resize margin: 3 px dashes over a solid
  underlay, and a "Just this once" chip at the end of its title bar (drawn by
  the compositor over Ferrix's own apps too: they leave room for it when
  `FERRIX_ONCE` is set). The chip's words come from the option
  `ferrix-decoration/once_label` (the shell sets it, translated).
- Full screen leaves no room around, so the ring is drawn over the window's own
  edge; the same for menus and other windows without a frame that cover a third
  of the screen (a program could draw a desktop or a lock screen of its own there).
- Not offered to a program in a once-locker (src/capture/gate.cpp): layer-shell
  (panels and overlays, which have no frame) and keeping the desktop's shortcuts.
- A click on the chip: the Wayfire IPC event
  `{"event":"ferrix-once","kind":"chip","once":ID,"output":NAME,"x":…,"y":…,"width":…,"height":…}`
  (the chip, in the output's own points) to clients that called `ferrix-desktop/watch`.
- `ferrix-desktop/once_copy_out` (bool, default false; the shell sets it from
  `clipboard`): whether a once-window may set the clipboard, the middle-click
  selection or drag something out.

## Environment inside

`FERRIX_ONCE=<id>`; HOME is the same path with nothing in it but the copy of the
file; no session bus. Ferrix's sealed apps still start behind ferrix-seal's own
walls inside these.

Logging out, restarting and shutting down throw everything open away first
(`throw all`), then ask the other apps to close.
