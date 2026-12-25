-----BEGIN PGP SIGNED MESSAGE-----
Hash: SHA512

Format: 3.0 (quilt)
Source: llama.cpp
Binary: llama.cpp, libllama1, libllama-dev, llama.cpp-tools, llama.cpp-tools-extra, llama.cpp-tools-conversion, llama.cpp-services, llama.cpp-examples, llama.cpp-tests, python3-gguf
Architecture: any all
Version: 1:1.1.0+dfsg-2
Maintainer: Debian Deep Learning Team <debian-ai@lists.debian.org>
Uploaders: Christian Kastner <ckk@debian.org>, Mathieu Baudier <mbaudier@argeo.org>,
Homepage: https://github.com/ggml-org/llama.cpp/
Standards-Version: 4.7.4
Vcs-Browser: https://salsa.debian.org/deeplearning-team/llama.cpp
Vcs-Git: https://salsa.debian.org/deeplearning-team/llama.cpp.git
Testsuite: autopkgtest
Testsuite-Triggers: ca-certificates, dpkg-dev, libggml1-backend-cuda, libggml1-backend-hip, libggml1-backend-vulkan, mesa-vulkan-drivers, nvidia-vulkan-icd, wget
Build-Depends: dh-sequence-bash-completion, cmake, dh-python, dh-sequence-installsysusers, debhelper-compat (= 13), help2man, libssl-dev, libggml-dev (>= 1.1.1), pkgconf, po-debconf
Build-Depends-Indep: dh-sequence-python3, python3-all, pybuild-plugin-pyproject, python3-poetry-core, python3-numpy, python3-tqdm, python3-yaml, python3-sentencepiece, python3-pytest
Package-List:
 libllama-dev deb libdevel optional arch=any
 libllama1 deb libs optional arch=any
 llama.cpp deb science optional arch=all
 llama.cpp-examples deb science optional arch=any
 llama.cpp-services deb science optional arch=all
 llama.cpp-tests deb science optional arch=any
 llama.cpp-tools deb science optional arch=any
 llama.cpp-tools-conversion deb science optional arch=all
 llama.cpp-tools-extra deb science optional arch=any
 python3-gguf deb python optional arch=all
Checksums-Sha1:
 3a1a208234f7120e497def811dc1cf1a5ec315c8 8684228 llama.cpp_1.1.0+dfsg.orig.tar.xz
 61a6fcd186a44499e0c215c1a0d20811e9c9a9be 73596 llama.cpp_1.1.0+dfsg-2.debian.tar.xz
Checksums-Sha256:
 87cb77fd756841d039532370ff466dba10261c6968fccc00f2a8f037ee42c90e 8684228 llama.cpp_1.1.0+dfsg.orig.tar.xz
 6574c37f38b508ff3ebb146bb7382f794486816d17f9394489b006b0ead7b658 73596 llama.cpp_1.1.0+dfsg-2.debian.tar.xz
Files:
 caca7716318189f25357f144f642d3cf 8684228 llama.cpp_1.1.0+dfsg.orig.tar.xz
 3011d8821d289b3bdd8bba43582705ee 73596 llama.cpp_1.1.0+dfsg-2.debian.tar.xz

-----BEGIN PGP SIGNATURE-----

iQIzBAEBCgAdFiEEQZ9+mkfDq5UZ8bCjOZU6N95Os2sFAmsKxywACgkQOZU6N95O
s2v2ChAAkaXrJN4XaQVsX7r9IoxhAqSoED5haZonqc/zOGDbMygPw6dQcFOFLDMc
opGnetGsk5jS2suQDy/PqI9AXuwTsHzJw9MFo4MUVox18X2/DX6my4W1/5oKCXZS
cri2fpqaZ+6P4KQQQxjHDevRVxqeOI6NuvvDn/tSEKWBgElZV4BzMe4Pry6tJDZJ
phqdX8vvfc19vHikTry3fvE7yZ41tNNEA4810sV2mtvi+1ehOFopx1LNjq86QdbV
row63Tb8P44Ze5JSY2ehF99cLOhI8nd0d+3b+pyJBM6BM8LiOGtRcqTRscZ2mYGq
bafr6YUWZGc7c0givPmzIHrm8REPXMxhighcWbABNDdhmwjSWcnUEjytGTrWBLpO
6Z5hU1tXvghz5lqZsZxmp9X+xxCwWcxm24gXnmFtKpIu1mwklYwGFW/QWKC0/jPx
YmBjqsHcA0uc8NbUw+ZO2zEecXkzTF489gXJqLskZKjNsNQEvE0+id04wjS61LXO
pXedhnHQQW/+q4Vryv07wstIoIrfUIo+4X681xyCTgSyElPw6OxdPjcVKsBI9elU
xDsbizMLimgqgm/uwqqSI65UUWO15u7zff43q4Z38cm2H/rVKwzYNa+kpLV9fnpX
vvwawMPOVDq29l3STLs0zeObkX5oKHXWAMCz131QKAvSRlp77XM=
=bggi
-----END PGP SIGNATURE-----
