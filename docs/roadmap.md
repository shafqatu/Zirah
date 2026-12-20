# Ferrix feature roadmap (to-do)

What Ferrix still needs to feel complete, in the order we plan to do it. Each feature is designed on the canvas
first and built after the go (see docs/design.md for everything already built). Last updated 19 December 2026.

Status: **designing** = on the canvas now · **to design** = not started · **later** = after the ones above.

## 1. Must-haves (designed 4 Dec; being built)

| Feature | What it is | Status |
|---|---|---|
| Firmware updates | BIOS, SSD, dock and other device firmware through fwupd/LVFS, in Updates & Recovery; admin password; restart into the update with a power warning; nothing reported unless asked; the disk key's one-restart firmware pass | built 4 Dec |
| Disk health | SMART/NVMe health of every disk; a warning before one fails, with "Back up now" (Ferrix Backup); health shown in Hardware, Disk Usage and Files | built 4 Dec |
| Calendar | Day, week, month and agenda; reminders as notifications; invitations in Mail with Accept/Decline; today's events in the top-bar calendar; Google, Outlook, CalDAV and local calendars | built 4 Dec (Google/Microsoft wait for the sign-in registrations) |
| Contacts | Address book shared by Mail, Nearby Share and others; Google, Outlook, CardDAV and local; vCard import and export | built 4 Dec (Google/Microsoft wait for the sign-in registrations) |
| Clipboard history | Super+V: recent copies, pinning, clear; never keeps passwords | built 4 Dec (QEMU-tested) |
| Emoji picker | Super+.: search, recent, skin tones, symbols, into any app | built 4 Dec (QEMU-tested) |
| Chinese, Japanese, Korean typing | Fcitx5 input methods with a Ferrix-drawn candidate window; set up in Language & Region | built 4 Dec (Pinyin, Hangul in the image; Mozc and CJK fonts as add-ons) |
| Urdu and Pashto (Pakistan) | The whole OS in Urdu or Pashto, read from the right: windows turn round, Nastaliq for Urdu and Naskh for Pashto, 123 or ۱۲۳, an Islamic date beside the clock, Pakistani keyboards, Pashto with Pakistan's day and month names. Four stages; an app not translated yet stays wholly in English. The user checks every word on the word-check page | stages 1–2 built 13 Dec (reading and typing; the desktop, Files, Welcome, sign-in and lock screen in both languages); image test pending; stage 3 Control Panel + Help, stage 4 the other apps |
| Accessibility gaps | A screen reader (the Orca/GTK trade-off to decide), an on-screen keyboard, sticky and slow keys, captions and visual alerts | built 4 Dec (Orca drawn by Ferrix as an add-on, live captions on whisper.cpp; QEMU-tested) |
| Search everything | One box for files (by name and content), apps, settings and calculations; a local index that never leaves the computer | built (4 Dec; QEMU-tested arm64) |
| Mac keyboards and Magic Trackpad | Apple's Magic Keyboard and Magic Trackpad on PCs: ⌘ works as on a Mac (⌘C copies, ⌘Space search, ⌘Tab, ⌃⌘ + key for Super shortcuts), the top row's keys (F1–F12 first optional), the moon key as Do Not Disturb, three/four-finger gestures and three-finger drag on any touchpad | built 8 Dec (QEMU-tested with pretend Apple devices; no real hardware yet) |

## 2. Strongly expected (to design next)

| Feature | What it is | Status |
|---|---|---|
| Fingerprint login | Log in, unlock and answer admin questions with a fingerprint (fprintd), Ferrix-drawn enrolment (user asked 4 Dec) | built 4 Dec |
| Security keys (FIDO2) | A YubiKey or similar for login, admin passwords and unlocking the disk (systemd-cryptenroll --fido2-device) | to design |
| Cloud drives in Files | OneDrive, Google Drive, Dropbox, Nextcloud and WebDAV folders in Files' sidebar, with offline files (user asked 4 Dec); iCloud Drive as experimental; rclone 1.76 built by Ferrix (src/clouds, scripts/build-rclone.sh) | built 4 Dec (Google, Microsoft, Dropbox await Ferrix's registrations) |
| Camera | Webcam photos and video, QR-code reading, mirror; Ferrix's camera light shows it (user asked 6 Dec) | built 6 Dec, QEMU-tested 8 Dec with the vivid test camera (Ferrix Camera, src/camera; two doors, Strict blocks direct opens); real webcams untested |
| Phone link | iPhone and Android: notifications and messages on the computer (Android: KDE Connect protocol, texts read and reply; iPhone: Bluetooth notifications and messages like Phone Link), ring a lost phone, clipboard, battery (user asked 4 Dec) | built 4 Dec (Ferrix Phone, src/phone; Android tested against a pretend phone, iPhone by unit tests; real phones untested) |
| Clocks | Alarms (that wake the computer if it can), timers, stopwatch, world clocks (user asked 6 Dec) | built 6–7 Dec (Ferrix Clocks, src/clocks) |
| Weather | Today and the week ahead, in the top bar's calendar panel and an app; a privacy-friendly source, no account (user asked 6 Dec) | built 6–7 Dec (Ferrix Weather, src/weather: MET Norway direct, MeteoAlarm + NWS warnings, GeoNames places list; sealed fetcher named "Weather" by the firewall); QEMU-tested 8 Dec (arm64) |
| Help | An offline "How do I…" guide, searchable, linked from Control Panel pages and Ask Professor | built and QEMU-tested (arm64) 12 Dec (`src/help`, 121 pages, "Show me on my screen", F1 in every app, a question mark on each Control Panel page; design approved 12 Dec); English only so far |
| Warnings and the helper | App stopped, app frozen, battery low (turns off properly at 2%), disk almost full; the professor, Ask Professor (user asked 12 Dec) | built and QEMU-tested 12 Dec (arm64) |
| Battery life | On battery a laptop saves by itself: its own power mode, Power saver at 20%, a darker and slower screen, no blur, backups and app updates wait; the NVIDIA card switches off; fewer wake-ups (user asked 18 Dec) | built 18 Dec (Control Panel › Power & Battery › On battery), QEMU-tested (arm64) with a made-up battery; watts, brightness and the NVIDIA part need a real laptop |
| Older versions of a file | Every save keeps what was there before, for 30 days; Files shows them side by side and puts them back; Control Panel › Backup (user asked 12 Dec) | built 12 Dec (`src/versions`, Files), QEMU-tested (arm64); x86-64 and real apps in boxes, Flatpak and Wine untested |
| Friendliness, next | A tour for new people, the guide in Files; a sheet of shortcuts while Super is held (in this order, 12 Dec) | tour and Files guide: built 12 Dec; shortcut sheet: built 12 Dec (hold Super for a second, a drawn keyboard), QEMU-tested 13 Dec (arm64); real keyboards and two screens untested |
| Guest session | A visitor uses the computer without seeing anyone's files; wiped at log-out | to design |
| Family controls | Screen time, app and website limits for a child's account, run by the administrator | to design |
| Documents | Office files (Word, Excel, PowerPoint, OpenDocument): which suite (LibreOffice, ONLYOFFICE, …), how it looks next to Ferrix's own apps, previews and search (user asked 6 Dec: "like office") | built (Ferrix Office: LibreOffice 26.8 as a signed add-on, sealed; designed 6 Dec, built 6–8 Dec) |
| Ferrix AI in Ferrix Office | A "Ferrix AI" panel inside LibreOffice that writes into the document (Writer drafts and rewrites, "Ask about this document", Calc formulas from words, Impress outlines to slides), through a C++ extension in the signed office add-on and one socket to a small helper outside LibreOffice's walls (user asked 8 Dec: "so it can write directly for me"; canvas v182; all eight recommendations taken 8 Dec) | built (8 Dec by bd-oai: extension in the office add-on, ferrix-office-ai, aid's office switch; QEMU-tested on sealed arm64 0.22.5 with Granite 350M) |
| Ferrix Reader | Ferrix PDF renamed: one app for PDF, Markdown and EPUB (user asked 4 Dec): the rename with ferrix-migrate, books in the sealed MuPDF reader (ferrix-reader-book), the library, the reading view with highlights and notes, PDF night colours | built (4 Dec) |
| Hardware in boxes (USB, JTAG, serial) | Debug probes, JTAG cables, programmers, logic analysers and USB serial ports work in Lockers boxes, also plugged in later; one switch per box and a computer-wide gate; the Electronics starter box (FPGA, MCU and circuit tools); licences tied to this computer (user asked 8 Dec) | built 8 Dec, QEMU-tested (arm64) |
| Disks (disk manager) | Disk Usage becomes Disks: a Parts tab draws every disk to scale; make Windows smaller, make a place for files in empty space (encrypted, opened with Your files), grow Your files, set up a new disk, erase a drive; Repair › Make Your files smaller from the stick; one change at a time, each previewed first (user asked 13 Dec) | built 13 Dec, tested on loop devices and in QEMU (arm64, a made-up Windows, another Ferrix, a USB drive); fdisk and ntfs-3g in every image; real disks, a real Windows and x86-64 untested |
| Lockers backup | Copies of boxes, containers, projects and VMs (running ones too) in Ferrix Backup, nightly through a "Back up lockers" job in Ferrix Jobs, put back beside the old one or in its place (user asked 13 Dec) | built and QEMU-tested 13 Dec (arm64); a VM with a real system and x86-64 untested |
| Commands from your boxes | Type `gcc` in Ferrix Terminal and the box that has it answers, in the folder you're in. Two boxes have it: Ferrix asks once and remembers. A box can be picked for a folder, or for one command with `box fedora gcc …`; a box sees only that project folder, only while the command runs (user asked 18 Dec) | **built 18 Dec** as drawn (canvas row "Commands from your boxes": BoxCommands, BoxCommandsLockers), arm64 QEMU-tested with real Ubuntu and Fedora boxes, 34 languages; not yet tried on x86-64, a sealed image or the Acer |

## 3. Nice to have (later)

| Feature | What it is | Status |
|---|---|---|
| Gaming | Steam and other games from Ferrix Store, game controllers, a game mode (performance profile, Do Not Disturb, no idle lock) | later |
| Offline maps | Maps from OpenStreetMap kept on the computer, search and directions without an online service | later |
| Desktop widgets | Small live cards (calendar, weather, clocks, notes, system meters) on the desktop or a side panel | later |
| Ferrix on M1–M3 Macs | Run Ferrix natively on Apple Silicon Macs (M1, M2, M3) using Asahi Linux's kernel and drivers: install from macOS (Macs can't start Linux from a USB stick), Asahi's boot chain (m1n1, U-Boot), and a new design for disk unlocking and verified start, since these Macs have no TPM or UEFI Secure Boot. M3 depends on Asahi's GPU driver; M4/M5 only as a VM until Asahi supports them (user asked 6 Dec) | later |

## 4. To make Ferrix stand out (picked 18 Dec)

The lockers are Ferrix's own idea (any app, walled off, on a sealed system); most of these make that story bigger.
The user took seven suggestions on 18 Dec, to design one by one in this order; Android apps were dropped the same day (below).

| Feature | What it is | Status |
|---|---|---|
| Open it just this once | Right-click any file (an unknown .exe, an email attachment, an AppImage) and it runs in a throwaway locker; everything it did is gone when it closes | designed 18 Dec (canvas row "Open it just this once": OnceOpen, OnceKinds), all 5 picks taken as drawn (user, 18 Dec); **built 18 Dec** (src/once; docs/design.md "Open it just this once"), tested on the arm64 test machine in all six looks; not yet in an image or on x86-64 |
| A diary for every locker, with rewind | Each app's page says in plain words which files it opened, which sites it reached, when it used the camera or microphone and when it asked for admin rights. "Put it back to yesterday" rolls the whole locker back. Built from what's already kept: Network Monitor's 30 days, Privacy, older file versions, Lockers backup | designed 18 Dec (canvas row "A diary for every locker, with rewind": LockerDiary, LockerRewind), all 5 picks taken as drawn (user, 18 Dec); **built 18 Dec** (src/diary; docs/design.md "The locker diary and its ways back"), tested on the arm64 test machine in all six looks; Windows apps that stop by themselves are counted too (user, 18 Dec); not yet in an image or on x86-64 |
| Search by meaning | "The hotel booking from March" or "photos of the beach": files and photos found by what's in them, with a model on the computer; the index never leaves it | designed 18 Dec (canvas row "Search by meaning": SearchMeaning, SearchMeaningAround; model EmbeddingGemma 2, Apache 2.0, not run yet), all 5 picks taken as drawn (user, 18 Dec); **built 18 Dec** (src/meaning; docs/design.md "Search by meaning"), tested on the arm64 test machine: good in English and German, less sure in Urdu, not yet in Pashto; not yet in an image or on x86-64 |
| The professor's weekly report | A short Monday note: which apps went online and where, what was blocked, camera and microphone use, updates taken. From data Ferrix keeps already | designed 18 Dec (canvas row "The professor's weekly report": WeeklyReport, WeeklyReportAround), all 5 picks taken as drawn (user, 18 Dec); **built 18 Dec** (src/report; docs/design.md "The professor's weekly report"), tested on the arm64 test machine in all six looks; not yet in an image or on x86-64 |
| Travel mode | Before a trip, chosen folders and passwords leave the computer, sealed, and come back with your password when you're home | designed 18 Dec (canvas row "Travel mode": TravelMode, TravelHome), all 5 picks taken as drawn (user, 18 Dec); **built 18 Dec** (src/travel; docs/design.md "Travel mode"), six trips on the arm64 test machine came back byte for byte; not yet in an image, on x86-64 or on a real SSD |
| Get help from a friend | A one-time code to let someone see (and, if allowed, control) the screen for a while; built on Ferrix's remote desktop (moved up from Nice to have, 18 Dec) | designed 18 Dec (canvas row "Get help from a friend": HelpGet, HelpGive), all 5 picks taken as drawn (user, 18 Dec); help between two homes on from the start through Magic Wormhole's public server (user, 18 Dec; its keepers said yes on 19 Dec, their issue 775); **built 18 Dec** (src/friend; docs/design.md "Get help from a friend"), whole visits on the arm64 test machine; not yet between two homes, in an image or on x86-64 |
| Check for viruses | A virus check when you ask for one, never in the background: right-click a file, a folder or a USB stick, and inside the "Open it just this once" question. ClamAV as an optional add-on, sealed off without the internet; a known virus is locked away for 30 days, and Ferrix never calls a file "safe" (user asked 18 Dec) | designed 18 Dec (canvas row "Check for viruses": VirusCheck, VirusAround), all 5 picks taken as drawn (user, 18 Dec); **built 18 Dec** (src/viruscheck; docs/design.md "Check for viruses"), tested on the arm64 test machine in all six looks; not yet in an image, on x86-64, or fetched from a release |

## Other open items (not features)

- **Before a release:**
  - publish: GitHub releases of the public `shafqatu/Ferrix` (updates per architecture and channel; stick images and USB Maker in `v<version>`, decided 16 Dec 2026);
  - the first public release is a beta, 0.9.0 "Ferrix 0.9 Beta" on the beta channel (scripts/release.conf, decided 16 Dec 2026); the first finished one, 1.0.0, drops the label and moves those computers to Stable;
  - register Mail (and Calendar) with Google and Microsoft for sign-in;
  - legal checks (GPL-3.0-or-later chosen 16 Dec 2026, `LICENSE`, `CREDITS.md`, `TRADEMARKS.md`; the sources of the packages Ferrix builds itself are linked from `SOURCES.md`, links only, no copies of its own (decided 16 Dec 2026); still: NVIDIA's terms, the macOS-like design);
  - release notes (0.9.0's drafted in `docs/release-notes/v0.9.0.md`, 16 Dec 2026; `scripts/publish.sh` uses the tag's file) and a download page;
  - renew Flathub's signing key before 14 June 2027.
- **Being finished:**
  - sealing Video, Audio and Recorder (needs the D-Bus filter decision);
  - Rosenpass for x86-64;
  - Tailscale exit nodes and MagicDNS on a real tailnet.
- **For 0.9.4** (user, 19 Dec 2026):
  - done, to be checked on the Acer: the Wi-Fi tile keeps its switch when Wi-Fi is off; icons have smooth edges on a
    graphics card; on a screen that isn't at 100% the desktop and open windows draw at its real size instead of being
    stretched to it; Paint shows its whole page on such a screen; the healing brush in Pictures has no spokes;
  - done too (the three small fixes, 19 Dec): windows that no longer fit after a size change are brought back onto the
    screen, and back to their old size and place when there's room (src/desktop-plugin); Task Manager says "Ferrix
    hardware notices", not org.ferrix.HealthNotices; password cards say what will happen and which app asks, with
    polkit's own names behind Details (src/shell/askwords.*, in all languages);
  - done too (six GUI changes, 19 Dec, "do all the other list"): Quick settings' tiles are split, the round sign switches
    and the name opens a page behind the tile (networks, Bluetooth devices, VPNs, the hotspot's code); no tile for what
    this computer hasn't got and no empty area; the smallest text is larger and panels behind text less see-through;
    bigger window buttons with room around them (src/ui and src/decoration); "Check 2" is orange only for a real fault
    and the date and week are paler; every app moves at the same few speeds (Theme.durFast, dur, durSlow, durBreath,
    durRun); Frosted Night's links are light enough to read (Theme.accentInk);
  - Wi-Fi, found beside it: the tile says Wired while the hotspot is on; an aeroplane key makes the switch do nothing
    without a word; two Wi-Fi cards get mixed up; a Wi-Fi code read by the camera while Wi-Fi is off goes nowhere;
  - done too (one Help app, 19 Dec): "Help between friends" has a first page with two doors, "Get help from a friend" and
    "Help a friend", one icon and one place in the dock (src/friend; two programs underneath, for safety). The start menu
    finds an app by what else people call it (its Keywords), such as "help a friend" or "anydesk";
  - done too (Urdu, Pashto and Arabic, 19 Dec), wrong in 0.9.3 as well: the world clocks' hands ran backwards and so showed
    the wrong time, wind arrows pointed the wrong way, the drawn keyboards and the calculator's keys stood in reverse, the
    dock's and the screens' places were swapped, the players' buttons and time ran from the right, and some cards weren't
    turned at all (src/language/turner.cpp took a card made inside another file for a picture). What must never be turned
    says `property bool upright: true`. The window's menu, its snap layouts, the start menu's "No matches" and the login
    screen's Restart, Shut down, Larger text and High contrast were English in every language; now they aren't;
  - draw an app for notes, tasks and issues on plain `.md` files (drawing only, building needs its own go);
  - polish the whole look so it feels premium, drawings first: icons on whole pixels, fewer text sizes, spacings,
    corner sizes and colours, smooth small pictures;
  - weighed, not decided: a chat and call app for people you know, a paid workspace for teams.
- **For 0.9.5** (user, 20 Dec 2026):
  - built on branch box-uninstall-0.9.5: an app from a Linux box is uninstalled in its box too when it's uninstalled from
    Applications, with the box's own package manager (src/lockers/boxremove.cpp, src/shell/uninstall.cpp).
  - joined there: Control Panel › Software lists the apps of the person's own Linux boxes, with Remove
    (src/controlpanel/software.cpp).
  - Files asks when something is there already (replace, keep both, skip; for many at once or each on its own), queues
    further copies, and no longer takes the original away when a file is dragged to another disk or a server
    (src/files/ReplaceDialog.qml, jobs.cpp).
  - Files: Side by side (F3): two whole folders, here and on a server, with what's new marked, copying either way,
    and the window no longer stands still while it copies to a slow server (src/files/SideBySide.qml).
  - Any VPN: a company's (Cisco, Palo Alto, Fortinet, F5, Ivanti) with its sign-in page in the person's own browser, IKEv2,
    L2TP, SSTP, profiles made for phones, and providers' files with their places on a map; a VPN can come up by itself
    after a restart (src/securityd/vpnrun, docs/design.md "Any VPN").
  - Add-ons (Tailscale and the others) download right after a restart too, before Ferrix has looked for updates.
  - Back on every page of Lockers, Find in a box lists everything its Linux has (with a
    search in the results), and an app switched onto the dock from Lockers is there at once.
- **Later: help between friends from any browser.** Put off (user, 19 Dec 2026: "i don't want to add it now"), so it isn't in
  0.9.4. Built, tested here and switched off: Ferrix shows no link (`kPage` in src/friend/settings.h is empty) and the website
  leaves the page out (`--help-page`). Both computers need Ferrix, and they meet at Magic Wormhole's public server as in 0.9.3.
  - There: the page (`website/help.html`, `website/help/`) in 35 languages, with a link that has the code in it, and a meeting
    point of our own with a certificate (`src/friend/meeting/`), without which a page with a lock can't find anybody.
  - To switch it on: a Cloudflare account and its address (`src/friend/meeting/README.md`, "On Cloudflare"); then `kMeeting`,
    `kPage` (src/friend/settings.h) and `MEETING` (website/help/where.js) together, the site with `--help-page`, the release
    notes (both sides need that version), and one real visit between two homes with a phone or a Windows PC on the other side.
  - A domain name of our own for the meeting point, so that it can move later without a new Ferrix (a tip from Magic
    Wormhole's keepers, 19 Dec 2026). The address Cloudflare gives is good enough to begin with.
- **Later (typing):** Rime with luna-pinyin as an add-on (its schemas are 75 MB installed); the lock screen's and the
  login screen's own on-screen keyboards.
- **Needs real hardware:** a real PC install with Secure Boot and the security chip, NVIDIA, printers, Windows 11 in a VM
  at full speed, passkeys on real sites, phones, a TV for Cast, the AI on a real graphics card.
- **Known bugs:**
  - a first start that once dropped to emergency mode;
  - in Mono the font Pixelify Sans draws a 2 almost like an 8 (the clock, dates); the help code uses another font there;
  - blank app icons in Mono and Unix Classic without a graphics card;
  - Ferrix Store's list cards show only the app's own size.
- **Waiting on others:** passkeys from a phone (Firefox on Linux), LocalSend v3, kernel 7.x with AppArmor 5 (look again
  with Debian 14).
- **Parked:** the Stocks app, the Whiteboard's AI tools, an EDA compatibility pack.
- **Not wanted (user):** cloud AI models.
- **Dropped (user, 4 Dec):** moving in from Windows or macOS ("Ferrix Move").
- **Dropped (user, 18 Dec):** web search for the AI. Ferrix's AI never goes online: no cloud models and no searching the web.
- **Dropped (user, 18 Dec):** Android apps in a locker. Designed that day (canvas row "Android apps in a locker", kept for reference), then left out fully: most popular Android apps need Google's services, which Ferrix can't include, and apps made only for phone chips can't run on Intel or AMD PCs.
