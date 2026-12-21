# Check for viruses: what the parts agree on

Designed on the canvas (VirusCheck, VirusAround) and taken as drawn (18 Dec
2026). ClamAV, as an add-on, checks a file, a folder or a stick **when someone
asks**. Nothing watches in the background. The one check that starts by itself
is in the question about a program from the internet ("Open it just this once",
src/once), and only while the add-on is here.

Words: "Check for viruses", "known virus", "the list of known viruses", "locked
away". Never "safe", "clean" or "protected": the most it says is **"No known
virus found"**. No green tick.

## The programs

| Program | Runs as | What it does |
| --- | --- | --- |
| `/usr/bin/zirah-viruscheck` | you | the windows (app id `org.zirah.VirusCheck`); it walks your folders and opens your files |
| `/usr/libexec/zirah/zirah-virus-engine` | a throwaway user | compares with the list. From the **add-on** (it is linked with ClamAV's library) |
| `/usr/libexec/zirah/freshclam` | `zirah-viruslist` | fetches the list. From the **add-on** (Debian's own program) |
| `/usr/libexec/zirah/zirah-virusd` | root, no rights | starts the fetch, keeps what's locked away (`org.zirah.Viruses`, system bus) |

    zirah-viruscheck PATH…          check these (one check, one window)
    zirah-viruscheck                what should I check?
    zirah-viruscheck --how          "How the virus check works"

The window is `org.zirah.VirusCheck` on your own bus too: `Show(PATH, TOKEN)`
brings the window with that check to the front, so the same thing isn't checked twice.

`src/common/viruscheck.{h,cpp}` is the part of it that other programs build in
(the Installer, Control Panel): settings, the service's client, and `Checker`,
which walks, opens and hands over files on a thread of its own.

## The engine, and its walls

systemd starts one per connection: `zirah-virus-engine.socket`
(`/run/zirah-virus-engine.sock`, SOCK_SEQPACKET, two at a time for each person)
→ `zirah-virus-engine@.service`. A virus checker opens hostile files and has had
holes of its own, so it's treated as already taken over: no network, no home
folders, `/var` empty but for the list (read only), no rights, a user that exists
only while it runs, 2 GB at most, AppArmor profile `zirah.virus-engine`. It
can't open anything of yours: **it's handed files that are already open, to read
only**, and answers with a word for each. Its memory goes back when it ends.

One packet is one message, 4 KB at most: a verb, then words divided by spaces; a
name or a password comes after a line break. It carries a version because the
add-on can be older or newer than the rest of Zirah.

    to it    file ID              with the file, open to read only
             unlock ID\nPASSWORD  the same, for an archive with a password
    from it  hello 1 ClamAV/1.4.6
             loading 0…1000       reading the list (about 5 s)
             ready SIGNATURES LISTED WORKERS   known viruses; the list's time; files it takes at once
             inside ID N          N files seen inside it so far
             done ID WORD BYTES\nNAME
             failed WHY           list (none, or it can't be read), memory

WORD: `clean` (nothing known in it), `known` (NAME on the list), `locked` (a
password), `password` (that wasn't it), `big` (more than it looks into: 2 GB for
one file, 4 GB unpacked, 10 minutes), `damaged` (it can't be read to the end),
`cant` (locked in a way it can't open even with the password).

It ends when the connection does. If it dies at a file, that file counts as one
it couldn't look into, and the check goes on with a new engine. A file that
vanished after it was counted is taken out of the count; one you asked for by
itself counts as one that couldn't be looked into.

NAME comes from the list and goes to the window as plain text, cut at 120
characters. File names never go to the engine.

## The list

`zirah-virus-list.service` runs Debian's `freshclam` as `zirah-viruslist`,
with the network and without anything of yours, into `/var/lib/zirah-viruslist`
(readable by all). It comes **straight from ClamAV's servers** (database.clamav.net:
their terms allow only their own programs to fetch it), signed by ClamAV, which
freshclam and the engine both check. The app firewall knows it as "Check for
viruses" and lets it reach that server only (040/060-zirah-viruses-*.json).

It's fetched just before a check when the one here is more than a day old, and
with "Fetch now"; never on a timer. If that doesn't work, the check goes on with
the list that's here and says how old it is. Nobody waits long for a newer list
while an older one is here: 20 seconds without progress in the window, 15 seconds
in the Installer. `freshclam.conf` must not name a log file: behind its walls
freshclam can't lock one, and then fetches nothing. ClamAV's server sees the internet
address and which list this computer has; freshclam's random number for this
computer is thrown away after each fetch.

## The service: org.zirah.Viruses, /org/zirah/Viruses, org.zirah.Viruses1

Started by D-Bus, gone after a minute with nothing to do. No network, no home
folders; what it's handed comes as open files. Every call answers for the person
who asks only.

    Info() → s                 {"engine":bool, "version":"1.4.6", "list":{"have":bool,"time":SECS,"fetched":SECS,
                                "known":3628218,"bytes":N}, "fetching":bool, "fraction":0…1 or -1, "error":"", "away":N, "disk":BYTES}
    FetchList(force b) → s     "started", "fresh" (fetched within a day), "busy", or "wait" (Fetch now: ten minutes apart)
    StopFetch()
    LockAway(h, s) → s         the file open to read, {"name","place","virus","marks"} → its id. Sealed with a key of
                               its own; 2 GB at most, 8 GB for each person
    Away() → s                 [{"id","name","place","virus","when":SECS,"days":LEFT,"bytes":N,"mode","marks"}]
    PutBack(s) → h             asks for your password (org.zirah.viruses.put-back); the file again, open to
                               read; from now on this one file (its SHA-256) is let through for you
    DeleteNow(s)
    LetThrough(s) → b          whether this SHA-256 was put back by this person
    RemoveList()               the list goes too; only once the add-on is gone (which an administrator allowed)
    signal Changed()

`LockAway` copies; the caller then removes its own file, after checking that the
name still means the file it had open. `PutBack` is followed by `DeleteNow` once
the file is written where it was. `/var/lib/zirah-viruses` is root's alone.
`zirah-viruses-tidy.timer` deletes what is older than 30 days, and stops by
itself when nothing is locked away.

## Your settings and the last checks

`~/.config/zirah/viruscheck.json`

    programs    true     check a program from the internet when you open it
    sticks      false    offer it when a stick is plugged in (the shell's notification)

`~/.local/share/zirah/viruscheck/checks.json`: newest first, 40 at most, for 90 days:
`{what:"file|folder|drive|program", name, path, when, files, bytes, seconds, known:N, away:N, skipped:N, through:N, stopped:bool}`
(`through`: on the list, but put back by you before, so let through)

## Where it shows

Files (right-click, a drive in the sidebar too), the Installer's question,
Control Panel › Security Center › Viruses (`security/viruses`,
`security/viruses/away`; its pictures are the window's own files), the shell's notification for a stick, Zirah Help, search.

## The add-on: mkosi/addons/viruscheck

Debian's `libclamav12`, the engine built from `engine/` against it, and
Debian's `freshclam`, and `/usr/share/zirah/viruscheck/version` (ClamAV's
version, which `Info()` gives). Everything that gives walls (the units, the
AppArmor profiles, the users, the firewall's rules) is in the image, not in the
add-on. 5 MB to download, 12 MB on the disk (arm64); the list is another 113 MB.
When Debian has a newer ClamAV, build.sh stops until DRIVER_VERSION (addon.conf)
and Driver (its catalog entry) say so too.

## Trying it without the add-on (tests)

`ZIRAH_VIRUS_SOCKET=PATH` and `ZIRAH_VIRUS_SAMPLE=first|get|checking|none|found|several|how|pick|memory`
(pictures of the windows with made-up names; Control Panel takes it too, "no" for
without the checker; the Installer has `ZIRAH_INSTALLER_SAMPLE` with `--show virus|away`) work only in programs run by hand.
`tests/pretend-engine.py` speaks the protocol.
