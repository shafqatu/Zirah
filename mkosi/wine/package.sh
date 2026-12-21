#!/bin/bash
# Makes zirah-windows-runtime_<version>_<arch>.deb from the compiled tree
# (inside the compile root; vm-build.sh copies it to out/prebuilt/).
#   package.sh arm64|x86-64
#
# What goes in, under /usr/lib/zirah/windows: Wine's programs and libraries
# (no command-line tools, no menu entries, no `wine` in PATH: Zirah starts
# Windows apps itself, src/windows), on arm64 FEX's and Box64's translators,
# Wine Mono and Wine Gecko as shared installs (every app's C: drive uses
# them, none copies them). Direct3D goes through Wine's own wined3d (no DXVK
# yet; see the note further down). Licences in /usr/share/licenses/zirah-windows-runtime, with
# Zirah's own changes to Wine (LGPL: the changed source is offered there).
set -Eeuo pipefail
ARCH="$1"
. /work/zirah/sources.sh
export PATH=/opt/llvm-mingw/bin:$PATH
case "$ARCH" in
    arm64) DEBARCH=arm64; TRIPLET=aarch64-linux-gnu; STRIP=strip ;;
    x86-64) DEBARCH=amd64; TRIPLET=x86_64-linux-gnu; STRIP=x86_64-linux-gnu-strip ;;
esac
D=/work/dest/root
P="$D$PREFIX"
rm -rf "$D"
make -C /work/build/wine install-lib DESTDIR="$D" > /work/build/install.log 2>&1 || { tail -30 /work/build/install.log; exit 1; }

# Only the loader, the server and the preloader stay as programs; Wine's own
# menu entry (which would claim .exe files) and helper scripts go
find "$P/bin" -mindepth 1 \( -name wine -o -name wineserver -o -name 'wine*-preloader' \) -prune -o -print0 | xargs -0r rm -rf
rm -rf "$P/share/applications" "$P/share/man" "$P/include"
# The Linux side, stripped (the Windows side has no debug information)
find "$P/bin" "$P/lib/wine" -path '*-unix/*' -type f -name '*.so' -exec $STRIP --strip-unneeded {} +
for f in "$P"/bin/*; do file -b "$f" | grep -q ELF && $STRIP --strip-unneeded "$f"; done

if [ "$ARCH" = arm64 ]; then
    W="$P/lib/wine/aarch64-windows"
    install -m 0644 /work/build/fex-arm64ec/Bin/libarm64ecfex.dll "$W/"
    install -m 0644 /work/build/fex-aarch64/Bin/libwow64fex.dll "$W/"
    install -m 0644 /work/build/box64/wowbox64-prefix/src/wowbox64-build/wowbox64.dll "$W/"
    arm64ec-w64-mingw32-strip --strip-unneeded "$W/libarm64ecfex.dll"
    aarch64-w64-mingw32-strip --strip-unneeded "$W/libwow64fex.dll" "$W/wowbox64.dll"
    MONO=arm64
else
    MONO=x86
fi

# Wine Mono and Gecko, shared (Wine looks in <prefix>/share/wine/{mono,gecko})
mkdir -p "$P/share/wine/mono" "$P/share/wine/gecko"
tar -xJf "/work/dl/wine-mono-$MONO_VERSION-$MONO.tar.xz" -C "$P/share/wine/mono"
tar -xJf "/work/dl/wine-gecko-$GECKO_VERSION-x86.tar.xz" -C "$P/share/wine/gecko"
tar -xJf "/work/dl/wine-gecko-$GECKO_VERSION-x86_64.tar.xz" -C "$P/share/wine/gecko"

L="$D/usr/share/licenses/$PKG"
mkdir -p "$L/patches"
install -m 0644 /work/src/wine/COPYING.LIB "$L/Wine-COPYING.LIB"
install -m 0644 /work/src/wine/LICENSE "$L/Wine-LICENSE"
install -m 0644 /work/src/wine/AUTHORS "$L/Wine-AUTHORS"
cp /work/zirah/patches/*.patch "$L/patches/" 2>/dev/null || true
for f in "$P"/share/wine/mono/*/LICENSE* "$P"/share/wine/mono/*/COPYING*; do
    [ -f "$f" ] && install -m 0644 "$f" "$L/WineMono-$(basename "$f")"
done
for f in "$P"/share/wine/gecko/wine-gecko-*-x86/LICENSE* "$P"/share/wine/gecko/wine-gecko-*-x86/license*; do
    [ -f "$f" ] && install -m 0644 "$f" "$L/WineGecko-$(basename "$f")"
done
if [ "$ARCH" = arm64 ]; then
    install -m 0644 /work/src/fex/LICENSE "$L/FEX-LICENSE"
    install -m 0644 /work/src/box64/LICENSE "$L/Box64-LICENSE"
    ORIGIN="Hangover $HANGOVER_TAG (https://github.com/AndreRH/hangover, tag commit $HANGOVER_TAG_COMMIT):
Wine from $HANGOVER_WINE_REPO at $HANGOVER_WINE_COMMIT, FEX from $FEX_REPO at
$FEX_COMMIT, Box64 from $BOX64_REPO at $BOX64_COMMIT."
else
    # No DXVK yet: Debian's (dxvk-wine64/-wine32) is built for Debian's own Wine as
    # Linux libraries (.dll.so), and its 32-bit half needs i386 Linux libraries, which
    # this runtime (new WoW64) has none of. Direct3D goes through Wine's own wined3d
    # (Vulkan for "Fast"); zirah-windows uses DXVK only if share/dxvk/x64 has it.
    ORIGIN="Wine $WINE_VERSION from $WINE_URL."
fi

# zirah-windows reads which runtime it has (each account's empty drive is made per
# version, and apps' drives are brought up to it out of sight): the package's version,
# so a rebuilt runtime (a new Zirah patch, same Wine) counts as a new one. Raise
# PKG_VERSION's Zirah number in sources.sh with every rebuild that ships.
echo "$PKG_VERSION" > "$P/VERSION"

cat > "$L/README.Zirah" <<TXT
Zirah's Windows apps runtime, built by Zirah from source.
$ORIGIN
Wine Mono $MONO_VERSION and Wine Gecko $GECKO_VERSION from dl.winehq.org.
Wine is under the GNU LGPL 2.1 or later (Wine-COPYING.LIB); Zirah's changes
to it are in patches/ (apply them to the source named above). FEX and Box64
are MIT (FEX-LICENSE, Box64-LICENSE); Wine Mono's and Wine Gecko's licences
are beside this file.
TXT

# Depends: the package of every library Wine links or opens by name
# (configure wrote each one it opens into include/config.h as SONAME_...)
cd /work/build/wine
{
    find "$P" -path '*-unix/*' -type f -name '*.so' -exec objdump -p {} \; 2>/dev/null | awk '/NEEDED/ {print $2}'
    for f in "$P"/bin/*; do objdump -p "$f" 2>/dev/null | awk '/NEEDED/ {print $2}'; done
    sed -n 's/^#define SONAME_[A-Z0-9_]* "\(.*\)"/\1/p' include/config.h
} | sort -u > /tmp/sonames.txt
: > /tmp/pkgs.txt
# (/usr/lib first: Debian 13's packages list their files there, and dpkg -S
# doesn't know them by the /lib alias)
while read -r so; do
    path=
    for dir in /usr/lib/$TRIPLET /lib/$TRIPLET; do
        [ -e "$dir/$so" ] && { path=$dir/$so; break; }
    done
    [ -n "$path" ] || { echo "no package for $so (left out)"; continue; }
    owner=$(dpkg -S "$path" 2>/dev/null | head -n 1 | cut -d: -f1 || true)
    [ -n "$owner" ] || owner=$(dpkg -S "$(readlink -f "$path")" 2>/dev/null | head -n 1 | cut -d: -f1 || true)
    [ -n "$owner" ] || { echo "no package owns $path: stopping (the runtime would miss it)"; exit 1; }
    echo "$owner" >> /tmp/pkgs.txt
done < /tmp/sonames.txt
# Media playback in Windows apps goes through GStreamer: its plug-ins too;
# fonts that stand in for Arial, Times, Courier, Calibri and Cambria
echo "gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-libav fonts-liberation fonts-crosextra-carlito fonts-crosextra-caladea" | tr ' ' '\n' >> /tmp/pkgs.txt
DEPENDS=$(grep -v -E '^(libc6|libgcc-s1)$' /tmp/pkgs.txt | sort -u | paste -sd, | sed 's/,/, /g')
echo "Depends: $DEPENDS"

mkdir -p "$D/DEBIAN"
SIZE=$(du -k -s "$D/usr" | cut -f1)
cat > "$D/DEBIAN/control" <<CTL
Package: $PKG
Version: $PKG_VERSION
Architecture: $DEBARCH
Maintainer: Zirah <zirah@localhost>
Installed-Size: $SIZE
Depends: libc6, $DEPENDS
Section: otherosfs
Priority: optional
Description: Windows apps on Zirah (runtime)
 Runs Windows programs as Zirah apps: built from Wine $WINE_VERSION
 (and on arm64 Hangover's FEX and Box64), with Wine Mono and Wine Gecko.
 Zirah starts them itself (zirah-windows); nothing here is on PATH.
CTL
mkdir -p /work/out
dpkg-deb --root-owner-group -Zxz -b "$D" "/work/out/${PKG}_${PKG_VERSION}_${DEBARCH}.deb"
echo "Installed size: $((SIZE / 1024)) MB"
du -sh "$P/lib/wine"/* "$P/share/wine/mono" "$P/share/wine/gecko" 2>/dev/null
