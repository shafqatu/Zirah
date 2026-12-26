-----BEGIN PGP SIGNED MESSAGE-----
Hash: SHA512

Format: 3.0 (quilt)
Source: whisper.cpp
Binary: whisper.cpp, whisper.cpp-tools, libwhisper-dev, libwhisper1, whisper.cpp-tests-data
Architecture: any all
Version: 1.9.6+dfsg-2
Maintainer: Debian Deep Learning Team <debian-ai@lists.debian.org>
Uploaders: Petter Reinholdtsen <pere@debian.org>, Christian Kastner <ckk@debian.org>, Mathieu Baudier <mbaudier@argeo.org>,
Homepage: https://github.com/ggml-org/whisper.cpp/
Standards-Version: 4.7.4
Vcs-Browser: https://salsa.debian.org/deeplearning-team/whisper.cpp
Vcs-Git: https://salsa.debian.org/deeplearning-team/whisper.cpp.git
Testsuite: autopkgtest
Build-Depends: cmake, debhelper-compat (= 13), help2man, libsdl2-dev, libggml-dev (>= 1.0.0), libllama-dev (>= 1:1.0.0), ffmpeg, libavcodec-dev, libavformat-dev, libavutil-dev, libswresample-dev
Package-List:
 libwhisper-dev deb libdevel optional arch=any
 libwhisper1 deb libs optional arch=any
 whisper.cpp deb libs optional arch=all
 whisper.cpp-tests-data deb libs optional arch=all
 whisper.cpp-tools deb libs optional arch=any
Checksums-Sha1:
 c32c7e266fea7bbec0bfd9eddf778d13a0e3d277 1568740 whisper.cpp_1.9.6+dfsg.orig.tar.xz
 c463d611207f0c96e452b71b68a295572d73b36c 7085160 whisper.cpp_1.9.6+dfsg-2.debian.tar.xz
Checksums-Sha256:
 ac1da4664676a9c600f25bd3b329dec2cfb621c949326509d761f808ead4250f 1568740 whisper.cpp_1.9.6+dfsg.orig.tar.xz
 1d9df1dd6ccbf7b7adb9b26abe9203098c71a5c34914309a8add3b88f2b72255 7085160 whisper.cpp_1.9.6+dfsg-2.debian.tar.xz
Files:
 47dfaeae32198ab00aa4835791551acb 1568740 whisper.cpp_1.9.6+dfsg.orig.tar.xz
 2ce24fabb3374df9ce3bb7620dfe184e 7085160 whisper.cpp_1.9.6+dfsg-2.debian.tar.xz

-----BEGIN PGP SIGNATURE-----

iQIzBAEBCgAdFiEEQZ9+mkfDq5UZ8bCjOZU6N95Os2sFAmsF3P8ACgkQOZU6N95O
s2ugcBAAp9IQ3BMIV1tAkbaT/zwjNCFjPWqVo7kqqShKQn5a6zc61LabTShgBxTu
rqMkOskxMo9NmMPUjl/FVXIsM45mrbqlcpOEqVVPHgm9S5lGjnmD1ruKHezHRtZo
NIyxyIvotXfs/Od8xQgYgSJZ/79Fbv9b0iHaLyPXi+rIlX0y0lqI207gdR0JwoKK
6y7g5oqnqriW+nxOXF8H+bZcWLpJFqu5v+zKqSE4zruBIWjQOoaxFcWXxZ7gnkj5
S+JhOxRijrNIOPCsHH74FU2B8b1L9n9cmFgfqpsQ4jsjog0FBuECTyVgczf9ij0i
L4BOWtKvTbLYXdluL2VZL/NRuqScr502pinn1ROljX3v+2ItZWV6lNj93F5gvIpV
U+vFK8U0x6BpMhvK5bDx0J+PhsNmDVWUSqd+tVxCDeDkHnUgkB5yxlqTnubOlsM3
KPQjmVtRrkSiead9kl2vCuyEbSMWYb6x4DHVVg+TndeEkszGA6lZIa3NmN/ikR4H
1xYWfvDAA63bWmbBArN8ewRpHUJX6/XMhBSJ+2n7xZtgr6zyLfaZhMgTt3vovEnA
uW+pDe79pllGgFx2k9jIf8+4/mz8nDysfLmp4KISye0HitP029K1tFQC79SLM2JU
RjjtiR0rnZODksG3i3aTkKWGVnhUgjzjSvfaxwZZ20jM8oFNn7U=
=VyiO
-----END PGP SIGNATURE-----
