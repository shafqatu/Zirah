# whisper.cpp, from Debian

Debian's own source package of whisper.cpp, unchanged, as Debian publishes it
(`whisper.cpp_1.9.6+dfsg-2` in Debian forky, pool/main/w/whisper.cpp). Debian 13
doesn't ship whisper.cpp; its core library ggml 1.1.1 comes from trixie-backports
(`libggml1`, built against by `libggml-dev`), the same ggml the built-in AI's
llama.cpp runs on (`src/ai/llama.cpp`). This version asks for `libggml-dev (>= 1.0.0)`.

| File | SHA-256 |
|---|---|
| whisper.cpp_1.9.6+dfsg.orig.tar.xz | ac1da4664676a9c600f25bd3b329dec2cfb621c949326509d761f808ead4250f |
| whisper.cpp_1.9.6+dfsg-2.debian.tar.xz | 1d9df1dd6ccbf7b7adb9b26abe9203098c71a5c34914309a8add3b88f2b72255 |

The `.dsc` beside them is Debian's signed description of the two (its
checksums match, and so do snapshot.debian.org's). `../CMakeLists.txt` unpacks
them, applies Debian's patches (`debian/patches/series`) and builds only the
`whisper` library, against the system ggml, with no examples, tools, SDL, curl
or tests. It is installed privately (`/usr/lib/<multiarch>/whisper/`), for
Zirah's captions and voice typing engines only (`../engine.cpp`,
`../dictate.cpp`). Debian's packaging carries two spoken Wikipedia samples
(`debian/tests/samples`, CC BY-SA); Zirah uses the English one only to test.

To move to a newer Debian version: replace the three files, update the
hashes here and in `../CMakeLists.txt`, check that ggml in trixie-backports
is new enough (the `.dsc`'s `libggml-dev` line), and look again at the open
holes in `docs/hand-made.md` (whether `log_mel_spectrogram` still reads past
short sound, which `../engine.cpp` and `../dictate.cpp` work around).
