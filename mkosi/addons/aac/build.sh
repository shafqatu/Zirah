#!/bin/bash
# The AAC add-on's own part (scripts/build-addon.sh runs this inside a build
# root made from the image, the repository at /src, read only, and /out for
# what goes into the add-on): PipeWire's AAC codec, from the package
# scripts/build-aac.sh made (out/prebuilt/zirah-bluetooth-aac_*.deb).
set -euo pipefail
. /src/mkosi/addons/aac/addon.conf
case "${ZIRAH_ARCH:-}" in
    arm64) A=arm64 ;;
    x86-64) A=amd64 ;;
    *) echo "ZIRAH_ARCH is '${ZIRAH_ARCH:-}'" >&2; exit 1 ;;
esac
deb=$(ls /src/out/prebuilt/zirah-bluetooth-aac_*_"$A".deb 2>/dev/null | sort -V | tail -n 1)
[ -n "$deb" ] || { echo "No out/prebuilt/zirah-bluetooth-aac_*_$A.deb: run scripts/build-aac.sh $ZIRAH_ARCH first" >&2; exit 1; }
# The codec fits only the PipeWire it was built from
have=$(dpkg-query -W -f '${Version}' libspa-0.2-bluetooth)
case "$have" in
    "$DRIVER_VERSION"-*) ;;
    *) echo "The image's PipeWire is $have, the AAC codec is for $DRIVER_VERSION: run scripts/build-aac.sh, then set DRIVER_VERSION here and Driver in its catalog entry" >&2; exit 1 ;;
esac
dpkg-deb -x "$deb" /out
# Only /usr goes into an add-on
[ -z "$(ls -A /out | grep -vx usr)" ] || { echo "$deb has files outside /usr" >&2; exit 1; }
# Its licence and where its source is come with it (usr/share/licenses/);
# libfdk-aac2t64's are in its own package, which apt puts in the add-on.
[ -f /out/usr/share/licenses/zirah-bluetooth-aac/COPYING ] || { echo "$deb has no licence text" >&2; exit 1; }
echo "PipeWire $DRIVER_VERSION's AAC codec from $(basename "$deb")"
