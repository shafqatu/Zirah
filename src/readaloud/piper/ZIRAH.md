# libpiper, as Zirah builds it

The C/C++ library of Piper, the speech engine read aloud's natural voices
run on (src/readaloud/engine.cpp), copied unchanged from
[OHF-Voice/piper1-gpl](https://github.com/OHF-Voice/piper1-gpl) **v1.9.2**,
commit `d38c23a6bfcd8f35341a01f44136883a622402bd`, GPL-3.0-or-later
(`COPYING`). Each file below matches that commit's git blob (SHA-1):

| Here | There |
|---|---|
| `include/piper.h` | `libpiper/include/piper.h` |
| `include/piper_impl.hpp` | `libpiper/include/piper_impl.hpp` |
| `include/chinese_phonemizer.h` | `libpiper/include/chinese_phonemizer.h` |
| `include/uni_algo.h` | `libpiper/include/uni_algo.h` (uni-algo 1.x, public domain or MIT, by its own notice) |
| `src/piper.cpp` | `libpiper/src/piper.cpp` |
| `src/chinese_phonemizer.cpp` | `libpiper/src/chinese_phonemizer.cpp` |
| `src/japanese_phonemizer.h` | `libpiper/src/japanese_phonemizer.h` |

What is different from upstream's build (`libpiper/CMakeLists.txt`):

- **eSpeak NG is Debian's** (libespeak-ng 1.52.0, trixie), not a copy built
  from espeak-ng commit 212928b; upstream's two changes to that copy (an
  MSVC header fix, Kyrgyz IPA) don't matter here: no Windows, no Kyrgyz voice.
- **ONNX Runtime is Debian's** (libonnxruntime 1.21.0, trixie), not
  Microsoft's prebuilt download.
- **nlohmann's JSON is Debian's** (nlohmann-json3-dev): `zirah/json.hpp`
  includes it where libpiper includes its own copy.
- **No Japanese**: `zirah/no_japanese.cpp` stands in for
  `libpiper/src/japanese_phonemizer.cpp` (Open JTalk and its dictionary are
  left out; Zirah lists no Japanese voice).

Listed in docs/hand-made.md and SOURCES.md; `make debian-check` looks for
a newer piper1-gpl (scripts/debian-check.py, BY_HAND).
