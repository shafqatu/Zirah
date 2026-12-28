# Sources of what Zirah builds itself

Zirah's own source is this repository: each release's source is at the
commit its tag names (GitHub adds it to the release as zip and tar files).

Most of a Zirah image is Debian 13's packages, unchanged. A few programs are
built by Zirah itself, from the sources below, with the scripts named here
(which are the build instructions: each runs the whole build, from the
checked download to the Debian package). The images of a release use the
versions this file lists at that release's commit.

| Program | In Zirah | Licence | Source | Built by |
|---|---|---|---|---|
| Wine 11.16 (PCs) | Windows apps (`zirah-windows-runtime`) | LGPL-2.1-or-later | `https://dl.winehq.org/wine/source/11.x/wine-11.16.tar.xz`, with Zirah's changes in `mkosi/wine/patches/` | `scripts/build-wine.sh`, `mkosi/wine/` |
| Hangover 11.16: its Wine, FEX and Box64 (ARM computers) | Windows apps (`zirah-windows-runtime`) | Wine: LGPL-2.1-or-later; FEX and Box64: MIT | the commits its tag `hangover-11.16` names (`https://github.com/AndreRH/hangover/tree/hangover-11.16`): Wine `https://github.com/AndreRH/wine/archive/3ea3a14941b6a122b892c84141ce9662c008081e.tar.gz`, FEX `https://github.com/AndreRH/FEX/tree/fa556167d5a64ec7adb5503c2aa15b169c292cac` (with its git submodules at that commit), Box64 `https://github.com/AndreRH/box64/archive/2f130fab1d6e1a4ee8a71dc60cfdfcc839ad192a.tar.gz`; Wine with the same patches | `scripts/build-wine.sh` |
| Wine Mono 11.3.0, Wine Gecko 2.47.4 | Windows apps (.NET and the web control) | Mono: MIT and others; Gecko: MPL-2.0 | `https://dl.winehq.org/wine/wine-mono/11.3.0/wine-mono-11.3.0-src.tar.xz`, `https://dl.winehq.org/wine/wine-gecko/2.47.4/wine-gecko-2.47.4-src.tar.xz` (Zirah ships WineHQ's builds unchanged) | `scripts/build-wine.sh` |
| MuPDF 1.25.1 | Zirah Reader's books (`libmupdf25.1`) | AGPL-3.0-or-later | Debian 13's `mupdf` source package, 1.25.1+ds1-6+deb13u1 (`https://snapshot.debian.org/package/mupdf/1.25.1%2Bds1-6%2Bdeb13u1/`); Zirah leaves out fonts (`mkosi/mupdf/`) | `scripts/build-mupdf.sh` |
| BlueZ 5.82 (obexd) | Zirah Phone (`bluez-obexd`) | GPL-2.0-or-later | Debian 13's `bluez` source package, 5.82-1.1 (`https://snapshot.debian.org/package/bluez/5.82-1.1/`), or the newer one the package's version names; Zirah builds it without Evolution's libraries (`mkosi/obexd/`) | `scripts/build-obexd.sh` |
| cage 0.2.0 | The sign-in screen's compositor (`cage`) | MIT (Debian: Expat) | Debian 13's `cage` source package, 0.2.0-2 (`https://snapshot.debian.org/package/cage/0.2.0-2/`), or the newer one the package's version names; Zirah adds one patch, turning the screen off and on through wlroots' output power protocol (`mkosi/cage/zirah-output-power.patch`, with the protocol's file from wlroots, MIT) | `scripts/build-cage.sh`, `mkosi/cage/` |
| PipeWire 1.4.2 (its AAC codec for Bluetooth) | The "AAC sound for earbuds" add-on (`zirah-bluetooth-aac`), not in the image | MIT | Debian 13's `pipewire` source package, 1.4.2-1 (`https://snapshot.debian.org/package/pipewire/1.4.2-1/`), or the newer one the package's version names; the library it uses, `libfdk-aac2t64`, is Debian's own package from `non-free`, unchanged (Fraunhofer's FDK AAC licence, in the package; source `https://snapshot.debian.org/package/fdk-aac/`) | `scripts/build-aac.sh`, `mkosi/aac/`, `mkosi/addons/aac/` |
| rclone 1.76.1 | Cloud drives in Files (`zirah-rclone`) | MIT | `https://github.com/rclone/rclone/archive/refs/tags/v1.76.1.tar.gz` and the Go modules its `go.sum` names; Zirah's additions in `mkosi/rclone/` | `scripts/build-rclone.sh` |
| Rosenpass 0.2.3 | Post-quantum VPN keys (`rosenpass`) | MIT or Apache-2.0 | `https://github.com/rosenpass/rosenpass/archive/refs/tags/v0.2.3.tar.gz` and the crates its `Cargo.lock` names | `scripts/build-rosenpass.sh` |
| libpiper 1.9.2 (Piper's speech library) | Read aloud's natural voices (`zirah-read-engine`) | GPL-3.0-or-later | `https://github.com/OHF-Voice/piper1-gpl/tree/v1.9.2` (commit `d38c23a6bfcd8f35341a01f44136883a622402bd`): the files of its `libpiper/` that `src/readaloud/piper/ZIRAH.md` lists, copied unchanged into this repository, built against Debian's ONNX Runtime and eSpeak NG (Japanese left out) | `src/readaloud/CMakeLists.txt`, with the rest of Zirah's own programs |
| xwayland-satellite 0.8.3 | X11 apps in Linux boxes (`zirah-xwayland-satellite`) | MPL-2.0 | `https://github.com/Supreeeme/xwayland-satellite/archive/refs/tags/v0.8.3.tar.gz` and the crates its `Cargo.lock` names | `scripts/build-xwayland-satellite.sh` |
| Delta Chat core 2.73.0 (`deltachat-rpc-server`) | Zirah Chat's messages (`deltachat-rpc-server`, private to it) | MPL-2.0 | `https://github.com/chatmail/core/archive/refs/tags/v2.73.0.tar.gz` and the crates its `Cargo.lock` names, built with `cargo --locked` on Debian's OpenSSL and SQLCipher rather than the crates' own copies | `scripts/build-deltachat.sh`, `mkosi/deltachat/` |
| llama.cpp 1.1.0 | The built-in AI's engine (`llama-server`, private to it) | MIT | Debian's own source package `llama.cpp_1.1.0+dfsg-2` from Debian forky, unchanged, kept in `src/ai/llama.cpp/` (Debian 13 doesn't have it; its ggml 1.1.1 comes from trixie-backports) | `src/ai/CMakeLists.txt` |
| whisper.cpp 1.9.6 | Captions and voice typing (`libwhisper`, private to them) | MIT | Debian's own source package `whisper.cpp_1.9.6+dfsg-2` from Debian forky, unchanged, kept in `src/captions/whisper.cpp/` (the same ggml) | `src/captions/CMakeLists.txt` |
| stable-diffusion.cpp (commit 25168e5) and its ggml (commit 5db9ef6) | The professor's pictures add-on, not in the image | MIT | `https://codeload.github.com/leejet/stable-diffusion.cpp/tar.gz/25168e5e7ed004ebe3de90a877b0b1bd98217a91`, `https://codeload.github.com/leejet/ggml/tar.gz/5db9ef67837ac4595b7d1470ef8070bf6c69b0f3` | `mkosi/addons/ai-pictures/` |

The SHA-256 of every download is in the build script or in
`mkosi/wine/sources.sh` (the pictures add-on's: `mkosi/addons/ai-pictures/sources.sh`).
Zirah links to these sources where their authors and Debian publish them,
and keeps no copies of its own (decided 16 Dec 2026), except Debian's own
source packages of llama.cpp and whisper.cpp, which Debian 13 doesn't have
yet. If one of these links stops working, please open an issue.

What Zirah changed in others' work, and what it set by hand until Debian or
the authors catch up (patches, workarounds, versions), is listed with what to
wait for in `docs/hand-made.md`.

## Debian's packages

Every other package comes from Debian 13 (trixie) and its security updates,
unchanged. Their sources are in Debian's archive (`apt-get source <package>`)
and, for every version Debian has ever published, at
`https://snapshot.debian.org`. On an installed Zirah, `dpkg -l` lists the
packages and their versions, and `/usr/share/doc/<package>/copyright` each
one's licence.
