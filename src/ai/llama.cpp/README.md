# llama.cpp, from Debian

Debian's own source package of llama.cpp, unchanged, as Debian publishes it
(`llama.cpp_1.1.0+dfsg-2` in Debian forky, pool/main/l/llama.cpp). Debian 13
doesn't ship llama.cpp; its core library ggml 1.1.1 comes from trixie-backports
(`libggml1`, `libggml1-backend-vulkan`, built against by `libggml-dev`), which
is what this version of llama.cpp asks for (Build-Depends: libggml-dev >= 1.1.1).
Newer llama.cpp (1.1.1 asks for ggml 1.2.0, 1.2.0 for ggml 1.3.0) waits for a
newer ggml in trixie-backports.

| File | SHA-256 |
|---|---|
| llama.cpp_1.1.0+dfsg.orig.tar.xz | 87cb77fd756841d039532370ff466dba10261c6968fccc00f2a8f037ee42c90e |
| llama.cpp_1.1.0+dfsg-2.debian.tar.xz | 6574c37f38b508ff3ebb146bb7382f794486816d17f9394489b006b0ead7b658 |

The `.dsc` beside them is Debian's signed description of the two (its
checksums match, and so do snapshot.debian.org's). `../CMakeLists.txt` unpacks
them, applies Debian's patches (`debian/patches/series`) and builds only
`llama-server` and the libraries it needs, against the system ggml, with
Debian's settings (`LLAMA_BUILD_NUMBER` is its `nightly-tag.txt`, b12774) plus:
no web page, no HTTPS, no helper programs (`LLAMA_SUBPROCESS=OFF`, which also
leaves out the server's agent tools), no tests or examples. They are installed
privately (`/usr/libexec/zirah/llama-server`, `/usr/lib/<multiarch>/llama/`),
for Zirah's AI engine only.

To move to a newer Debian version: replace the three files, update the
hashes here and in `../CMakeLists.txt` (and `LLAMA_BUILD_NUMBER` from its
`nightly-tag.txt`), and check that ggml in trixie-backports is new enough.
