#!/bin/bash
# Builds Zirah AI, the C++ LibreOffice extension, into OUT as LibreOffice's
# bundled extension folder: OUT/usr/lib/libreoffice/share/extensions/zirah-ai.
#
#   build.sh SRC OUT        (SRC: this folder)
#
# Runs inside the office add-on's build root (scripts/build-addon.sh, through
# mkosi/addons/office/build.sh), which has LibreOffice's SDK from Debian
# (libreoffice-dev, libreoffice-dev-common, libreoffice-core-nogui for the
# type libraries) and a compiler; none of them go into the add-on or the image.
# The C++ headers for LibreOffice's types are made here with the SDK's
# cppumaker from the very LibreOffice the add-on carries.
set -euo pipefail
SRC=${1:?SRC}; OUT=${2:?OUT}
LO=/usr/lib/libreoffice
SDK=$LO/sdk
B=$(mktemp -d /tmp/zirah-ai-build.XXXXXX)
trap 'rm -rf "$B"' EXIT

offapi=$LO/program/types/offapi.rdb
[ -f "$offapi" ] || offapi=$(find $LO -name offapi.rdb | head -n 1)
types=$LO/program/types.rdb
[ -f "$types" ] || types=$(find $LO /usr/lib -name types.rdb 2>/dev/null | head -n 1)
[ -n "$offapi" ] && [ -f "$types" ] || { echo "No type libraries (types.rdb, offapi.rdb) in $LO" >&2; exit 1; }
CPPUMAKER=$SDK/bin/cppumaker
[ -x "$CPPUMAKER" ] || CPPUMAKER=$(command -v cppumaker)
echo "LibreOffice $(sed -n 's/^buildid=//p;s/^ProductMajor=//p' $LO/program/versionrc 2>/dev/null | head -n 1): headers from $types and $offapi"
start=$SECONDS
LD_LIBRARY_PATH=$LO/program "$CPPUMAKER" -Gc -O "$B/inc" "$types" "$offapi"
echo "  cppumaker: $(find "$B/inc" -name '*.hpp' | wc -l) headers in $((SECONDS - start)) s"

INC=/usr/include/libreoffice
[ -d "$INC" ] || INC=$SDK/include
LIBDIR=$SDK/lib
# Debian's hardening flags (dpkg-buildflags with hardening=+all; a library is
# position-independent, -fPIC, where a program would be PIE), only the
# entry points visible
ARCHFLAGS=()
case "$(uname -m)" in
    aarch64) ARCHFLAGS=(-mbranch-protection=standard) ;;
    x86_64) ARCHFLAGS=(-fcf-protection) ;;
esac
CXXFLAGS=(-std=c++20 -O2 -g0 -fPIC -fvisibility=hidden -fvisibility-inlines-hidden
          -fstack-protector-strong -fstack-clash-protection -D_FORTIFY_SOURCE=3 -Wformat -Werror=format-security "${ARCHFLAGS[@]}"
          -Wall -Wextra -Wno-unused-parameter
          -DUNX -DGCC -DLINUX -DCPPU_ENV=gcc3 -I"$B/inc" -I"$INC"
          # (the same library from every build: no build folder's name in it)
          -ffile-prefix-map="$B"=/build -ffile-prefix-map="$SRC"=/src)
mkdir -p "$B/obj"
failed=0
for f in "$SRC"/source/*.cxx; do
    o="$B/obj/$(basename "${f%.cxx}").o"
    g++ "${CXXFLAGS[@]}" -c "$f" -o "$o" || failed=1
done
[ "$failed" = 0 ] || { echo "The extension didn't compile" >&2; exit 1; }
g++ -shared -o "$B/libzirahai.so" "$B"/obj/*.o -Wl,--no-undefined -Wl,-z,defs -Wl,-z,relro,-z,now -Wl,--as-needed \
    -L"$LIBDIR" -L"$LO/program" -luno_cppuhelpergcc3 -luno_cppu -luno_sal -lstdc++
strip --strip-unneeded "$B/libzirahai.so"
# What it needs: LibreOffice's own libraries (from the add-on) and the C and
# C++ libraries (the base image), nothing else
needed=$(readelf -d "$B/libzirahai.so" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ')
echo "  needs: $needed"
for n in $needed; do
    case "$n" in libuno_*|libc.so.*|libstdc++.so.*|libgcc_s.so.*|libm.so.*|ld-linux*) ;;
        *) echo "libzirahai.so needs $n, which isn't LibreOffice's or the C/C++ library" >&2; exit 1 ;; esac
done
readelf -d "$B/libzirahai.so" | grep -q 'BIND_NOW\|FLAGS.*NOW' || { echo "libzirahai.so isn't bound now (-z now)" >&2; exit 1; }
readelf -lW "$B/libzirahai.so" | grep -q GNU_RELRO || { echo "libzirahai.so has no RELRO" >&2; exit 1; }

D=$OUT/usr/lib/libreoffice/share/extensions/zirah-ai
rm -rf "$D"
mkdir -p "$D/META-INF" "$D/registry" "$D/icons"
install -m 644 "$SRC/description.xml" "$SRC/zirah-ai.components" "$D/"
install -m 644 "$SRC/META-INF/manifest.xml" "$D/META-INF/"
install -m 644 "$SRC"/registry/*.xcu "$D/registry/"
install -m 644 "$SRC"/icons/*.png "$D/icons/"
install -m 644 "$B/libzirahai.so" "$D/"
# The folder's time is the build's: LibreOffice takes in its bundled
# extensions again when share/extensions is newer than a profile's last look
touch "$OUT/usr/lib/libreoffice/share/extensions"
echo "  $(du -sh "$D" | cut -f1) in ${D#"$OUT"}: $(ls "$D" | tr '\n' ' ')"
