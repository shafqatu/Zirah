#!/usr/bin/env bash
# Make Zirah's offline places list (Weather's "Add a place", Clocks' world
# clocks) from GeoNames' cities5000 and admin1 names (CC BY 4.0,
# https://www.geonames.org), as a package kept in out/prebuilt/:
#   out/prebuilt/zirah-places_<YYYY.MM.DD>-0zirah1_all.deb
#   → /usr/share/zirah/places/places.bin (scripts/places-compact.py's format)
# scripts/build.sh adds out/prebuilt/*.deb to Zirah's own package repository
# and runs this first when the package is missing (if that fails, the image is
# built without the list: Weather and Clocks then take typed coordinates only).
#
# The download happens once, in the build VM (download.geonames.org, about
# 5.6 MB); the files are kept in /var/tmp/ferrix-places/src with their
# SHA-256 sums (GeoNames changes them daily, so the first copy is trusted
# and kept). ZIRAH_PLACES_REFRESH=1 downloads them again.
#
# Usage: scripts/build-places.sh
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/out/prebuilt"
W=/var/tmp/ferrix-places
mkdir -p "$OUT"

limactl shell "$VM" -- bash -euo pipefail -c "
    mkdir -p '$W/src' '$W/pkg'
    cd '$W/src'
    if [ '${ZIRAH_PLACES_REFRESH:-0}' = 1 ] || [ ! -s cities5000.zip ] || [ ! -s admin1CodesASCII.txt ] || ! sha256sum -c --quiet SHA256SUMS; then
        rm -f cities5000.zip admin1CodesASCII.txt SHA256SUMS *.part
        curl -fsSL --proto '=https' -A 'Zirah-build https://github.com/shafqatu/Zirah' -o cities5000.zip.part https://download.geonames.org/export/dump/cities5000.zip
        curl -fsSL --proto '=https' -A 'Zirah-build https://github.com/shafqatu/Zirah' -o admin1CodesASCII.txt.part https://download.geonames.org/export/dump/admin1CodesASCII.txt
        mv cities5000.zip.part cities5000.zip
        mv admin1CodesASCII.txt.part admin1CodesASCII.txt
        sha256sum cities5000.zip admin1CodesASCII.txt > SHA256SUMS
        date -u +%Y%m%d > DATE
    fi
    DATE=\$(cat DATE)
    python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extract(\"cities5000.txt\", sys.argv[2])' cities5000.zip '$W/src'
    P='$W/pkg/root'
    rm -rf \"\$P\"
    install -d \"\$P/DEBIAN\" \"\$P/usr/share/zirah/places\" \"\$P/usr/share/doc/zirah-places\"
    python3 -I '$ROOT/scripts/places-compact.py' '$W/src/cities5000.txt' '$W/src/admin1CodesASCII.txt' \"\$DATE\" \"\$P/usr/share/zirah/places/places.bin\"
    rm -f '$W/src/cities5000.txt'
    V=\"\${DATE:0:4}.\${DATE:4:2}.\${DATE:6:2}-0zirah1\"
    cat > \"\$P/usr/share/doc/zirah-places/copyright\" <<EOF
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: GeoNames cities5000 and admin1 codes
Source: https://download.geonames.org/export/dump/ (downloaded \$DATE)

Files: usr/share/zirah/places/places.bin
Copyright: GeoNames (https://www.geonames.org)
License: CC-BY-4.0
 Creative Commons Attribution 4.0 International,
 https://creativecommons.org/licenses/by/4.0/
 Changed by Zirah: compacted into Zirah's own file format (towns, their
 positions, heights, time zones, regions and search names).
EOF
    chmod -R u=rwX,go=rX \"\$P/usr\"
    SIZE=\$(du -k -s \"\$P/usr\" | cut -f1)
    cat > \"\$P/DEBIAN/control\" <<EOF
Package: zirah-places
Version: \$V
Architecture: all
Maintainer: Zirah <https://github.com/shafqatu/Zirah>
Installed-Size: \$SIZE
Section: misc
Priority: optional
Description: Zirah's offline list of places (GeoNames cities5000)
 About 50,000 towns of 5,000 people or more with their positions, heights,
 time zones and regions, for Zirah Weather and Zirah Clocks. Searched on
 the computer; nothing is looked up online. Data: GeoNames, CC BY 4.0.
EOF
    rm -f '$W/pkg/'*.deb
    dpkg-deb --root-owner-group -Zxz --build \"\$P\" '$W/pkg/zirah-places_'\"\$V\"'_all.deb' > /dev/null
    rm -f '$OUT/'zirah-places_*_all.deb
    cp '$W/pkg/zirah-places_'\"\$V\"'_all.deb' '$OUT/'
    echo \"out/prebuilt/zirah-places_\${V}_all.deb\"
"
