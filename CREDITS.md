# Licences and credits

Ferrix's own code is **GPL-3.0-or-later** (`LICENSE`). Ferrix's own pictures,
sounds and documentation (`branding/`, `docs/`, and the icons, pictures and
sounds elsewhere in the repository) are **CC BY-SA 4.0**
(https://creativecommons.org/licenses/by-sa/4.0/). The name and logo: `TRADEMARKS.md`.

Some parts come from others and keep their own licences:

| What | Where | Licence |
|---|---|---|
| Fonts: Caveat, Chivo, IBM Plex Sans, Noto Naskh Arabic, Noto Nastaliq Urdu, Noto Sans Devanagari, Pixelify Sans, and Ferrix Naskh and Ferrix Nastaliq (renamed Noto) | `mkosi/mkosi.extra/usr/share/fonts/truetype/ferrix/` | SIL Open Font License 1.1, authors in `OFL.txt` there |
| USB Maker's fonts: Chivo, IBM Plex Sans, Inter, JetBrains Mono, Pixelify Sans | `usb-maker/ui/fonts/` | SIL Open Font License 1.1, a licence file beside each |
| The website's wordmark font: Sora SemiBold, as Debian's fonts-sora ships it | `website/fonts/` | SIL Open Font License 1.1, `Sora-OFL.txt` there |
| Three wallpaper photographs | `branding/wallpapers/photos/` | Unsplash License; photographers in `branding/wallpapers/CREDITS.md` |
| Code from Wayfire's plugins | `src/capture/`, `src/decoration/`, `src/desktop-plugin/` | MIT, `LICENSE.wayfire` there |
| Cast's trusted roots, from Open Screen | `src/cast/roots/` | BSD-3-Clause, `LICENSE.openscreen` there |
| llama.cpp and whisper.cpp, Debian's source packages unchanged | `src/ai/llama.cpp/`, `src/captions/whisper.cpp/` | MIT (their `debian/copyright`) |
| The virus check's engine, linked with ClamAV's library (GPL 2 only) | `src/viruscheck/engine/engine.cpp` | GPL-2.0-or-later |
| Help from a friend: Go's runtime, pion (WebRTC), gospake2, the websocket and crypto packages, linked into `ferrix-friend-line` from Debian's packages | `src/friend/go/` | BSD-3-Clause, MIT and ISC; the texts go along (`/usr/share/doc/ferrix/friend-line-licences.txt`) |
| TweetNaCl-js, Debian's build of it, unchanged, for the help page | `website/help/tweetnacl.js` | Public domain (Unlicense) |
| libopenconnect's header, from Debian's openconnect 9.12, unchanged | `src/securityd/vpnrun/openconnect.h` | LGPL-2.1 |
| Changes to Wine | `mkosi/wine/patches/` | LGPL-2.1-or-later, Wine's licence |
| Places for Clocks and Weather, downloaded when an image is built | `scripts/build-places.sh` | GeoNames, CC BY 4.0 |
| Urdu and Pashto dictionary, downloaded when an image is built | `scripts/build-dictionary-ur-ps.sh` | Wiktionary (CC BY-SA 4.0 or GFDL 1.3+) and the Austrian Academy of Sciences' Open Pashto-English Dictionary (CC BY 4.0); details in the package's copyright file |

Everything else in a Ferrix image comes from Debian's packages, each with its
own licence in `/usr/share/doc/<package>/copyright` on the installed system.
