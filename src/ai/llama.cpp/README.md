# llama.cpp, from Debian

Debian's own source package of llama.cpp, unchanged, as Debian publishes it
(`llama.cpp_1.0.0+dfsg-1` in Debian forky, pool/main/l/llama.cpp). Debian 13
doesn't ship llama.cpp; its core library ggml 1.0.0 comes from trixie-backports
(`libggml1`, `libggml1-backend-vulkan`, built against by `libggml-dev`), which
is what this version of llama.cpp asks for (Build-Depends: libggml-dev >= 1.0.0).

| File | SHA-256 |
|---|---|
| llama.cpp_1.0.0+dfsg.orig.tar.xz | 100a15f3fc669cbefcceb24c4ea15fc83ff5854976aec9d4fa2837301589a6a1 |
| llama.cpp_1.0.0+dfsg-1.debian.tar.xz | ff52f24e364865ff22d2e0c87a927a8651bac97b3c11f1b19cedf948cd2d8774 |

The `.dsc` beside them is Debian's signed description of the two (its
checksums match). `../CMakeLists.txt` unpacks them, applies Debian's patches
(`debian/patches/series`) and builds only `llama-server` and the libraries it
needs, against the system ggml, with Debian's settings plus: no web page, no
HTTPS, no helper programs (`LLAMA_SUBPROCESS=OFF`, which also leaves out the
server's agent tools), no tests or examples. They are installed privately
(`/usr/libexec/zirah/llama-server`, `/usr/lib/<multiarch>/llama/`), for
Zirah's AI engine only.

To move to a newer Debian version: replace the three files, update the
hashes here and in `../CMakeLists.txt`, and check that ggml in
trixie-backports is new enough.
