# whisper.cpp, from Debian

Debian's own source package of whisper.cpp, unchanged, as Debian publishes it
(`whisper.cpp_1.9.5+dfsg-1` in Debian forky, pool/main/w/whisper.cpp). Debian 13
doesn't ship whisper.cpp; its core library ggml 1.0.0 comes from trixie-backports
(`libggml1`, built against by `libggml-dev`), the same ggml the built-in AI's
llama.cpp runs on (`src/ai/llama.cpp`). This version asks for `libggml-dev (>= 0.10.0)`.

| File | SHA-256 |
|---|---|
| whisper.cpp_1.9.5+dfsg.orig.tar.xz | 759eff8eae8d3c650a133c2328b87605ba0b9ef2c1201228340a9cc0a1927020 |
| whisper.cpp_1.9.5+dfsg-1.debian.tar.xz | d1c8ee74552f2e17b9c30fb5be0bea7c694093ee9979c24c992b4f48320da898 |

The `.dsc` beside them is Debian's signed description of the two (its
checksums match). `../CMakeLists.txt` unpacks them, applies Debian's patches
(`debian/patches/series`) and builds only the `whisper` library, against the
system ggml, with no examples, tools, SDL, curl or tests. It is installed
privately (`/usr/lib/<multiarch>/whisper/`), for Zirah's captions engine only
(`../engine.cpp`). Debian's packaging carries two spoken Wikipedia samples
(`debian/tests/samples`, CC BY-SA); Zirah uses the English one only to test.

To move to a newer Debian version: replace the three files, update the
hashes here and in `../CMakeLists.txt`, and check that ggml in
trixie-backports is new enough.
