# Windows apps on Zirah: how the pieces fit (contract, 11 Dec 2026)

People see **Windows apps**, never "Wine". Wine is named only in the open-source
licences (/usr/share/licenses/zirah-windows-runtime). User decisions are in
docs/design.md, "Windows apps".

## Runtime (package zirah-windows-runtime, mkosi/wine, scripts/build-wine.sh)

- `/usr/lib/zirah/windows/bin/{wine,wineserver,wine-preloader*}`, `lib/wine/<arch>-{unix,windows}/`,
  `share/wine/{mono,gecko}/` (shared installs), x86-64 only: `share/dxvk/{x64,x32}/*.dll`.
- Nothing on PATH. Only `zirah-windows` (package zirah, src/windows) starts it.
- Wine 11.16 on both arches; arm64 = Hangover, with FEX for x86_64 and for 32-bit
  programs (`HODLL=libwow64fex.dll`; its own choice for 32-bit, Box64, hangs on a memory fault).
- Zirah patch 0001: windows whose process has `ZIRAH_WINDOWS_APP=<id>` get the
  Wayland app id `zirah.windows.<id>.<exe name, lower case>` (e.g.
  `zirah.windows.notepad-plus-plus-3f9a.notepad++.exe`); ordinary captioned
  windows get Zirah's frame (xdg-decoration), `ZIRAH_WINDOWS_FRAME=0` turns that off.

## Per-account data: `~/.local/share/zirah/windows/` (WIN)

- `bases/<runtime version>/`: the account's own empty Windows drive (a Wine prefix) for
  that runtime, made once by `zirah-windows prepare` (also on first need), then only
  read: every app's C: drive is an overlay with it underneath. An app keeps the base
  it was made on (`app.json` "base"); after a runtime update its drive is brought up to
  date in its own layer ("runtime"). `.zirah-base.json` = {"runtime", "made", "arch"}.
  On x86-64 the version ends in `+2`: the drives made before Zirah 0.9.3 miss their 32-bit
  half (the walls stopped what makes it), so they are made again, once.
- `apps/<id>/`: one per app. `app.json` (below), `upper/` + `work/` (the app's own
  changes: its program files, settings, registry), `icons/<n>.png` (256 px where the
  program has it). `<id>` = `[a-z0-9-]{1,40}`, a slug of the name + 4 hex.
- `apps/<id>/own/<Folder>`: the app's private Documents, Music… for the visible folders it
  may not see (it saves there instead).
- `once/`: scratch drives for Open once, deleted when the program ends.
- `parts/<key>/`: parts of Windows fetched from Microsoft (below, "Parts from Microsoft"):
  the library (`msvbvm60.dll`) and `part.json` = {"key", "dll", "version", "sha256", "from",
  "got", "terms": "accepted"}; `.getting` only while Microsoft's file is coming; `parts/.lock`.
- The runtime's version: `/usr/lib/zirah/windows/VERSION`.

app.json:
```json
{"id": "notepad-plus-plus-3f9a", "name": "Notepad++", "publisher": "Notepad++ Team",
 "version": "8.7.1", "kind": "installed" | "kept",
 "made": "2026-12-11T12:00:00Z", "arch": "x86_64" | "i386" | "arm64",
 "source": {"file": "npp.8.7.1.Installer.x64.exe", "sha256": "…", "from": "https://notepad-plus-plus.org/…" },
 "signed": {"state": "good" | "none" | "bad" | "unknown", "signer": "Notepad++", "issuer": "…"},
 "programs": [{"n": 0, "name": "Notepad++", "exe": "C:\\Program Files\\Notepad++\\notepad++.exe",
               "args": "", "icon": "icons/0.png", "desktop": "zirah-windows-notepad-plus-plus-3f9a-0",
               "wmclass": "zirah.windows.notepad-plus-plus-3f9a.notepad++.exe",
               "mime": ["text/plain"], "extensions": [".txt", ".log"]}],
 "settings": {"frame": true, "scale": "sharp" | "scaled", "graphics": "auto" | "fast" | "compatible",
              "windows": "10" | "7" | "xp", "network": true,
              "folders": ["Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos"],
              "drives": true},
 "size": 123456789}
```

## Apps and dock entries

`~/.local/share/applications/zirah-windows-<id>-<n>.desktop`:
```
[Desktop Entry]
Type=Application
Name=Notepad++
Comment=<the program's description>
Exec=/usr/bin/zirah-windows run <id> --program <n> %F
Icon=/home/<you>/.local/share/zirah/windows/apps/<id>/icons/<n>.png
StartupWMClass=zirah.windows.<id>.<exe lower case>
Categories=…;
MimeType=…;            (the file types the program registered, when Zirah knows them)
X-Zirah-Windows=<id>
X-Zirah-Installed=windows
```
No box badge: Windows apps look like any other app. The shell matches windows to
entries by `StartupWMClass` (src/shell/apps.cpp `forAppId`).

## `zirah-windows` (/usr/bin/zirah-windows)

All output that a GUI reads is JSON: one object per line for long jobs, one
document for queries. Errors: `{"error": "<plain words>", "code": "<word>"}` and exit 1.

- `info FILE` → `{"kind": "exe"|"msi"|"lnk"|"bat"|"msix", "arch", "product", "company", "version",
  "description", "installer": "inno"|"nsis"|"msi"|"installshield"|"squirrel"|"wix"|"7zip"|"portable"|"unknown",
  "signed": {...}, "icon": "<png path in /tmp>", "verdict": "ok"|"refused", "why": "...", "store": null}`
  (the Installer reads the same through src/common/peinfo.h itself).
- `install FILE --sha256 HEX [--into ID] [--name NAME]` and `keep FILE --sha256 HEX [--name NAME]`:
  asks polkit `org.zirah.software.windows` first (auth_admin, the shell's password card).
  With `--into`, as `run` and `reset`, first finishes a putting back that was left in the middle
  (`zirah-diary ready`, src/diary/CONTRACT.md); `code` `unfinished`: it can't be, and nothing was done.
  Lines: `{"step": "password"}`, `{"step": "first", "progress": 0.0–1.0}` (only when the
  account's base is made now, once), `{"step": "drive"}`, `{"step": "running", "id": ID}` (the
  program's own installer windows are up; for keep: copying), `{"step": "apps"}`,
  `{"done": true, "id": ID, "name": NAME, "apps": [{"id": DESKTOP-ID, "name", "icon"}]}`.
  `code`: `password` (refused or cancelled), `checksum`, `cancelled` (installer closed, or
  stopped with `stop ID`, without installing anything), `failed`, `runtime` (no runtime in
  this copy of Zirah). After `stop ID` what the installer had installed is kept, if it's
  anything that opens. Parts of Windows the account has already go onto the new drive.
- `open FILE [ARGS…]`: Open once, no password, a scratch drive; returns when the program ends.
- `run ID [--program N] [FILE…]`: start an app (the entries' Exec). Files in the visible
  folders are passed as Windows paths (H:\Documents\…).
- `remove ID [--keep-settings]`: no password (the app and its drive are the person's own);
  removes entries, icons, dock pins, the drive. JSON `{"done": true}`.
- `list` → `{"runtime": "11.16-0zirah7" | null, "base": true|false, "apps": [app.json + {"size", "running"}]}`.
- `set ID KEY VALUE` → `{"done": true, "restart": true|false}` (restart: it runs now; the change
  counts from its next start). Values: `frame`, `network`, `drives`: `true`/`false`;
  `scale`: `sharp`/`scaled`; `graphics`: `auto`/`fast`/`compatible`; `windows`: `10`/`7`/`xp`;
  `folders`: the visible folders it sees, comma-joined (`Documents,Downloads`; empty = none).
- `reset ID`: its settings on its C: drive (its registry, its own user folder: AppData…) go back
  to as they were when it was added (kept in apps/<id>/as-added); its program files and the
  choices on its Control Panel page stay. Refused with code `running` while it runs.
- `prepare` → lines `{"step": "first", "progress"}`, `{"done": true}`.
- `stop ID`: its walls down (`K`); an install waiting on its installer then ends as above.
- `needs ID [--program N]` → `{"parts": [{"key", "title", "have"}], "missing": ["FOO.DLL"]}`.
- `part info KEY` → `{"key", "title", "maker", "dll", "version", "size", "keep", "page", "have"}`;
  `part get KEY`: fetches it now, no card (lines as on the card's input below, then
  `{"done": true}`); codes `offline`, `failed`, `changed`, `space`, `stopped`, `unknown`.

## Parts from Microsoft (decided 1 January 2027: "Fetch on first use")

Some programs need a library Windows has and Wine hasn't, which Zirah may not include:
every program made with Visual Basic 6 needs Microsoft's `msvbvm60.dll`, and without it
quits at once without a word. The table is `parts.h`; today it has one part, `vb6`.

- **Before a program starts** (`run`, Open once, opening a file in it) zirah-windows reads
  its import table and those of its own libraries beside it (peinfo `readImports`, two deep,
  48 files at most). A library found in its folder, C:\windows, system32/syswow64, winsxs or
  the runtime's own `lib/wine/*-windows` is there. One the table has is a part; any other
  is *missing*.
- **A part the account hasn't got**: zirah-windows starts
  `zirah-installer --windows-part '{"key","title","maker","size","keep","version","page","package","for","icon"}'`,
  the card. The card writes `get` or `stop` lines on its standard output and reads
  zirah-windows' lines on its input: `{"step": "download", "got", "size"}` (4 a second),
  `{"step": "unpack"}`, `{"error", "code"}`, `{"done": true}`. It ends 0 when the part is
  there, 3 for Not now or when closed; the program then doesn't start.
- **Fetching**: `/usr/libexec/zirah-windows-fetch KEY` (fetch.cpp) writes Microsoft's file
  to its standard output: HTTPS to the part's host only, no redirects (Microsoft's server answers at once),
  HSTS, no cookies, `Zirah-Windows/<VERSION_ID>`, a minute without a byte or more bytes
  than the file has ends it; stderr `offline: …` or `failed: …`. Sealed: zirah-seal spec
  `windows-parts` (network, no screen, no session bus), AppArmor `zirah.windows-fetch` (no
  files of the person's), the firewall names it **"Windows apps"** (`zirah:windows`) and lets
  it reach `catalog.s.download.windowsupdate.com` only (`040/060-zirah-windows-parts-*`).
  zirah-windows counts its size and SHA-256 as it comes; a file that isn't Microsoft's
  (code `changed`) is thrown away. Then libarchive takes the compressed library out of the
  cabinet and the library out of that (`unpack.h`), checks its size and SHA-256, keeps it
  and deletes the rest. It needs its file's size + 64 MB free for a moment (`space`).
- **The `vb6` part** comes in Windows XP Service Pack 3 (KB936929, 331,805,736 bytes,
  SHA-256 `62e524a5…6654`, the file winetricks pins too): `i386/msvbvm60.dl_` in it, then
  `msvbvm60.dll` 6.0.98.2 (1,384,479 bytes, `b18870f6…3aed`), the one every later Windows
  has. Microsoft no longer offers the runtime on its own (vbrun60sp6.exe is gone). Pressing
  *Get it from Microsoft* accepts Microsoft's licence terms for it (the card says so and links
  Microsoft's Visual Basic 6 support page; the package's own EULA is in an LZX folder
  libarchive can't read, so it isn't shown).
- **On a drive**: copied into `C:\windows\syswow64` (a 32-bit library) or `system32` of the
  app's own layer; while the app runs, through its walls (`cmd /c copy` from H:\.opened).
- **Missing libraries**: the program still starts (its walls then as a child with `--report`);
  if it ends with a code other than 0 within 30 seconds, a notification says
  "<name> couldn’t start: it needs a part of Windows that Zirah doesn’t have: FOO.DLL".
- **Tests**: `ZIRAH_WINDOWS_PARTS_FILE=<json list of parts.h's fields>` gives a made-up table,
  and zirah-windows uses the fetcher beside it, only when they run from a build folder.

Units: an entry starts as the shell starts every entry, `app-zirah-zirah-windows-<id>-<n>-<digits>`;
walls started for an install are `app-zirah-zirah-windows-<id>-0-<digits>`; Open once runs in
`app-zirah-windows-once-<hex>`. Every process of an app (the walls' too) carries
`ZIRAH_WINDOWS_APP=<id>` in its environment.

`ZIRAH_WINDOWS_SAMPLE=<json file>` makes `list` answer from that file (pictures
without the runtime: src/windows/sample.json).

## The walls (zirah-windows-wall, /usr/libexec/zirah-windows-wall)

Each app runs in a user + mount + IPC namespace of its own: the home folder is an
empty tmpfs with only the app's chosen visible folders and its own drive bound in,
`/run/user/<uid>` holds only Wayland, PipeWire/PulseAudio and zirah-open's
socket, own /tmp, the system bus and other sockets covered (as zirah-seal),
Landlock scope, a seccomp filter. Network: through the app firewall; off = own
network namespace. Drives: C: (its drive), H: (home: the visible folders only),
E: (removable drives) when "drives" is on; no Z:. The firewall names the app by
`ZIRAH_WINDOWS_APP` in its processes' environment and app.json's name.

Its door: `/run/user/<uid>/zirah-windows/<id>.door` (SOCK_SEQPACKET, outside the walls,
the person's own processes only). One NUL-separated message:
`S, REPORT(0|1), CWD, NFILES, FILE…("SLOT\tPATH"), ARGV…` → `O, PID` then (REPORT) `X, CODE`,
or `N, WHY`; `K` stops every program of the app; `P` is a ping. Starting the walls while
they run hands the start over through the door, so an app's programs always share one
set of walls (wineserver signals and reads them: one Landlock domain).
Links the app opens: `/usr/libexec/zirah-windows-link` (the drive's browser) → the walls'
link socket → `zirah-open url URL` outside (http, https, mailto; 12 a minute).

**An app that falls over** (`crash.h`). For every exception nobody handles, the runtime starts
its own debugger, `winedbg --auto`, beside the failing program and waits for it. Every program
of the app is a child of the walls' keeper, so it sees both end, and sends the porter
`C, FIRST(0|1), FROM, GONE, RUN` (ms): was it the program the person started, when did it
begin, when was it gone, when was the app started. The porter checks these and runs
`zirah-diary crashed windows:<id> …` (src/diary/CONTRACT.md). Nothing is read from the app.
- So the runtime must keep `winedbg` and its AeDebug entry, and `ShowCrashDialog=0`.
- Not told: programs ended with `K` or by signing out, installers, Open once.
- With `ZIRAH_DIARY_CHECKING` in the environment (the start check after a put-back) a fall in
  the first 16 seconds isn't told; the walls then end with 71 instead of 0.

## Who calls what

- Files / desktop icons / zirah-open: Windows programs (.exe .msi .lnk .bat .msix .appx)
  open in the Installer (`zirah-installer --install PATH`), as .deb does.
- The Installer: reads the file (peinfo), shows store match / refusal / the card, runs
  `zirah-windows install|keep|open` and reads its lines. An installer that showed nothing
  for a minute gets "If its installer’s window didn’t open, you can stop it" with
  **Stop it** (`zirah-windows stop ID`). zirah-windows starts the Installer as the card for a
  part of Windows (`--windows-part`, above).
- The shell: Trash on a `X-Zirah-Installed=windows` entry → `zirah-windows remove ID`.
- Control Panel › Software: `zirah-windows list` (home "Windows"); its page per app
  uses `set`, `reset`, `remove`, "Show its C: drive" (opens WIN/apps/<id>/upper/drive_c in Files).
