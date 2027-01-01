# Hand-made: what Zirah does by hand until others catch up

Zirah is Debian 13's packages plus its own programs. Where Debian or a
program's authors haven't caught up yet, Zirah sometimes stands in for them.
It patches their source, keeps a copy of it, builds a newer version than
Debian's, or works around their fault in its own code. Each of those is meant
to go once the original has what we need.

This file lists every one of them with what to wait for. It was first written
for 0.9.8 (24 Dec 2026). A new one goes in here the day it is made; one that
goes is taken out the day it goes.

How to use it:
- At every release, run `make debian-check VERSION=…` (docs/building.md). It
  reports the versions set by hand (section 3) and the CVEs our patches close
  (section 1). The rest of this file is not checked by it.
- When Zirah moves to a newer Qt, Wayfire, wlroots, systemd, kernel or
  Debian, go through that project's part of section 4. Take each workaround
  out, rebuild and retest. If the fault is gone, delete the workaround and its
  line here.
- Each entry says where the work is, what upstream has to do, and how to tell.
  "Then" says what else goes with it.

---

## 1. Patches on others' source

| What | Where | Waiting for | Then |
|---|---|---|---|
| pion/dtls 2.2.6 security fixes, from pion's v3, fitted to v2: `cb56053546` the signature's kind must fit the key (CVE-2026-135388); `ab433f039b` the client's Finished is checked; `fa6e8d38a3` no RSA keys over 8192 bits (CVE-2026-135391); `90e241cfec` a counter for each packet's nonce (CVE-2026-26014); `49458d604a` a ServerKeyExchange that ends after its PSK hint (CVE-2026-54908, added 24 Dec 2026) | `src/friend/fixes/pion-dtls.patch`, tests in `src/friend/fixes/dtls_fixes_test.go` | Debian's `golang-github-pion-dtls.v2` in trixie with these fixes: the security tracker shows the CVEs fixed in trixie, and `fixed.sh` stops with "Debian's … changed" because the patch no longer applies | Delete the patch and its test |
| pion/stun 0.6.1: an address shorter than 2 bytes ended the program (CVE-2026-54909) | `src/friend/fixes/pion-stun.patch`, `stun_fixes_test.go` | The same, for `golang-github-pion-stun` | Delete the patch and its test |
| pion/sctp 1.8.6 resend times: 3 s → 0.5 s at first, 1 s → 0.4 s after (as browsers do). A tuning, not a fix | `src/friend/fixes/pion-sctp.patch`, `sctp_fixes_test.go`, `src/friend/CONTRACT.md` | Debian's or pion's defaults having these values. pion may never change them | Delete the patch and its test |
| The three are applied by `src/friend/fixes/fixed.sh`. It copies Debian's `/usr/share/gocode` sources ahead in GOPATH and runs `patch --fuzz=0`. `src/friend/go/notices.sh` refuses to link Debian's unfixed dtls or stun | `src/friend/CMakeLists.txt`, `src/friend/go/notices.sh` | All three patches gone | Delete `fixed.sh`, its CMake step and the notices.sh check |
| Wine 11.16: 0001 window frames through xdg-decoration and the app id (`ZIRAH_WINDOWS_APP`) | `mkosi/wine/patches/0001-…` (applied by `mkosi/wine/vm-build.sh` for both chips) | A Wine release with xdg-decoration and an app id. A Zirah feature, which may never go upstream | — |
| Wine 0002: no crash when `wl_keyboard.modifiers` comes before the keymap (Wayfire sends the keymap only while the seat has a keyboard; NSIS installers) | `mkosi/wine/patches/0002-…` | A Wine release with the same fix | A patch that no longer applies stops the build: drop it then |
| Wine 0003: quiet owned popups (`WS_POPUP\|WS_THICKFRAME`, shown `SW_SHOWNOACTIVATE`) stay subsurfaces (Scintilla's completion list took the keys) | `mkosi/wine/patches/0003-…` | The same | |
| Wine 0004: setupapi and `wineboot --update` leave unchanged libraries alone (each app's overlay copied about 1 GB) | `mkosi/wine/patches/0004-…`, `src/windows/main.cpp` | Zirah-specific: likely stays | |
| Wine 0005: a new window starts at the screen's scale (fractional-scale-v1 arrives late; PuTTY's place) | `mkosi/wine/patches/0005-…` | A Wine release with the same fix | |
| Wine 0006: Chromium, Electron and CEF browser processes get `--no-sandbox --in-process-gpu --disable-gpu`, as Proton does | `mkosi/wine/patches/0006-…` | Wine running those without help | Its last hunk needs moving on newer Wine: 11.23's `init_startup_info` calls `load_global_options()` before `init_peb( params )`, and the block goes between `build_wargv` and that (checked 25 Dec 2026) |
| Wine 0007: programs that weren't raised aren't told they are administrators (VS Code showed "[Administrator]") | `mkosi/wine/patches/0007-…` | Wine's own behaviour changing | |
| Wine 0008: winewayland sends no empty composition when there is none (it deleted the selected text on focus change) | `mkosi/wine/patches/0008-…` | A Wine release with the same fix | |
| xwayland-satellite 0.8.3: 0001 slower touchpad scrolling, bigger X Toolkit windows and SCREEN_RESOURCES, held keys let go when a window closes; 0002 ICCCM "Globally Active" input (`WM_TAKE_FOCUS`) for Java and Wine dialogs. Tests added to upstream's `src/server/tests.rs` | `mkosi/xwayland-satellite/patches/`, applied with `patch -F0` by `scripts/build-xwayland-satellite.sh` | A release with the same behaviour. 0002 is a real gap upstream; 0001 is partly taste | A patch that fails stops the build |
| NVIDIA open module 550.163.01: `pci_resize_resource()` called with Debian's 4-argument form (Debian's kernel 6.12.118 took `exclude_bars` from 6.18) | `mkosi/addons/nvidia-open/dkms-fix.sh` (a `sed` on `nv-pci.c`) | Debian's nvidia-open passing 4 arguments. The script already does nothing once it does | Delete the script |

## 2. Others' work kept or copied here

| What | Where | Waiting for | Then |
|---|---|---|---|
| llama.cpp 1.1.0: Debian forky's own source package (`1.1.0+dfsg-2`), unchanged, built against ggml 1.1.1 from trixie-backports. Newer ones wait for ggml: 1.1.1 needs ggml 1.2.0, 1.2.0 needs 1.3.0 (25 Dec 2026: trixie-backports has 1.1.1; 26 Dec, for 0.9.10, the user kept 1.1.0 until trixie-backports has ggml 1.3.0: Debian's security tracker lists the same 17 open holes for 1.1.0 and 1.2.0) | `src/ai/llama.cpp/`, `src/ai/CMakeLists.txt`; backports in `mkosi/mkosi.conf` and `mkosi/mkosi.sandbox/etc/apt/sources.list.d/zirah-backports.sources` | A llama.cpp package in Debian 13 or trixie-backports. `make debian-check` shows sid's version | Use the package, delete the folder. Drop the backports source and pin only when whisper.cpp no longer needs them |
| whisper.cpp 1.9.6: the same, from Debian forky (`1.9.6+dfsg-2`, which asks for ggml 1.0.0 or newer) | `src/captions/whisper.cpp/`, `src/captions/CMakeLists.txt` | A whisper.cpp package in Debian 13 or trixie-backports (watched by `make debian-check` since 0.9.8) | The same. Open holes looked at on 24 Dec 2026 and again for 1.9.6 on 26 Dec 2026 (none fixed upstream; `log_mel_spectrogram` and `whisper_encode_internal` unchanged): CVE-2026-150756 needs a negative `offset_ms` or `whisper_full_parallel` (the engine uses neither); CVE-2026-17513 and CVE-2026-10298 need a crafted model (models are fetched by size and SHA-256 into a folder only the fetcher writes); CVE-2025-14569 is in the examples (not built); CVE-2026-17512 reads past sound under 201 samples, so `engine.cpp` skips windows under 0.1 s. Look again when moving to a newer whisper.cpp |
| libopenconnect's header, copied from Debian's openconnect 9.12 (LGPL-2.1) for `dlopen` | `src/securityd/vpnrun/openconnect.h`, `gateway.cpp` | Nothing upstream. It could use `libopenconnect-dev` at build time instead | — |
| Protocol files from wlroots: wlr-data-control, virtual-keyboard, wlr-layer-shell | `src/shell/protocols/`, `src/greeter/protocols/` | Debian's wlroots or wayland-protocols packages shipping them | Point CMake at the installed files |
| HPLIP's `/etc/hp/hplip.conf` (Debian 13's file for 3.22.10) and libsane-hpaio's `/etc/sane.d/dll.d/hplip`, copied into the image: the Printer drivers add-on carries libsane-hpaio, but an add-on can't bring files in `/etc` (added 28 Dec 2026) | `mkosi/mkosi.extra/etc/hp/hplip.conf`, `mkosi/mkosi.extra/etc/sane.d/dll.d/hplip` | Nothing upstream: it's how add-ons work. Debian moving HPLIP past 3.22.10 changes the file | Copy the new one from the add-on build's "not in the add-on" list |
| The list of printers the free drivers know, made by the Printer drivers add-on's build and copied into the image so Printers & Scanners knows them before the add-on is here (added 28 Dec 2026) | `mkosi/mkosi.extra/usr/share/zirah/printers/free-drivers.tsv`, made by `mkosi/addons/printer-drivers/finish.sh` + `printers.py` | Nothing upstream. Each add-on build compares the two and prints a NOTE when Debian changed a driver | Copy the build's `free-drivers.tsv.new` (beside its log) into the image |
| `xdg-shell-protocol.h` made here: wlroots' installed header includes it, but nobody ships it | `src/desktop-plugin/CMakeLists.txt`, `src/decoration/CMakeLists.txt` | Debian's `libwlroots-0.18-dev` shipping it, or no longer needing it | Delete the generating step |
| Wayfire 0.9's decoration plugin, forked (mostly Zirah's design now) | `src/decoration/` (`LICENSE.wayfire`) | Stays | — |
| Wayfire's zoom and invert, copied with an on/off switch, plus our own hot corners (Wayfire's invert only toggles by a key, its zoom can't be turned off, its hotspots follow only relative motion) | `src/desktop-plugin/desktop.cpp` | A Wayfire release with switches for both, and hotspots that follow absolute motion | Use Wayfire's own |
| Wayfire's IPC server, replaced. The same wire format and methods as 0.9's `plugins/ipc`, with Zirah's access control. Wayfire's answers every program, and fell over on a `"method"` that isn't a string or a wrong-type value. `mkosi/mkosi.postinst.chroot` deletes Wayfire's `libipc.so`, `libstipc.so` and `libdemo-ipc.so` | `src/capture/ipc-server.cpp`, `.hpp`, `src/capture/guard.cpp`; `/etc/dpkg/dpkg.cfg.d/zirah-wayfire` | The two crashes fixed upstream and a way to gate clients. The access control stays ours either way | Re-read `guard.cpp` against each new Wayfire |
| PipeWire's `pipewire.conf` (1.4.2) with two changes ("Zirah Strict": the manager socket under `/run/zirah-camera/<uid>/`, clients start with no rights) | `mkosi/mkosi.extra/usr/share/zirah/pipewire-strict/pipewire.conf` | A policy copy: copy it again when Debian's changes (`scripts/check-pipewire-strict.sh` exits 1 then) | — |
| systemd's `70-power-switch.rules` without Apple's keyboards (a Magic Keyboard's moon key arrives from hid-apple as KEY_SLEEP and slept the computer) | `mkosi/mkosi.extra/etc/udev/rules.d/70-power-switch.rules` | systemd or hid-apple no longer tagging or sending that key. Compare with each systemd's original | Delete the copy |
| `ps_PK` locale (glibc has only `ps_AF`; the rest is glibc's ps_AF), and SUPPORTED with ".UTF-8" where glibc's list leaves it out | `mkosi/mkosi.extra/usr/share/i18n/locales/ps_PK`, `/usr/share/zirah/SUPPORTED` | glibc adding `ps_PK` | Delete the copy |
| Microsoft's code-signing and time-stamping roots (authroot list of 7 Nov 2026) | `mkosi/mkosi.extra/usr/share/zirah/windows/*.pem` | No Debian package: refresh by hand with `scripts/code-signing-roots.sh` | — |
| libpiper 1.9.2 (OHF-Voice/piper1-gpl `v1.9.2`, commit `d38c23a6bfcd8f35341a01f44136883a622402bd`, GPL-3.0-or-later): seven files of its `libpiper/`, unchanged (git blob SHA-1s match), built as the static `zirah-piper` against Debian's ONNX Runtime 1.21, eSpeak NG 1.52 and nlohmann-json instead of upstream's downloads; Japanese left out (`zirah/no_japanese.cpp` stands in for Open JTalk) | `src/readaloud/piper/` (`ZIRAH.md` lists every file and difference), `src/readaloud/CMakeLists.txt` | A libpiper (or piper1-gpl) package in Debian 13 or trixie-backports. `make debian-check` shows piper1-gpl's newest release | Use the package, delete the folder. Until then, on a new piper1-gpl release: copy the seven files again, compare `ZIRAH.md`'s blobs, rebuild, test read aloud |
| libpiper's `uni_algo.h` (uni-algo 1.x, MIT or public domain), inside the copy above | `src/readaloud/piper/include/uni_algo.h` | The same | Goes with the copy |

Copies kept unchanged need no decision, and their licences are in `CREDITS.md`:
TweetNaCl-js (`website/help/`), Sora (`website/fonts/`), Open Screen's
roots (`src/cast/roots/`), Unicode's emoji data, GeoIP, WordNet and GCIDE,
the wallpapers' photographs and paintings from Unsplash (`branding/wallpapers/art/`,
`photos/`, scaled and cropped only) and the More pictures shelf's museum and
NASA pictures (`website/wallpapers/`, made once in 0.9.11 and kept byte for
byte, as Zirah checks each one's SHA-256), and Google Fonts' Caveat, Chivo, IBM Plex Sans, Noto Naskh Arabic, Noto
Nastaliq Urdu, Noto Sans Devanagari and Pixelify Sans. Debian's packages
could replace the fonts Debian has. ZirahNaskh and ZirahNastaliq are Noto
with changed metrics (`scripts/letters.py`): Zirah's design, they stay.

## 3. Versions set by hand

`make debian-check` compares the first group with the newest there is ("Set
by hand" in its report). Anything newer needs the user's OK, with its size,
before downloading.

| What | Version and where | Why not Debian's | Watched |
|---|---|---|---|
| Wine | 11.16, `mkosi/wine/sources.sh` (`WINE_VERSION`, `WINE_SHA256`); package `11.16-0zirah7` | One Wine 11 for both chips with one set of patches (WoW64: no 32-bit Linux libraries), hidden in `/usr/lib/zirah/windows` (docs/design.md, Windows apps) | yes |
| rclone | 1.76.1, `scripts/build-rclone.sh` | Debian 13 has 1.60.1; 1.76 needs Go ≥ 1.26 (`golang-1.27-go` from trixie-backports) | yes |
| Rosenpass | 0.2.3, `scripts/build-rosenpass.sh` | No Debian package; needs Rust 1.88 (rustc and cargo from trixie-backports) | yes |
| Delta Chat's core (`deltachat-rpc-server`, Zirah Chat's engine) | 2.73.0, `scripts/build-deltachat.sh` (`VERSION`, `SHA256`); package `2.73.0-0zirah1` | No Debian package of its JSON-RPC program; needs a newer Rust than Debian 13's (rustc and cargo from trixie-backports); built on Debian's OpenSSL and SQLCipher, not the crates' own copies. A new core: read its CHANGELOG for JSON-RPC changes Chat must follow | yes |
| xwayland-satellite | 0.8.3, commit `b83eab90…`, `scripts/build-xwayland-satellite.sh` | No Debian package | yes |
| Tailscale | 1.106.6, `mkosi/addons/tailscale/addon.conf` and `…/sealed/…/addons/tailscale.conf` (`Driver=`) | Can't be built with Debian 13's Go; Tailscale's own repository | yes |
| llama.cpp | 1.1.0+dfsg-2 (section 2) | Not in Debian 13; newer ones need a ggml newer than trixie-backports' 1.1.1 | yes (sid) |
| whisper.cpp | 1.9.6+dfsg-2 (section 2) | Not in Debian 13 | yes (sid), since 0.9.8 |
| libpiper | 1.9.2 (section 2), `PIPER_VERSION` in `src/readaloud/CMakeLists.txt` | Not in Debian | yes (GitHub releases of OHF-Voice/piper1-gpl), since 0.9.8 |
| Hangover (ARM's Wine) | tag `hangover-11.16`, its Wine `3ea3a149…`, FEX `fa556167…`, Box64 `2f130fab…` (no checksum), `mkosi/wine/sources.sh` | Not in Debian | no: look at Hangover's releases with each Wine move. 25 Dec 2026: none between 11.16 and 12.0-rc3 (20 Dec), so both chips stay on Wine 11.16 until a Hangover 12.0; 11.23 had none of the patches' fixes and asked for the same Mono and Gecko |
| llvm-mingw | 20260826, and bylaws' 20240929, `mkosi/wine/sources.sh` | Needed to build Wine's PE parts | no |
| Wine Mono 11.3.0, Wine Gecko 2.47.4 | `mkosi/wine/sources.sh` | WineHQ's builds | no: move them with Wine |
| Rocky Linux 9 image | `9.9-20261112.0`, `scripts/build-xwayland-satellite.sh` (`ROCKY_SHA_*`) | For the el9 build of xwayland-satellite | no |
| stable-diffusion.cpp + its ggml | commits `25168e5e…` and `5db9ef67…`, `mkosi/addons/ai-pictures/sources.sh`; label in `addon.conf` (`DRIVER_VERSION`) | Not in Debian | no: look at leejet/stable-diffusion.cpp now and then |
| Voice typing's Whisper models (Small q5_1, large-v3-turbo q5_0) | ggerganov/whisper.cpp on Hugging Face, revision `5359861c739e955e79d9a303bcbc70fb988958b1`, size + SHA-256 in `src/captions/models.json` | Models, not packages; downloaded only with the person's OK | no: look at the repository at each release |
| Read aloud's natural voices | rhasspy/piper-voices on Hugging Face, one revision, each voice's size + SHA-256 (and its settings' git blob SHA-1) in `src/readaloud/voices.json` | The same | no: look at the repository at each release (serena, chaowen and the Urdu, Latvian and Slovenian voices are held back on purpose) |

Add-on version labels. These are Debian package versions written into an
add-on's description. They go stale silently when Debian updates the package,
unless a check is named:

| Add-on | Label | File | Check |
|---|---|---|---|
| AAC sound | 1.4.2 | `mkosi/addons/aac/addon.conf` | the build stops when the image's PipeWire differs |
| Virus check (ClamAV) | 1.4.6 | `mkosi/addons/viruscheck/addon.conf` | the build stops when Debian has a newer one |
| NVIDIA, NVIDIA open | 550.163.01 | `mkosi/addons/nvidia*/addon.conf` | none |
| Chinese, Japanese, Korean fonts | 20240730 | `mkosi/addons/fonts-cjk/addon.conf` | none |
| Mozc | 2.29.5160 | `mkosi/addons/mozc/addon.conf` | none |
| Office (LibreOffice) | 26.8 | `mkosi/addons/office/addon.conf` | none |
| Orca | 48.1 | `mkosi/addons/orca/addon.conf` | none |
| Speech | 1.52.0 | `mkosi/addons/speech/addon.conf` | none |
| Virtual machines (QEMU) | 10.0 | `mkosi/addons/vm/addon.conf` | none |

Debian packages rebuilt here. Debian's version is followed, but each needs a
`make pkg-…` again after Debian updates it (debian-check says so: `REBUILT`):

| Package | Why | Built by | Goes when |
|---|---|---|---|
| MuPDF (`+zirah1`) | lean, without the fonts it carries | `scripts/build-mupdf.sh`, `mkosi/mupdf/` | Debian ships a lean mupdf |
| obexd (`+0zirah1`) | without Evolution's libraries. Debian's next security update replaces it until this runs again | `scripts/build-obexd.sh`, `mkosi/obexd/` | Debian ships obexd without Evolution |
| cage (`+zirah2`) | screen off for the sign-in screen: wlroots' output power protocol, which cage 0.2.0 lacks (`mkosi/cage/zirah-output-power.patch`, its protocol file from wlr-protocols beside it); and the start-up screen's steel, not black, while no window is there (`mkosi/cage/zirah-steel-ground.patch`). Without it the sign-in screen still goes darker and sleeps, but the screen stays lit, and a moment of black shows before the login screen | `scripts/build-cage.sh`, `mkosi/cage/` | a Debian cage that offers the protocol itself |
| PipeWire's AAC codec | Debian leaves it out (licence) | `scripts/build-aac.sh`, `mkosi/aac/` | unlikely |

Pinned downloads Debian can't replace: GeoNames (`scripts/build-places.sh`),
kaikki.org and OPED for Urdu and Pashto (`scripts/build-dictionary-ur-ps.sh`),
tldr-pages for the Terminal's tldr (`scripts/build-tldr.sh`, release 2.3; goes
when Debian packages the pages),
and the models of the AI, captions and voice typing, read aloud and search by
meaning (`src/ai/models.json`, `src/captions/models.json`,
`src/readaloud/voices.json`, `src/meaning/meaning-model.json`).

## 4. Workarounds in Zirah's code

### Qt 6.8 (Qt Wayland, Qt Quick, the QML compiler)
No Qt bug numbers are known for these. To check one, build against a newer Qt
(backports or Debian 14), take the workaround out and retest.

| Workaround | Where | Qt's fault |
|---|---|---|
| Full-frame repaint, used by about 30 apps | `src/common/fullframes.h` (needs `qt6-declarative-private-dev`) | `qwaylandshmbackingstore.cpp`: a new buffer starts empty; `qsgsoftwarerenderablenode.cpp`: an empty clip read as none (shapes); `getBuffer` hands out a buffer of another scale. When all three are fixed, delete it and the private-dev build dependency |
| Session lock: a black placeholder buffer, `wl_surface_set_buffer_scale(1)`, and configure acked only once the window has its size (24 Dec 2026: the lock screen fell over on a scale change) | `src/lock/sessionlock.cpp`, `sessionlock.h` (private QtWaylandClient headers) | No public ext-session-lock API; a null buffer at the end of `initWindow`; the buffer scale rounded up before the viewport exists |
| Password boxes: a hint flipped so Fcitx sees a password box | `src/common/passwordboxes.h` | `qwaylandtextinputv3.cpp` sends the content type only when it changed |
| The QML compiler crashes or compiles wrongly; the code is written around it | `src/controlpanel/FirmwareSheet.qml`, `NetworkPage.qml`, `src/install-zirah/ShrinkPage.qml`, `src/installer/AskView.qml`, `src/welcome/Main.qml` | qmlsc |
| The QML compiler drops reads inside bindings | `src/controlpanel/BudsPage.qml`, `src/lockers/BoxPage.qml`, `src/scan/ScanPhone.qml`, `ScanStage.qml` | qmlsc (see also the qml-apparmor notes) |
| Canvas: no `toDataURL` in `onPainted` (double free under ASan) | `src/workflows/app/Board.qml`, `GalleryPage.qml`, `HazardStripes.qml` | Canvas |
| Shapes drawn anew; content size of a hidden window | `src/shell/shell.cpp` (`drawShapesAnew`) | the curve renderer draws a Shape only when its path changed |
| Stale pixels after a window grows; our nodes under a transform node | `src/ui/Repainter.qml`, `src/ui/spellwatcher.cpp` | the software renderer |
| CurveRenderer for smooth edges; two round corners punch holes; `QQuickPaintedItem::update()` forgets a full update | `src/ui/PathIcon.qml`, `src/travel/window/TopRound.qml`, `src/paint/canvas.h` | Qt Quick 6.8 |
| `Qt::BlankCursor` shows an arrow on Wayfire (cursor-shape-v1) | `src/screenshot/app.h`, `src/whiteboard/views.cpp` | Qt Wayland |
| `showNormal()` before `showMaximized()` | `src/ui/FullScreen.qml` | ordering with Wayfire |
| `wl_output` proxies never destroyed | `src/capture/capture.cpp` | Qt crashes on queued enter/leave events |
| Our own HTTP reader (no request memory limit in QtHttpServer 6.8) | `src/scan/helper/phonedoor.h` | QtHttpServer |
| Video drawn without VideoOutput's GPU shaders | `src/screenshot/recorder/videosinkview.h` | QtMultimedia |
| The icon theme read again by hand | `src/shell/iconprovider.cpp` | Qt reads the theme index only at start-up |
| TGA plugin order | `src/pictures/imagesave.h` | Qt's TGA reader reads only TGA 2.0 |
| `mirrored()` instead of `flipped()` | `src/pictures/editengine.cpp` | `flipped()` arrives in Qt 6.9: switch then |
| A default constructor for a QML singleton; QProcess `CloseFileDescriptors` ordering | `src/lock/lockscreen.h`, `src/widgets/host/children.cpp` | Qt 6.8 |
| `QT_WAYLAND_FRAME_CALLBACK_TIMEOUT=3000` | `mkosi/mkosi.extra/usr/lib/environment.d/60-zirah.conf`, `zirah-session`, `zirah-greeter-session` | a late frame callback hides a window (100 ms) |
| rcc's resources cached under `SOURCE_DATE_EPOCH`; icons rendered to PNG | `mkosi/mkosi.build.chroot` | reproducible builds; Qt SVG has no filters or patterns |
| Headings' capitals made with `Calc.caps` (QLocale::toUpper in the person's language; added 24 Dec 2026) | `src/calculator/engine.cpp` (`caps`), `PaneTitle.qml`, `ProgramPane.qml`, `UnitsPane.qml` | Qt Quick's `Font.AllUppercase` and the QML engine's `toLocaleUpperCase()` ignore the language: Turkish "Grafik" became GRAFIK, not GRAFİK |
| plainSums()'s pattern written as an ordinary string, not a raw one (24 Dec 2026) | `src/calculator/main.cpp` | moc 6.8 stops at a raw string with quotes inside a macro ("missing ')' in macro usage") |

### Wayfire 0.9 and wlroots 0.18

| Workaround | Where | Their fault |
|---|---|---|
| `transaction_timeout=1000` | `/etc/zirah/wayfire.ini` | a late frame counts as the app resizing itself (one maximize flipped a window up to 30 times; upstream still) |
| `[workarounds]` `enable_input_method_v2`, `use_external_output_configuration=true` | `/etc/zirah/wayfire.ini` | input-method-v1 sends modifiers directly |
| The lock screen asks for a repaint | `/etc/xdg/swayidle/config`, `src/shell/ScreenDesktop.qml`, `src/lock/main.cpp` | Wayfire 0.9 waits for the next change |
| Layer windows' first 0x0 configure, and the 400 ms check for windows left squashed (24 Dec 2026: the hello card) | `src/shell/Popup.qml`, `src/shell/Presence.qml`, `src/screenshot/Overlay.qml` | layer surfaces get 0x0 first |
| Cursor plane and llvmpipe's dumb buffers (`DRM_FORMAT_MOD_INVALID`) | `src/desktop-plugin/desktop.cpp` | wlroots 0.18, and 0.19 and master the same: a newer wlroots alone won't do |
| The cursor's picture cut off; `wlr_output_effective_resolution` drops the fraction (a black strip) | `src/desktop-plugin/desktop.cpp` | wlroots 0.18 |
| The fractional scale sent again; `change_output_geometry` keeps the place, not the size | `src/desktop-plugin/desktop.cpp` | Wayfire 0.9 sends the scale only on output enter |
| Who set the selection | `src/desktop-plugin/copyout.cpp` | the wlroots 0.18 selection event doesn't say |
| A ping remembered past 10 s | `src/desktop-plugin/frozen.cpp` | wlroots forgets it |
| Keycodes: a repeated press or an unknown release; a key release given to Fcitx alone | `src/input-plugin/input.cpp` | wlroots; Wayfire 0.9 |
| The seat never without a keyboard: after a keyboard comes or goes, a seat left with none gets the keyboard typed on last (added 28 Dec 2026, report R-3KFA9: VS Code and every Electron app before Chromium 158 crashed when started just after Fcitx's virtual keyboard went) | `src/input-plugin/input.cpp` (`keep_seat_keyboard`) | Wayfire 0.9 and master: `seat.cpp`'s `on_remove_device` empties the seat when any keyboard but the current one goes. Retest with Wayfire's fix by starting VS Code in a box just after typing in a text box and clicking away (the Wine 0002 patch stays: Wine has the fault too) |
| Sticky, slow and bounce keys and a key monitor | `src/a11y-plugin/a11y.cpp` | Wayfire has none |
| A VM screen's modes read from sysfs (`kernelPreferred`) | `src/common/screens.h` | wlroots 0.18 reads them only on first light |
| Option handlers called from a copy of the list | `src/decoration/deco-theme.cpp` | wf-config; Wayfire crashed in `notify_updated()` |
| An activation token for the installer | `src/installer/installer.cpp` | Wayfire leaves the window behind without one |

### systemd 257 and udev

| Workaround | Where | systemd's fault |
|---|---|---|
| `udevadm control --reload` after add-ons join; `TimeoutStartSec=90s` | `…/sealed/…/systemd-sysext.service.d/zirah.conf` | udevd reads module lists once (nouveau took an Acer's card, 16 Dec); sysext asks for a passphrase on "key not available" |
| Old /usr merge kept at `/run/zirah/usr-merges/N` before a refresh or unmerge | `zirah-keep-merge`, from `…/systemd-sysext.service.d/zirah.conf` | systemd-sysext detaches the old overlay; programs still running from it couldn't be checked (the Acer's lock refused Wayfire, 28 Dec) |
| `verify_image` before sysext | `zirah-addons-link` | systemd 257 |
| zram shown to udev | `zirah-zram-seen.service` | the zram generator makes the device before udev runs (90 s wait, 23 Dec) |
| Every cgroup's processor time noted when the cable comes out (0.9.12, Task Manager's While on battery) | `zirah-unplugged.service` from `91-zirah-unplugged.rules`, `src/taskmanager/unplugged.cpp`, `/run/zirah-unplugged/state.json` | systemd keeps no totals per unit at a change of power source, and UPower's history (not in Zirah) has none per app. Then: Task Manager reads them from there, and the helper, its unit, its rule and its line in `exposure.txt` go |
| `SYSTEMD_BUS_TIMEOUT=30min` | `systemd-timedated.service.d/zirah.conf` | sd-bus gives up after 25 s |
| pcrlock drop-ins | `…/sealed/…/systemd-pcrlock-*.service.d/zirah.conf` | lock-secureboot-policy fails without Secure Boot keys |
| `systemd-boot-update.service` link removed | `mkosi/mkosi.profiles/sealed/mkosi.finalize.chroot` | it overwrites `\EFI\BOOT\grub<arch>.efi` and doesn't know `\EFI\zirah` |
| Our own update service around systemd-sysupdate | `src/updated/` | Debian's 257 has no systemd-sysupdated: use it when Debian ships it |
| systemd-pull's messages and run0's options read as words | `src/updated/updated.cpp`, `src/shell/polkitagent.cpp` | recheck on each systemd move |
| The CJK fonts' `/etc` link | `/etc/fonts/conf.d/70-zirah-noto-cjk.conf` | sysext brings only `/usr` |
| modprobe softdep for NVIDIA | `mkosi/addons/nvidia*/extra/usr/lib/modprobe.d/zirah-nvidia.conf` | modules-load.d may run before the add-on joins |
| `systemd-ssh-generator` masked in the running system too (0.9.9; the initrd's was already) | `…/sealed/mkosi.extra/etc/systemd/system-generators/systemd-ssh-generator` (a link to `/dev/null`) | 257 takes a vsock module with no host side ("Failed to query local AF_VSOCK CID: Cannot assign requested address") for an error and fails at every start. Kept masked even then: where there is a vsock (Zirah for Mac) it put sshd on it, a login the Sharing switch didn't control. Remote login (Control Panel › Sharing) is `ssh.service`, which this doesn't touch |
| `systemd-growfs-root.service` runs `zirah-growfs /`, the file-system step alone (0.9.10) | `src/admin/systemd-growfs-root.service.d/zirah.conf`, `src/admin/growfs.cpp` | 257's growfs first resizes the encryption with `crypt_resize()`, which libcryptsetup refuses while the volume key is in the kernel's keyring and the caller didn't put it there: "crypt_resize() of /dev/vda9 failed: Operation not permitted" at every start on an encrypted disk (seen since 0.9.7). Not needed at start-up: the LUKS2 segment is dynamic, so it opens at its partition's full size. `zirah-growfs` grows ext4, btrfs and XFS with the kernel's own calls, as growfs does, and only when the file system is smaller than its device (after Disks' "Restart: it grows the rest at start-up"). Goes with a systemd that skips a device already at its size (upstream issue 30270; not in 257–259) |

### Debian's kernel 6.12 and AppArmor

| Workaround | Where | Waiting for |
|---|---|---|
| `zirah-seal` walls (namespaces), because AppArmor's unix-socket and D-Bus rules aren't enforced on 6.12 (socket paths came upstream in 6.17). Named in the profiles' comments too | `src/seal/`, `src/common/seal.h`, `mkosi/mkosi.extra/etc/apparmor.d/` | a shipped kernel that enforces unix and D-Bus mediation (`apparmor_parser` no longer says "dbus rules not enforced"); test profile `mkosi/mkosi.profiles/kernel-backports/`; docs/roadmap.md "Waiting on others". Then move the profiles over to the full rules |
| strongSwan's `charon-systemd` profile enforced (Debian ships it in complain mode, which only logs), with Zirah's lines for its own VPN folders in `local/usr.sbin.charon-systemd` (0.9.9). Debian's line for the shell, `/{,usr/}bin/dash rmPUx`, made `rmix`: the updown script runs inside the profile, as the way out (PUx) is refused under the VPN runner's `NoNewPrivileges=` | `mkosi/mkosi.postinst.chroot` (the `sed` on `flags=` and on the shell's line), `mkosi/mkosi.extra/etc/apparmor.d/local/usr.sbin.charon-systemd` | Debian's strongswan shipping the profile enforced; then drop the `sed` on `flags=` (the shell's line stays while the runner has `NoNewPrivileges=`). A Debian profile that still says complain, or whose shell line didn't change, stops the image build |
| CUPS's profile reads `/etc/paperspecs` (`local/usr.sbin.cupsd`, 0.9.11): Debian's `usr.sbin.cupsd` allows only libpaper1's `/etc/papersize`, so libpaper2's `systempapername()` answered nothing in cupsd (A4 with the list) and cupsd's default paper fell back to its language's (Letter under C.UTF-8); one denial at every cupsd start | `mkosi/mkosi.extra/etc/apparmor.d/local/usr.sbin.cupsd` | Debian's cups-daemon profile listing `/etc/paperspecs`; then take the file out |
| `fbcon=map:9` and `zirah-console-on` | `mkosi/mkosi.profiles/sealed/mkosi.conf`, `…/hardware/mkosi.conf.d/x86-64.conf`, `mkosi/mkosi.branding/usr/libexec/zirah/zirah-console-on` | Debian's kernel with deferred console take-over (`FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER`) |
| AppArmor's profiles load after `systemd-tmpfiles-setup.service` (0.9.9) | `…/sealed/mkosi.extra/usr/lib/systemd/system/apparmor.service.d/zirah.conf` | Debian's `apparmor.service` isn't ordered after the folders `/var` needs: on a new, empty data partition it sometimes came first ("Can't create cache location '/var/cache/apparmor'"). Goes if Debian orders it so |

### Plymouth 24

| Workaround | Where | Plymouth's fault |
|---|---|---|
| plymouth deactivate instead of quit | `plymouth-quit.service.d/zirah-deactivate.conf`, `plymouth-quit-wait.service.d/…`, `zirah-plymouth-done` | `plymouth quit --retain-splash` blanked the screen |
| `DeviceTimeout=1` | `mkosi/mkosi.branding/etc/plymouth/plymouthd.conf` | 0 makes plymouthd 24 abort |
| After `plymouth deactivate`, a plain `plymouth quit` (not `--retain-splash`), and the text console back only once plymouthd is gone (0.9.9) | `zirah-plymouth-done` | with `--retain-splash` after a deactivate, plymouthd 24.004.60 frees its theme inside its running loop and leaves the 60-a-second frame timer behind (`ply_boot_splash_free`, the same in 26.134.222); quitting that way aborted (SIGABRT) once, on the first start of 0.9.8 in an emulated x86-64 machine. Goes when Debian's Plymouth frees its theme safely |
| A VM's `virtio_gpu` loaded before plymouthd starts (24 Dec 2026) | `mkosi/mkosi.branding/usr/lib/systemd/system/zirah-vm-gpu.service` | under emulation udev loaded it after the timeout, and Plymouth kept its text dots for the whole start, also once the GPU was there |
| No `Image.Text` (the label plugin is left out of the initrd) | `zirah.script` | a choice for size: stays unless the initrd gets the label plugin |

### Others

| Workaround | Where | Waiting for |
|---|---|---|
| `LP_NUM_THREADS=0` without a GPU | `zirah-session`, `zirah-greeter-session` | Mesa's llvmpipe showing incomplete frames |
| `WLR_NO_HARDWARE_CURSORS` for vboxvideo, vmwgfx, nvidia, apple, parallels | `/usr/bin/zirah-software-cursor` | those drivers' cursor planes |
| Terminal: 40 ms resize wait, `unwrapTopRow`, lines wider than the screen split | `src/terminal/terminalview.cpp` | libvterm 0.3.3 fixing reflow at row -1 and scrollback width |
| Mail: our own TLS socket (vmime sends no SNI) and our own XOAUTH2 and `* PREAUTH` | `src/mail/net.h`, `net.cpp` | vmime sending SNI; GNU SASL knowing XOAUTH2 |
| gospake2's dropped trailing zeros copied on the website; `recover()` around `Finish` | `website/help/proof.js`, `src/friend/go/proof/proof.go`, `src/friend/CONTRACT.md` | if gospake2 changes, the website and the desktop change together |
| `setarch -L` for Go under qemu-user ("lfstack.push") | `src/friend/CMakeLists.txt` | Go or qemu-user |
| Emulated x86-64 test machines without AVX2 (`-cpu max,avx2=off,vaes=off,vpclmulqdq=off,gfni=off`): QEMU's emulated CPU reads an AVX2 masked load (`vpmaskmovd`) whole, so a read Qt masks out past the end of a buffer faults where no real chip does. It stopped the Calculator at every start in Qt's drawing (26 Dec 2026) | `scripts/run.sh`, `scripts/release-test.py` | a QEMU whose emulated CPU honours the mask (10.0 and 11.1 don't) |
| x86-64 is compiled by Debian's arm64-hosted cross GCC (`g++-14-x86-64-linux-gnu` in the build VM), not under emulation: its `cc1`, `cc1plus`, `as`, `ld.bfd` and `strip` are swapped into mkosi's build overlay, with the image's own headers. The same GCC 14.2.0-19 and flags, but in 3.7 % of objects it picks other registers than the x86-64-hosted one; checked each build (preprocessed text, sections, symbols, relocations, CET notes; links and strips byte for byte). `ZIRAH_X86_EMULATED=1 scripts/build.sh …` builds the old way (113 min under Rosetta) | `mkosi/mkosi.build`, `src/native-tools/check.py`, `build/lima-zirah.yaml`, `scripts/build.sh`; docs/design.md "x86-64 compiled natively" | an x86-64 build machine. The image's own compiler under Rosetta makes the same bytes as the old way but takes 113 min instead of 72 (measured 27 Dec 2026, not kept). When the VM's and the image's GCC or binutils versions part, the build stops: `sudo apt install --only-upgrade` them in the VM |
| The x86-64 build root's programs (apt and dpkg's scripts, cmake, ninja, Qt's generators, Python, Go, the pictures, the compiler drivers) run under Apple's Rosetta in the build VM, not qemu-user: 72 min per x86-64 build instead of 113, the same files. Lima's `vmOpts.vz.rosetta` mounts it and writes `/usr/lib/binfmt.d/rosetta.conf`, which systemd-binfmt registers after `qemu-x86_64.conf` at every start of the VM and after a qemu-user update, so Rosetta wins without anything done by hand. The live VM got the setting by hand on 26 Dec 2026 (`limactl edit --set`, then a restart). `scripts/build.sh` notes when Rosetta is off, and `BUILD-INFO` says which ran. `echo 0 \| sudo tee /proc/sys/fs/binfmt_misc/rosetta` goes back to qemu-user until the next start. After a VM restart only the swap file needs a hand: `sudo swapon /var/swapfile` (it isn't in `/etc/fstab`) | `build/lima-zirah.yaml`, `scripts/build.sh`; docs/design.md "x86-64 under Rosetta" | an x86-64 build machine. Needs a vz VM on an Apple-silicon Mac with Rosetta installed |
| `HODLL=libwow64fex.dll` (Hangover picks Box64 for 32-bit, which never gives a memory fault back) | `src/windows/main.cpp` | Box64 delivering faults |
| The shell presses Backspace, Enter, arrows and shortcuts itself; Fcitx restarted when the CJK or Mozc add-on arrives | `src/shell/typing.cpp` | Fcitx 5 forwarding keys with a keycode; reading new input methods without a restart |
| netdev and bluetooth groups added; fontconfig times; snakeoil key removed; `login` listed | `mkosi/mkosi.postinst.chroot`, `mkosi/mkosi.conf` | Debian 13 (no netdev group though iwd's rules use it; fc-cache's whole-second times) |
| `bluetoothd --experimental` | `bluetooth.service.d/zirah.conf` | BlueZ making `AdvertisementMonitorManager1` stable |
| `bluetoothd --noplugin=bap`: BlueZ's LE Audio plugin can't work without the kernel's ISO socket (`KernelExperimental=`, off in Zirah) and said so as two errors at every start (added for 0.9.11) | `bluetooth.service.d/zirah.conf` | Zirah switching LE Audio on; then the plugin comes back with the switch |
| A text login on a serial port only where `stty` can read the port (`ExecCondition=`): systemd 257's getty-generator takes EIO for a hung-up terminal (`isatty_safe`), so `console=ttyS0` started agetty on PCs without a serial port, failing every 10 s (added for 0.9.11) | `serial-getty@.service.d/zirah-port-check.conf`, `/usr/libexec/zirah/zirah-serial-port` | systemd's generator skipping ports where every terminal call fails, or the x86-64 command line without `console=ttyS0` (the QEMU tests sign in on it) |
| The initrd's udev runs with `KMOD_LOG=2`: mkosi 25 puts the whole kernel's module index in the initrd beside its few drivers, so libkmod reported every other device's missing driver file as an error at each start (added for 0.9.11) | `mkosi/mkosi.images/initrd/mkosi.extra/usr/lib/systemd/system/systemd-udevd.service.d/zirah-quiet-modules.conf` | mkosi running depmod over the initrd's own drivers |
| Killer/Atheros Ethernet chips (`alx`) don't report corrected link errors: their AER Correctable Error Mask gets 0x11c1 (Receiver Error, Bad TLP, Bad DLLP, Rollover, Replay Timeout), as the Acer's E2400 logged 925 of them in 20 minutes with the firmware's own ASPM (added for 0.9.12) | `mkosi/mkosi.extra/usr/lib/udev/rules.d/60-zirah-alx-errors.rules` | A Linux that limits how often it logs corrected errors, or alx's link no longer making them |
| `ConfigurationDirectoryMode=0755` for bluetooth.service: Debian's unit asks for 0555, its package makes `/etc/bluetooth` 0755, and systemd warned at every start (added for 0.9.12) | `bluetooth.service.d/zirah.conf` | Debian's package and unit agreeing |
| The initrd's `/etc/alternatives/regulatory.db` and `.p7s` links: mkosi's default set puts `cfg80211` in the initrd, which reads `regulatory.db` once as it loads; Debian's file there is a link into `/etc/alternatives`, empty in the initrd, so the read failed (-2) and Wi-Fi kept the world's rules all day (added for 0.9.12) | `mkosi/mkosi.images/initrd/mkosi.extra/etc/alternatives/` | mkosi copying the link's target, or leaving `cfg80211` out of the initrd |
| OpenSnitch `GOMAXPROCS=1` | `opensnitch.service.d/60-zirah-quiet.conf` | about 150 wake-ups a second |
| podman.service sets up the person's user namespace in an `ExecStartPre=` (`podman unshare /bin/true`) before the socket-started service runs: its own set-up, racing another podman command at the first use after start-up, joined the winner's namespace after closing the socket systemd gave it ("unexpected fd received from systemd", status 125, then a second start; added for 0.9.10) | `/usr/lib/systemd/user/podman.service.d/50-zirah.conf` | Podman keeping the socket-activation fds on its "lost the race, join it" path (`reexec_in_user_namespace`, pkg/rootless). To tell: take the line out, wipe `$XDG_RUNTIME_DIR/libpod/tmp` and the `podman-pause-*` scopes, then knock on podman.socket and run `podman version` 20–40 ms later, a dozen times |
| Linux boxes made before 0.9.11 keep Podman's 64 MB `/dev/shm`, which VS Code (Electron 43) filled with fonts and stopped ("font_data_service_impl.cc … No space left on device", SIGTRAP). New boxes get `--shm-size` (half of the memory) when made; an older box's is made as big at each start, `podman unshare mount -o remount,size=50%` on the tmpfs Podman mounts in the box's `StaticDir/shm` (0.9.11) | `src/lockers/zirah-box`, `src/lockers/boxshm.h` | Podman changing an existing container's `/dev/shm` (`podman update` has no `--shm-size` in 5.4). To tell after a Podman move: start a box with `{{.HostConfig.ShmSize}}` 67108864 through `zirah-box run BOX true`, then `podman exec BOX df -h /dev/shm` shows half of the memory; "/dev/shm stays at 64 MB" in the person's journal means Podman moved the mount |
| gpg in the Debian apps box, and repository keys an app's own set-up left empty written again: VS Code's postinst writes its key with `… \| gpg --dearmor > /usr/share/keyrings/microsoft.gpg` without depending on gpg, and debian:13 has none, so the key came out empty and apt turned the repository off (0.9.11). `zirah_keys` runs the set-up again (`dpkg-reconfigure`) for a key a repository names that is empty or missing, after each install and before each daily update | `src/lockers/appsbox.cpp` (`kGpg`, `kRepairKeys`) | the makers' packages depending on gpg (VS Code 1.151.1's `code` doesn't). gpg stays in the box anyway: other makers write their keys the same way |
| Cast without `ServiceBrowserPrepare`; our own ANCS client; libarchive for RAR | `src/cast/discovery.cpp`, `src/phone/core/ancs.h`, `src/viruscheck/engine/engine.cpp` | Avahi 0.8, BlueZ 5.82, Debian's ClamAV |
| Recorder's own DTX switch; LibreOffice label measuring | `src/recorder/writer.h`, `src/office/ai/extension/source/ui.cxx` | FFmpeg's libopus wrapper; LibreOffice |
| Chromium and Electron Wayland and IME switches | `src/common/chromiumflags.h` | the apps people run all being Chromium ≥ 140 / Electron ≥ 38 |
| Web apps through Firefox's `zirah.cfg` | `/usr/lib/firefox-esr/zirah.cfg` | Firefox having site apps (SSB) |
| mkosi 25.3: `SignExpectedPcr=no` and ukify signs; SBAT patched into the stub; unsigned systemd-boot removed; the "safe graphics" profile dropped in sealed builds; our own apt repository; no output folder for rclone and Rosenpass | `mkosi/mkosi.profiles/sealed/`, `scripts/build.sh`, `mkosi/rclone/`, `mkosi/rosenpass/` | a newer mkosi that signs each profile, has an SBAT setting and indexes `mkosi.packages/` reliably |
| Start files on 4 KiB steps: the image's systemd-stub rewritten to a file alignment of 4096 (ukify 257 lays every part out at the stub's 512), and Zirah's initrd padded with zeros to 4 KiB (ukify joins initrds on 4 bytes), so an update finds the unchanged kernel and initrds again (added for 0.9.9) | `mkosi/mkosi.profiles/sealed/mkosi.postinst`, `mkosi/mkosi.images/initrd/mkosi.postoutput` | ukify putting each part on 4 KiB itself (`ukify inspect` or the section table of a new start file shows every offset a multiple of 4096 without the rewrite) | Delete both steps; check with `pieces.py cost` that a start file with the same kernel still costs almost nothing |
| Voice typing's words being said are an underlined preedit, not the grey dotted text the design drew | `src/typing-fcitx/zirahtyping.cpp` | Fcitx 5's preedit formats having a colour or a dotted underline (TextFormatFlag has only Underline, HighLight, Bold…) |
| Read aloud's word marks for natural voices are estimated from each word's share of the phonemes | `sayPiper()` in `src/readaloud/engine.cpp` | voices exported with sound timings: most piper-voices models (en_GB-cori-high among them) give libpiper none (`chunk.alignments` empty); one that has them gets exact marks |
| Stick images of one release from two commits: 0.9.8's arm64 image was built from 222c141d, its x86-64 image from 569d72da, which only fixed `scripts/publish.sh`. `publish.sh image` accepts two commits only when one comes after the other and they differ in that script alone, which no image contains | `scripts/publish.sh` (`image`, the source check) | Nothing: a release whose two images differ in anything else is still refused. Both images built from one commit again from 0.9.9 |

## 5. Exceptions written into `scripts/debian-check.py`

| Exception | What it does | Goes when |
|---|---|---|
| `LOOKED_AT` | CVE-2026-135389, -135390 (dtls, only for a server keeping sessions: Help from a friend keeps none), -135392, -135393 (memory before a connection is proved: a visit has one try) counted as settled | the tracker shows each fixed in trixie, or the reason stops being true |
| `own_fixes()` | CVE numbers named in `src/*/fixes/*.patch` count as settled | by itself, with the patches |
| `REBUILT` | mupdf, bluez (obexd), pipewire (AAC), cage: reported as "make pkg-…" | with each rebuild |
| `BY_HAND` | the versions of section 3 that are watched | with each pin |
| Tailscale left out of "elsewhere" | it comes from Tailscale's own repository | with the Tailscale pin |
| `URGENT` | which packages' fixes mean "release soon" | policy: stays |

## 6. Looked at and left as they are

Nothing now: its one entry, systemd-growfs's "crypt_resize() … failed" line at every start, is
worked around since 0.9.10 (section 4, systemd 257).
