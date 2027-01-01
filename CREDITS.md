# Licences and credits

Zirah's own code is **GPL-3.0-or-later** (`LICENSE`). Zirah's own pictures,
sounds and documentation (`branding/`, `docs/`, and the icons, pictures and
sounds elsewhere in the repository) are **CC BY-SA 4.0**
(https://creativecommons.org/licenses/by-sa/4.0/). The name and logo: `TRADEMARKS.md`.

Some parts come from others and keep their own licences:

| What | Where | Licence |
|---|---|---|
| Fonts: Caveat, Chivo, IBM Plex Sans, Noto Naskh Arabic, Noto Nastaliq Urdu, Noto Sans Devanagari, Pixelify Sans, and Zirah Naskh and Zirah Nastaliq (renamed Noto) | `mkosi/mkosi.extra/usr/share/fonts/truetype/zirah/` | SIL Open Font License 1.1, authors in `OFL.txt` there (`ZirahFileIcons.ttf` there is Zirah's own, drawn from `branding/file-icons/`: CC BY-SA 4.0) |
| USB Maker's fonts: Chivo, IBM Plex Sans, Inter, JetBrains Mono, Pixelify Sans | `usb-maker/ui/fonts/` | SIL Open Font License 1.1, a licence file beside each |
| The website's wordmark font: Sora SemiBold, as Debian's fonts-sora ships it | `website/fonts/` | SIL Open Font License 1.1, `Sora-OFL.txt` there |
| Wallpaper photographs, paintings and a render, from Unsplash | `branding/wallpapers/photos/`, `branding/wallpapers/art/` | Unsplash License; makers in `branding/wallpapers/CREDITS.md` |
| The More pictures shelf's paintings and photographs from space (on zirah.org, not in the image) | `website/wallpapers/` | CC0 1.0 from their museums, and public domain (NASA); in `branding/wallpapers/CREDITS.md` |
| Code from Wayfire's plugins | `src/capture/`, `src/decoration/`, `src/desktop-plugin/` | MIT, `LICENSE.wayfire` there |
| Cast's trusted roots, from Open Screen | `src/cast/roots/` | BSD-3-Clause, `LICENSE.openscreen` there |
| llama.cpp and whisper.cpp, Debian's source packages unchanged | `src/ai/llama.cpp/`, `src/captions/whisper.cpp/` | MIT (their `debian/copyright`) |
| Voice typing's listening models: OpenAI's Whisper (Small, large-v3-turbo), as ggerganov/whisper.cpp publishes them, downloaded only with the person's OK | `/var/lib/zirah-captions/` on the installed system (`src/captions/models.json`) | MIT |
| libpiper, Piper's speech library (OHF-Voice/piper1-gpl v1.9.2), copied unchanged; its uni-algo header | `src/readaloud/piper/` (`ZIRAH.md` lists the files) | GPL-3.0-or-later, `COPYING` there; uni-algo: MIT or public domain, by its own notice |
| Read aloud's natural voices (Piper voices from rhasspy/piper-voices at one revision), downloaded only with the person's OK. The recordings: Thorsten-Voice, Språkbanken (National Library of Norway, NST; trained by KBLab), The MC Speech dataset, LibriVox (Cori Samuel) and LJ Speech: CC0 or public domain; ClArTTS (Arabic), the SIWIS French speech synthesis database (University of Edinburgh), the VAIS-1000 Vietnamese corpus: CC BY 4.0; the Speech corpus of Estonian news sentences (University of Tartu): CC BY; Google's Afrikaans speech set (openslr.org/32): CC BY-SA 4.0; UPC festcat (collectivat.cat): CC BY-SA 3.0 ES. Many were trained on from the Hi-Fi TTS model of reader 92 (Cori Samuel), CC BY 4.0, or from rdh's (CC0) | `/var/lib/zirah-read/` on the installed system (`src/readaloud/voices.json` names each voice, its recordings and what it was trained from) | Each voice's own, as listed |
| The virus check's engine, linked with ClamAV's library (GPL 2 only) | `src/viruscheck/engine/engine.cpp` | GPL-2.0-or-later |
| How AirPods and Galaxy Buds talk, learnt from librepods (GPL-3.0), GalaxyBudsClient (GPL-3.0), auris (MIT) and pods (MIT); the code is Zirah's own | `src/earbuds/core/` | GPL-3.0-or-later |
| The AirPods' microphone helper, `zirah-earbuds-mic`: Zirah's own, under MIT so it may load Fraunhofer's AAC library (libfdk-aac, the "aac" add-on), whose licence isn't GPL-compatible; a program of its own that the GPL earbuds service talks to over a pipe | `src/earbuds/mic/`, `src/earbuds/tests/voice.cpp` | MIT, `LICENSE.mit` there (`/usr/share/doc/zirah/earbuds-mic-licence.txt`) |
| Help from a friend: Go's runtime, pion (WebRTC), gospake2, the websocket and crypto packages, linked into `zirah-friend-line` from Debian's packages | `src/friend/go/` | BSD-3-Clause, MIT and ISC; the texts go along (`/usr/share/doc/zirah/friend-line-licences.txt`) |
| TweetNaCl-js, Debian's build of it, unchanged, for the help page | `website/help/tweetnacl.js` | Public domain (Unlicense) |
| libopenconnect's header, from Debian's openconnect 9.12, unchanged | `src/securityd/vpnrun/openconnect.h` | LGPL-2.1 |
| Changes to Wine | `mkosi/wine/patches/` | LGPL-2.1-or-later, Wine's licence |
| Places for Clocks and Weather, downloaded when an image is built | `scripts/build-places.sh` | GeoNames, CC BY 4.0 |
| Urdu and Pashto dictionary, downloaded when an image is built | `scripts/build-dictionary-ur-ps.sh` | Wiktionary (CC BY-SA 4.0 or GFDL 1.3+) and the Austrian Academy of Sciences' Open Pashto-English Dictionary (CC BY 4.0); details in the package's copyright file |
| tldr's pages for the Terminal (`tldr tar`), the tldr-pages project's release 2.3: Linux and common pages in English and Zirah's languages, downloaded when an image is built (pinned SHA-256) | `scripts/build-tldr.sh` | CC BY 4.0, © the tldr-pages team and contributors; the package's copyright file says so |
| The emoji picker's emoji, names and groups, from Unicode's data (Debian's unicode-data) | `src/shell/emoji/emoji.json` | Unicode License v3; the text goes along (`/usr/share/doc/zirah-data/Unicode.txt`) |
| Network Monitor's countries: the IPFire Location database, as Tor converts it (Debian's tor-geoipdb), copied unchanged | `/usr/share/zirah/geoip/` in the image | CC BY-SA 4.0, IPFire Project; the files keep their own header saying so |
| Zirah Dictionary's English words: WordNet 3.0 and GCIDE, from Debian's packages | `/usr/share/zirah/dictionary/` in the image | WordNet's licence and GPL (GCIDE); texts in `mkosi/mkosi.extra/usr/share/zirah/dictionary/licences/` |
| rclone, Rosenpass and xwayland-satellite, built by Zirah from their own source, with the Go modules and Rust crates they name | `mkosi/rclone/`, `mkosi/rosenpass/`, `mkosi/xwayland-satellite/` | MIT, Apache-2.0 and MPL-2.0; every module's and crate's licence goes along (`/usr/share/licenses/<package>/`) |
| USB Maker's Rust crates (Tauri and the rest) | `usb-maker/` | MIT, Apache-2.0, BSD and others; `THIRD-PARTY-NOTICES.txt` in every build, and `zirah-usb-maker licences` |
| Valve's rules that let game controllers in (steam-devices, at 22ec85e5ff5e), unchanged | `src/games/data/60-steam-input.rules` | MIT, Copyright (c) 2018 Valve Software; `LICENSE.steam-devices` there (`/usr/share/doc/zirah-games/copyright`) |
| "Will it play?": AreWeAntiCheatYet's list of games and their anti-cheat, trimmed to what Zirah shows (`scripts/anticheat-list.py`, pinned commit and checksum) | `src/games/data/anticheat.json` | MIT, `LICENSE.areweanticheatyet` there (`/usr/share/doc/zirah-games/areweanticheatyet-licence.txt`) |
| Tailscale, in its add-on, from Tailscale's own Debian packages, unchanged | `mkosi/addons/tailscale/` | BSD-3-Clause; its licence and its list of third-party code go along |

Everything else in a Zirah image, and in its add-ons, comes from Debian's
packages, each with its own licence in `/usr/share/doc/<package>/copyright`
on the installed system (an add-on carries the files of the packages it brings).

## Other people's names

Names of other companies' products appear in Zirah only to say what works
with it: AirPods and Apple, Galaxy Buds and Samsung, Windows, Microsoft 365,
Teams and Edge, Firefox, Chrome, NVIDIA, Tailscale, and the rest are trademarks
of their owners. Zirah isn't made, checked or supported by any of them.
