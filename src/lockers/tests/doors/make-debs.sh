#!/bin/sh
# make-debs.sh OUT_DIR: the two made-up apps for testing Lockers' doors
# (madeup.c) as .deb packages for this machine's architecture, built in the
# build VM (it has a C compiler with static libraries and dpkg-deb). Nothing
# is downloaded. Their names are made up:
#   quillmate_1.0_ARCH.deb   a desktop app, quillmate:// links, one Recommends
#   tally_1.0_ARCH.deb       a command line, a sign-in back on localhost:53682
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: make-debs.sh OUT_DIR}
mkdir -p "$out"
arch=$(dpkg --print-architecture)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cc -std=c11 -Os -Wall -Wextra -static -o "$work/madeup" "$here/madeup.c"
strip "$work/madeup"

# Quillmate
q=$work/quillmate
mkdir -p "$q/DEBIAN" "$q/usr/bin" "$q/usr/share/applications" "$q/usr/share/icons/hicolor/scalable/apps"
install -m 0755 "$work/madeup" "$q/usr/bin/quillmate"
cat > "$q/usr/share/applications/quillmate.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=Quillmate
Comment=A made-up app for testing Linux boxes' doors
Exec=quillmate %u
Icon=quillmate
Terminal=false
Categories=Development;
MimeType=x-scheme-handler/quillmate;text/markdown;
StartupWMClass=Quillmate
DESKTOP
cat > "$q/usr/share/icons/hicolor/scalable/apps/quillmate.svg" <<'SVG'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#C4B5FD"/><stop offset="1" stop-color="#6D28D9"/></linearGradient></defs><rect x="4" y="4" width="56" height="56" rx="14" fill="url(#g)"/><path d="M46 14C34 16 24 26 20 44l4 2c2-6 6-11 11-14l-5-1c5-4 10-6 14-6l-4-2c3-2 5-5 6-9z" fill="#fff"/><path d="M18 50l6-6" stroke="#fff" stroke-width="3" stroke-linecap="round"/></svg>
SVG
cat > "$q/DEBIAN/control" <<CONTROL
Package: quillmate
Version: 1.0
Architecture: $arch
Maintainer: Zirah tests <tests@zirah.invalid>
Recommends: fonts-dejavu-extra, hunspell-en-us
Section: devel
Priority: optional
Description: made-up desktop app for testing Linux boxes' doors
 Signs in through the browser and a quillmate:// link, and keeps its
 sign-in in the keyring through Secret Service. Not a real app.
CONTROL

# tally
t=$work/tally
mkdir -p "$t/DEBIAN" "$t/usr/bin"
install -m 0755 "$work/madeup" "$t/usr/bin/tally"
cat > "$t/DEBIAN/control" <<CONTROL
Package: tally
Version: 1.0
Architecture: $arch
Maintainer: Zirah tests <tests@zirah.invalid>
Section: devel
Priority: optional
Description: made-up command line for testing Linux boxes' doors
 "tally login" signs in through the browser and a return address on
 localhost:53682, and keeps its sign-in in the keyring. Not a real app.
CONTROL

dpkg-deb --root-owner-group --build "$q" "$out/quillmate_1.0_${arch}.deb" >/dev/null
dpkg-deb --root-owner-group --build "$t" "$out/tally_1.0_${arch}.deb" >/dev/null
ls -l "$out"/quillmate_1.0_"$arch".deb "$out"/tally_1.0_"$arch".deb
