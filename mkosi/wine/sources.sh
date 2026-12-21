# What Zirah's Windows apps runtime is built from (sourced by vm-build.sh).
#
# One Wine version on both architectures, so Zirah's own changes
# (mkosi/wine/patches/) are written once:
# - x86-64: Wine itself, from WineHQ's source tarball (new WoW64: one 64-bit
#   build runs 32-bit and 64-bit Windows programs, no 32-bit Linux libraries).
# - arm64: Hangover (https://github.com/AndreRH/hangover), the same Wine with
#   its ARM64EC changes, plus FEX (x86_64 programs, as libarm64ecfex.dll and
#   libwow64fex.dll) and Box64 (32-bit x86 programs, as wowbox64.dll). Each
#   is pinned by the commit Hangover's release tag names.
# - Wine Mono (.NET) and Wine Gecko (the web control) as shared installs,
#   the versions this Wine asks for (dlls/appwiz.cpl/addons.c).
# - llvm-mingw, the compiler for the Windows half (build VM only, never in
#   the image): mstorsjo's for Wine and Box64, bylaws' for FEX, as Hangover's
#   own packaging uses them.
#
# A checksum written as "" is taken on first download (trust on first use)
# and printed: write it here before the next build. User's OK for these
# downloads: 11 Dec 2026.

WINE_VERSION=11.16
WINE_URL="https://dl.winehq.org/wine/source/11.x/wine-$WINE_VERSION.tar.xz"
WINE_SHA256="c66e2090343dcd727f7f7fd2f87ee0bfb0b118790c1d745ab7b8a4c3a4197f2f"

HANGOVER_TAG=hangover-11.16
HANGOVER_TAG_COMMIT=56e385b7ff490edd281b288f420677093563560b
HANGOVER_WINE_REPO=https://github.com/AndreRH/wine.git
HANGOVER_WINE_COMMIT=3ea3a14941b6a122b892c84141ce9662c008081e
FEX_REPO=https://github.com/AndreRH/FEX.git
FEX_COMMIT=fa556167d5a64ec7adb5503c2aa15b169c292cac
BOX64_REPO=https://github.com/AndreRH/box64.git
BOX64_COMMIT=2f130fab1d6e1a4ee8a71dc60cfdfcc839ad192a

# aarch64-hosted builds: the build VM is arm64
LLVM_MINGW_NAME=llvm-mingw-20260826-ucrt-ubuntu-22.04-aarch64
LLVM_MINGW_URL="https://github.com/mstorsjo/llvm-mingw/releases/download/20260826/$LLVM_MINGW_NAME.tar.xz"
LLVM_MINGW_SHA256=4eb475cccf5e5e37ea3b693a52227e70a86ae70abafceb9ecd83887e67699c9d
BYLAWS_MINGW_NAME=llvm-mingw-20240929-ucrt-ubuntu-20.04-aarch64
BYLAWS_MINGW_URL="https://github.com/bylaws/llvm-mingw/releases/download/20240929/$BYLAWS_MINGW_NAME.tar.xz"
BYLAWS_MINGW_SHA256="bfb13d16e4a084ac80095e62ee9069b53a5abf6fc40daece313bb39245e252db"

MONO_VERSION=11.3.0
MONO_X86_URL="https://dl.winehq.org/wine/wine-mono/$MONO_VERSION/wine-mono-$MONO_VERSION-x86.tar.xz"
MONO_X86_SHA256="54a1b0111c3fe4b785eae688af94d27e64995707ad648b6fee8000381b80d298"
MONO_ARM64_URL="https://dl.winehq.org/wine/wine-mono/$MONO_VERSION/wine-mono-$MONO_VERSION-arm64.tar.xz"
MONO_ARM64_SHA256="227cbeef943c71d9bbcbd9d00ea026decbc4ecfb758346f13d2a34a7fd8ecfcf"
GECKO_VERSION=2.47.4
GECKO_X86_URL="https://dl.winehq.org/wine/wine-gecko/$GECKO_VERSION/wine-gecko-$GECKO_VERSION-x86.tar.xz"
GECKO_X86_SHA256="2cfc8d5c948602e21eff8a78613e1826f2d033df9672cace87fed56e8310afb6"
GECKO_X86_64_URL="https://dl.winehq.org/wine/wine-gecko/$GECKO_VERSION/wine-gecko-$GECKO_VERSION-x86_64.tar.xz"
GECKO_X86_64_SHA256="fd88fc7e537d058d7a8abf0c1ebc90c574892a466de86706a26d254710a82814"

# Where it's installed in the image: under Zirah's own folder, never as
# /usr/bin/wine (people see "Windows apps", not Wine; the licences say Wine)
PREFIX=/usr/lib/zirah/windows
PKG=zirah-windows-runtime
PKG_VERSION="$WINE_VERSION-0zirah7"
