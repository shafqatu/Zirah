# Travel mode: what the parts agree on

Designed on the canvas (TravelMode, TravelHome) and taken as drawn (18 Dec
2026). What a trip doesn't need is sealed, waits at home and leaves this
computer; unpacking puts it back. People see "Travel", "Pack for a trip",
"stays home", "the trip password". It can lose files, so these five rules
come before everything else:

1. Nothing is taken off until every packed file has been read back from the
   store (the second drive's too) and compared, byte for byte.
2. Every step is written down before it's acted on, and is safe to run again
   after a power cut at any moment. Before a step is written down, everything
   it says is on the disk (below).
3. Unpacking never writes over a file that's here: you keep both.
4. The store keeps its copy 30 days after coming home, then Zirah asks.
5. The trip password is kept nowhere. Without it nobody opens the store.

## The programs

| Program | What it does |
| --- | --- |
| `/usr/bin/zirah-travel` | the windows: `--pack`, `--unpack`, `--copy` (a trip from another computer), `--fetch` (one file from a computer or a cloud drive); without one, whatever comes next |
| `/usr/libexec/zirah/zirah-travel-engine` | does it, window or not: `org.zirah.Travel` on the session bus (engine/engine.h); `--sign-in` is run by zirah-travel-signin.service |
| `/usr/libexec/zirah/zirah-travel-sweep` | root's part, as zirah-travel-sweep.service: writes over the empty space, the journal, then TRIM. It takes nothing from whoever starts it |

Only zirah-travel, Control Panel and the shell may call the engine (the file's
inode, the mount namespace and the loader's variables are checked, not the
name). The password comes through a pipe, never over the bus.

## What others may read

`src/common/travelstate.h`: `zirah::travel::readState()`, from
`~/.local/state/zirah/travel/state.json`. `gone()` is true while something
isn't here. It holds numbers, dates and places, never a file's or a folder's name.
`driveUuid` and `secondUuid` are the drives it waits on; `leftAt` is the moment
it was sealed.

| Who | What it does while `gone()` |
| --- | --- |
| Zirah Passwords | says how many passwords wait at home |
| Zirah Backup | waits: its password is at home too |
| the top bar | the suitcase, unless it's hidden |

QML gets the same as the singleton `Travel` (client/travelinfo.h; include
sources.cmake).

## Steps

`~/.local/share/zirah/travel/job.json`: `packing` (copying, comparing, second)
→ `leaving` (moving, checking, gone, passwords, traces, removing, tidying) →
`sweeping` → `away` → `arriving` (restoring, checking, placing, passwords,
accounts, tidying) → `home`. Until "gone" is written down, everything can go
back where it was and nothing is lost. From "away" on the job names nothing.

**What a step says is on the disk before job.json says it.** A power cut leaves
what the disk has, not what memory had. `Trip::step()` waits for the home
folder's disk and for the disks of `Helpers::places()` (syncfs), and an error
there means the step didn't happen: the job stays where it was and is done
again. So:
- files are compared only as the disk gives them back (`readFromTheDisk`):
  flushed, let go from memory, then read. The drive's when packing, this
  computer's when unpacking;
- whoever removes one of two copies between two steps calls `syncFile()` on the
  one that stays first;
- a service that keeps something for a trip outside the home folder has its
  place in `Helpers::places()`. It needn't sync, but it must have written
  before it answers.

The store is a restic one in `Zirah Travel/<id>`, with two snapshots: the list
of files with their SHA-256, and the files. Any computer with Zirah opens it.
Both drives hold the same, so either one is enough. If only one was in and some
of it was damaged, Unpack may be called once more at home with the other one:
it adds what's missing and leaves alone what's the same.

## Traces

Cleared, and put back at home: older versions (`org.zirah.Versions1`
ListFolder, PutBack, ForgetFolder), the diary (`org.zirah.Diary1` TakeOut,
Forget, PutBack; a packed locker's ways back with `zirah-diary forget-ways`),
recent files, signed-in sites, Backup's password. Cleared, and made again by
itself: search (`org.zirah.Search.Forget`), small pictures. Gone for good: the
clipboard's history (its pins come back with the passwords: the shell's
`ReadPins`). **A new place that keeps names or copies of people's files
needs a line in engine/helpers.cpp (clear) or core/tracestext.cpp.**

The ways back are forgotten by `zirah-diary` in a unit of its own (`systemd-run
--user`): inside the engine's walls podman gets no user namespace, and a box's
copies would stay. The engine then looks for itself whether one is left.

Nothing is forgotten that wasn't packed: a service that can't answer isn't one
with nothing to give (engine/olderversions.cpp, `insist`). "Nobody answers on
the bus" counts as "this Zirah hasn't got it" only when its program is missing
too: a stopped or masked service still has its files. Older versions that
can't be read stop the packing; diary lines that can't be read stay where they
are. What couldn't be forgotten is in `live.notCleared` ("versions,diary,search")
and said on the pass; what isn't back at home is in the report
(`versionsMissing`, `settingsDamaged`, `passwordsDamaged`, `damaged`).

## While the empty space is written over

The sweep fills the disk but for about a gigabyte, for as long as that takes:
minutes to hours. **Whoever throws something away for room, or warns that the
disk is full, must ask `zirah::travel::sweeping()` first**
(src/common/travelsweep.h). zirah-versiond (older versions), the diary's
`makeRoom()` (ways back) and the desktop's warning do.

## The stricter locks

`org.zirah.Security1`: `Travel() → s`, `SetTravel(b away)`,
`SetTravelLock(s lock, b on)`; Status has `"travel"`. They lie over what's set
in Security Center and change nothing there (locks/locks.h), so at home
everything is as it was. usb, finger, idle, vpn and hidden are zirah-securityd's,
with shell/travelguard.cpp for the lid, Nearby Share and Bluetooth. The PIN is
the disk's own (zirah-disk-helper set-pin). Loosening one while away asks for
the person's password.

## What it can't promise

- An SSD keeps spare blocks that no program reaches. The Sealing step says so.
- The last few megabytes of empty space (8 MB kept free so the system never
  runs out, 16 MB ext4 never gives out, the tiniest holes) can't be written
  over. TRIM reaches them, where the disk has it. The Sealing step says so.
- Old system logs can name files that were opened before Zirah stopped
  writing those names down (dbus.service.d/50-zirah-names.conf,
  common/opener.cpp, shell/apps.cpp).
- Files with another name outside the packed folders (hard links) stay readable
  there: they're counted as "elsewhere".
- Rules about searches differ from country to country. This isn't legal advice.

## Tests

`make tests APP=travel`, and `APP=travel-kills`: kill -9 at every step, and a
disk that fails at each place where it's waited for, some minutes. The trips
need restic; without it they're skipped, and the log says which weren't tested.
After a kill what was written is still in memory, so the power cut has a test
of its own: `sudo python3 src/travel/tests/power-cut.py` in the build machine
(about a minute; `--only placing` for some of it) runs trips on ext4 in files,
shuts the file systems down at 54 points and mounts them again. Run it after
every change to core/trip.cpp, core/files.cpp or core/erase.cpp.
`ZIRAH_TRAVEL_SAMPLE=pack|keys|where|sealing|ready|away|unpack|home`
shows the windows with made-up things.
