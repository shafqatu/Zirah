# Zirah Doctor: what the parts agree on

Designed on the canvas (DoctorMain, DoctorClean, DoctorAround, DoctorIcon) and
built as drawn, with every pick as recommended (23 Dec 2026). A check-up that
fixes what it can: it looks the computer over, shows only what is worth a look,
each with one plain fix, and changes nothing until the person says so.

Words: "worth a look", "good to know", "do it today", "fine as they are", "can
go safely", "look first", "never touched", "the Doctor's log". Never a score,
"junk" in a title, "boost", "optimise", "threats found" or a count meant to scare.
The professor is drawn as a doctor on every page and is never named.

## The programs

| Program | Runs as | What it does |
| --- | --- | --- |
| `/usr/bin/zirah-doctor` | you | the window (app id `org.zirah.Doctor`), the monthly check-up, a start's time |
| `/usr/libexec/zirah/zirah-doctor-helper` | root, through `pkexec` | the one system change: a start that no longer waits for a network drive |

    zirah-doctor                     the window, on the check-up
    zirah-doctor --page PAGE         on a page: checkup monthly speed startup space copies temps
                                     safety repair health net log
    zirah-doctor --check-up          the window, and a check-up starts
    zirah-doctor --results           the last check-up's results
    zirah-doctor --monthly           no window: the monthly check-up, if it's due (its timer)
    zirah-doctor --record-start      no window: how long this start took (once a boot, its timer)

    zirah-doctor-helper wait-less MOUNTPOINT    nofail (+ a 10 s device timeout) on that /etc/fstab line
    zirah-doctor-helper wait-again MOUNTPOINT   as it was

A second start hands its arguments to the open window
(`org.zirah.Doctor1.Show(as args, s token)` on the session bus).

## The parts

Each part is an engine (`app/area.h`, a `DoctorArea`) with a key, its own page
and its reading and deciding in `core/` (tested: `make tests APP=doctor`):

| Key | Engine | Page | Reads |
| --- | --- | --- | --- |
| speed | SpeedCheck | Speed | /proc (memory, processor, pressure), apps by their systemd scope, heat |
| startup | StartupCheck | Start-up | starts.json, `systemd-analyze blame`, sign-in apps, /etc/fstab |
| space | SpaceCheck | Space | the home disk, Podman's images, removed apps' leftovers, the Trash, old downloads |
| copies | CopyFinder | Space › Exact copies | files under home, by size, then hashes, then byte for byte |
| temps | TempFiles | Space › Temporary files | your own files in /tmp and /var/tmp older than 10 days and not open |
| health | HealthCheck | Disk & battery | /run/zirah/disk-health.json (Disk health), the battery in /sys |
| repair | RepairCheck | Updates & repair | org.zirah.Updates1, the seal, Backup's status, this week's crashes, broken shortcuts |
| safety | SafetyCheck | Safety | each real setting: firewall, USBGuard, AppArmor, encrypted DNS, screen lock, encryption, Secure Boot |
| virus | VirusScan | Safety | Downloads, with Check for viruses, only when it's added (P7) |
| net | NetCheck | Internet & sound | the link, the router, names, the internet, a VPN; sound; printers |

A finding (`core/findings.h`) is `{id, area, tone, title, text, weight,
actions, short?, vis?}`. Actions: `go:PAGE`, `app:ID ARGS…`, `cp:PAGE`, and
`do:KEY:NAME` (the part's `act(NAME)`). A fix a part makes says `fixed(id)`, and
the check-up takes that finding off its list.

## A repair shop's Doctor (Lend it safely)

While the computer is lent with the Repair shop preset (src/lend/CONTRACT.md),
the shop's account sees other pages (`app/shop.h`, QML `Shop`; board
LendDesktop): Check-up, **Hardware** (with "The Doctor’s hardware tests" on),
**Drivers** (with add-ons on), **Firmware** (with firmware on) and the Doctor's
log, and the owner's note at the foot of the sidebar ("From Sam"). The owner
never sees these pages: `Doctor.go()` refuses them for anyone else.

| Page | Engine | Does |
| --- | --- | --- |
| Hardware | Hardware (`app/hardware.h`) | battery from /sys, a keyboard test (KeyTestWindow), memory (`core/memtest.h`: a few hundred MB, what the system gives), the disk's own report (HealthCheck), the screen in plain colours (ScreenTestWindow), speakers and the microphone (pw-play, pw-record) |
| Drivers | ShopDrivers (`app/shopdrivers.h`) | Zirah-signed add-ons that fit (org.zirah.Updates1 `Addons()`); Install is `Lend.installAddon(name)` |
| Firmware | ShopFirmware (`app/shopfirmware.h`) | fwupd's updates for parts that update without a restart; Install through fwupd as the shop's account (fwupd's polkit actions) |

None of them is a check-up part. Every result, add-on and firmware update goes
into the Doctor's log (`shop: true`, nothing to undo) and into the shop's
check-up, which zirah-lendd hands to the owner at take-back:

| File | What |
| --- | --- |
| `~/.local/state/zirah/doctor/repair-checkup.json` (the shop's home) | `{version: 1, lending, shop, updated, tests: {battery, keyboard, memory, disk, screen, sound: {tone, value, text, at, …, before?}}, addons: [{name, title, at}], firmware: [{device, id, from, to, at, ok, error?}]}` (`core/repaircheckup.h`) |

## What it keeps

| File | What |
| --- | --- |
| `~/.local/state/zirah/doctor/checkups.json` | the last 24 check-ups: what each found and what was fine, which were monthly, what was put off (Later) or fixed |
| `~/.local/state/zirah/doctor/starts.json` | how long the last 30 starts took (one a boot) |
| `~/.local/share/zirah/doctor/log.json` | the Doctor's log: everything Doctor changed, with Undo for 30 days |
| `~/.local/share/zirah/doctor/held/ID/N` | what a log entry holds back (renamed there, never copied) |
| `~/.config/zirah/doctor.json` | the monthly check-up's day, hour and "only on mains power" |

The weekly report reads `checkups.json` (src/report/core/gather.cpp,
`Gather::doctor`): a monthly check-up's findings that are still open become one
"Worth a look" (`kind: "doctor"`) that opens `zirah-doctor --results`.

## How things go, and come back

- **gone:** it can be fetched again (an unused container image). It's removed now (P3).
- **trash:** it's yours (a copy of a photo, an old download). It goes into the Trash, as Files does, and Undo puts it back while it's there.
- **held:** it's neither (the settings a removed app left). It's moved into the log, comes back with Undo, and is let go after 30 days. The log says when it lets go.
- Changes that aren't things are entries too:
  - an app no longer starting at sign-in: `undo.kind "startup"`;
  - a start that no longer waits for a drive: `"nofail"`.

Nothing goes before the person has seen it, its size and where it goes (the review sheet).

## Timers

| Unit | When | What |
| --- | --- | --- |
| `zirah-doctor-monthly.timer` | 09, 11, 14, 17:05; off until turned on | `zirah-doctor --monthly`: due? look; else end at once |
| `zirah-doctor-starts.timer` | 3 min after the user manager starts | `zirah-doctor --record-start` |

Nothing else runs in the background.
